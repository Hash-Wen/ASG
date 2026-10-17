#include <asg/io/file_system.h>
#include <asg/io/logger.h>
#include <asg/io/io_options.h>

#include <cassert>
#include <cerrno>
#include <cstdio>
#include <string>
#include <vector>

#if defined(_WIN32) && !defined(__CYGWIN__)
#    include <direct.h>
#    include <io.h>
#    include <sys/stat.h>
#    include <windows.h>
#    ifdef _MSC_VER
#        include <cstdlib> // getenv_s
#        ifndef PATH_MAX
#            define PATH_MAX MAX_PATH
#        endif
#    endif
#else
#    include <sys/stat.h>
#    include <unistd.h>
#endif

#ifdef __APPLE__
#    include <TargetConditionals.h>
#    include <libgen.h>
#    include <mach-o/dyld.h>
#endif

#include <limits.h>

namespace asg
{

// 环境变量列表的分隔符：Windows 用分号，其余平台用冒号。
#if defined(_MSC_VER) || defined(__MINGW32__)
constexpr char env_path_delimiter = ';';
#else
constexpr char env_path_delimiter = ':';
#endif

std::string env(const char* env_var)
{
    if (env_var == nullptr) return {};

#if defined(_MSC_VER) || defined(__MINGW32__)
    // MSVC 的 getenv 非线程安全且会告警，用其推荐的 getenv_s 安全版本。
    char env_value[4096];
    std::size_t len = 0;
    if (const auto error = getenv_s(&len, env_value, sizeof(env_value) - 1, env_var); error != 0 || len == 0)
    {
        return {};
    }
    return std::string(env_value);
#else
    const char* env_value = getenv(env_var);
    if (env_value == nullptr) return {};
    return std::string(env_value);
#endif
}

Paths env_paths(const char* env_var)
{
    if (!env_var) return {};

#if defined(_MSC_VER) || defined(__MINGW32__)
    char env_value[4096];
    std::size_t len = 0;
    if (const auto error = getenv_s(&len, env_value, sizeof(env_value) - 1, env_var); error != 0 || len == 0)
    {
        return {};
    }
#else
    const char* env_value = getenv(env_var);
    if (env_value == nullptr) return {};
#endif

    Paths filepaths;
    const std::string paths(env_value);

    // 按分隔符切分；末尾残留的非空片段作为最后一项。
    std::string::size_type start = 0;
    std::string::size_type end = 0;
    while ((end = paths.find_first_of(env_path_delimiter, start)) != std::string::npos)
    {
        filepaths.push_back(paths.substr(start, end - start));
        start = end + 1;
    }

    const std::string last_path(paths, start, std::string::npos);
    if (!last_path.empty()) filepaths.push_back(last_path);

    return filepaths;
}

// MinGW 下 S_ISDIR 可能未定义，用 _S_IFDIR 兜底定义。
#if !defined(S_ISDIR)
#    if defined(_S_IFDIR) && !defined(__S_IFDIR)
#        define __S_IFDIR _S_IFDIR
#    endif
#    define S_ISDIR(mode) (mode & __S_IFDIR)
#endif

FileType file_type(const Path& path)
{
#if defined(_MSC_VER) || defined(__MINGW32__)
    struct __stat64 stbuf;
    if (_wstat64(path.c_str(), &stbuf) != 0) return FileType::FileNotFound;
#elif defined(__APPLE__)
    struct stat stbuf;
    if (stat(path.c_str(), &stbuf) != 0) return FileType::FileNotFound;
#else
    struct stat64 stbuf;
    if (stat64(path.c_str(), &stbuf) != 0) return FileType::FileNotFound;
#endif

    if ((stbuf.st_mode & S_IFDIR) != 0)
        return FileType::Directory;
    else if ((stbuf.st_mode & S_IFREG) != 0)
        return FileType::RegularFile;
    else
        return FileType::FileNotFound;
}

bool file_exists(const Path& path)
{
#if defined(_MSC_VER) || defined(__MINGW32__)
    return _waccess(path.c_str(), 0) == 0;
#else
    return access(path.c_str(), F_OK) == 0;
#endif
}

Path find_file(const Path& filename, const Paths& paths)
{
    for (auto path : paths)
    {
        const Path full_path = path / filename;
        if (file_exists(full_path))
        {
            return full_path;
        }
    }
    return {};
}

Path find_file(const Path& filename, const IoOptions* options)
{
    if (options)
    {
        // 自定义查找回调优先分流：插件可接管整个搜索策略（如从打包资源取文件）。
        if (options->find_file_callback)
        {
            return options->find_file_callback(filename, options);
        }

        if (!options->paths.empty())
        {
            // 依据 check_filename_hint 控制「原文件名直查」的位置：
            //   - First：先直查原文件名，未命中再搜 paths；
            //   - Last：先搜 paths，未命中再直查原文件名；
            //   - OnlyCheckPaths：只搜 paths，不直查。
            if (options->check_filename_hint == IoOptions::FindFileHint::CheckOriginalFilenameExistsFirst && file_exists(filename))
            {
                return filename;
            }

            if (auto path = find_file(filename, options->paths))
            {
                return path;
            }

            if (options->check_filename_hint == IoOptions::FindFileHint::CheckOriginalFilenameExistsLast && file_exists(filename))
            {
                return filename;
            }
            return {};
        }
    }

    return file_exists(filename) ? filename : Path();
}

bool make_directory(const Path& path)
{
    // 从目标路径向上回溯，收集所有尚不存在的目录，再自上而下逐层创建。
    std::vector<Path> directories_to_create;
    Path trimmed_path = path;
    while (trimmed_path && !file_exists(trimmed_path))
    {
        directories_to_create.push_back(trimmed_path);
        trimmed_path = file_path(trimmed_path);
    }

    for (auto itr = directories_to_create.rbegin(); itr != directories_to_create.rend(); ++itr)
    {
        const Path directory_to_create = *itr;

        // 跳过 "C:" 这类盘符前缀（它不是可创建的目录）。
        if (directory_to_create.size() == 2 && directory_to_create[1] == ':')
        {
            continue;
        }

#if defined(_MSC_VER) || defined(__MINGW32__)
        if (const int status = _wmkdir(directory_to_create.c_str()); status != 0)
#else // POSIX
        if (const int status = mkdir(directory_to_create.c_str(), 0755); status != 0)
#endif
        {
            // 已存在（EEXIST）不算失败：填充文件缓存时会并发命中同一目录，属正常情况。
            // 其余失败原因（权限/磁盘等）以 debug 级别输出，供排障。
            asg::debug("make_directory({}) failed, errno={}", directory_to_create, errno);
            return false;
        }
    }

    return true;
}

Path executable_file_path()
{
    Path path;

#if defined(_WIN32)
    TCHAR buf[PATH_MAX + 1];
    const DWORD result = GetModuleFileName(NULL, buf, static_cast<DWORD>(std::size(buf) - 1));
    if (result && result < std::size(buf)) path = buf;
#elif defined(__linux__)
    // readlink 不追加终止符，缓冲区写满时说明长度不足，需扩容重试。
    std::string buffer(1024, '\0');
    ssize_t len = 0;
    while ((len = ::readlink("/proc/self/exe", buffer.data(), buffer.size())) == static_cast<ssize_t>(buffer.size()))
    {
        buffer.resize(buffer.size() * 2, '\0');
    }
    if (len > 0)
    {
        buffer.resize(static_cast<std::size_t>(len));
        path = buffer;
    }
#elif defined(__APPLE__)
#    if TARGET_OS_MAC
    char real_path_name[PATH_MAX + 1];
    char buf[PATH_MAX + 1];
    uint32_t size = static_cast<uint32_t>(sizeof(buf));

    if (!_NSGetExecutablePath(buf, &size))
    {
        // _NSGetExecutablePath 可能返回符号链接，realpath 解析为真实路径。
        if (realpath(buf, real_path_name) != nullptr) path = real_path_name;
    }
#    else
    // iOS / 模拟器 / Mac Catalyst 等平台暂不支持。
#    endif
#endif
    return path;
}

FILE* fopen(const Path& path, const char* mode)
{
#if defined(_MSC_VER) || defined(__MINGW32__)
    // Windows 下走宽字符版本，保证含非 ASCII 字符的路径也能正常打开。
    std::wstring w_mode;
    convert_utf(mode, w_mode);

    FILE* file = nullptr;
    const auto error_no = _wfopen_s(&file, path.c_str(), w_mode.c_str());
    return error_no == 0 ? file : nullptr;
#else
    return ::fopen(path.c_str(), mode);
#endif
}

#if defined(_MSC_VER) || defined(__MINGW32__)
// Windows 实现：FindFirstFileW / FindNextFileW 遍历目录。
Paths directory_contents(const Path& directory_name)
{
    WIN32_FIND_DATAW ffd;

    const auto search_folder = directory_name / "*";
    const auto handle = FindFirstFileW(search_folder.c_str(), &ffd);
    if (handle == INVALID_HANDLE_VALUE) return {};

    Paths paths;
    do
    {
        paths.push_back(ffd.cFileName);
    } while (FindNextFileW(handle, &ffd) != 0);

    FindClose(handle);

    return paths;
}
#else
// POSIX 实现：opendir / readdir 遍历目录。
#    include <dirent.h>
Paths directory_contents(const Path& directory_name)
{
    auto* handle = opendir(directory_name.c_str());
    if (handle == nullptr) return {};

    Paths paths;
    dirent* rc = nullptr;
    while ((rc = readdir(handle)) != nullptr)
    {
        paths.push_back(rc->d_name);
    }

    closedir(handle);

    return paths;
}
#endif

} // namespace asg
