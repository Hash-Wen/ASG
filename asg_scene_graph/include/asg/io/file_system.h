#pragma once

#include <asg/export.h>

#include <asg/io/path.h>

#include <cstdio>
#include <string>

namespace asg
{

// IoOptions 定义在 io 阶段 5（io_options.h）。此处仅需指针参数，故前向声明即可，
// 避免 file_system.h 反向依赖 io_options.h（后者依赖 file_system.h，会形成循环）。
class IoOptions;

// ---------------------------------------------------------------------------
// 文件系统工具（参考 vsg/io/FileSystem.h）
//
// 提供环境变量读取、文件/目录查询与创建、可执行文件定位，以及适配 Path 的
// fopen。所有涉及平台 API 的差异（Win32 宽字符 API / POSIX）都封闭在
// file_system.cpp 内部，本头文件保持平台无关。
//
// 与 VSG 原版差异（命名整改，对齐 asg 规范「getter 不加 get_ 前缀」）：
//   getEnv -> env、getEnvPaths -> env_paths、getDirectoryContents -> directory_contents，
//   其余 camelCase 名（filePath/fileExtension/makeDirectory 等）一并改 snake_case。
// ---------------------------------------------------------------------------

// 读取指定环境变量的值；变量不存在时返回空串。
[[nodiscard]] extern ASG_API std::string env(const char* env_var);

// 解析指定环境变量为路径列表，按平台分隔符切分（Windows 为 ';'，其余为 ':'）。
[[nodiscard]] extern ASG_API Paths env_paths(const char* env_var);

// 解析多个环境变量，合并为一份路径列表（顺序为参数顺序）。
// 用 C++17 折叠表达式展开，取代 VSG 原版的递归模板实例化。
template<typename... Args>
[[nodiscard]] Paths env_paths(const char* env_var, Args... args)
{
    Paths paths = env_paths(env_var);
    const auto append_paths = [&paths](const Paths& more) { paths.insert(paths.end(), more.begin(), more.end()); };
    (append_paths(env_paths(args)), ...);
    return paths;
}

// 查询路径在文件系统中的实际类型（不存在 / 普通文件 / 目录）。
[[nodiscard]] extern ASG_API FileType file_type(const Path& path);

// 指定路径是否存在（不区分文件与目录）。
[[nodiscard]] extern ASG_API bool file_exists(const Path& path);

// 在给定路径列表中查找 filename，返回首个命中的完整路径；全部未命中返回空路径。
[[nodiscard]] extern ASG_API Path find_file(const Path& filename, const Paths& paths);

// 在 options 携带的搜索路径中查找 filename。
// options 为空时退化为「filename 本身是否存在」。
extern ASG_API Path find_file(const Path& filename, const IoOptions* options);

// 创建目录（含多级父目录）。已存在或创建成功返回 true，失败返回 false。
extern ASG_API bool make_directory(const Path& path);

// 读取目录内容；路径不是目录或打开失败时返回空列表。
[[nodiscard]] extern ASG_API Paths directory_contents(const Path& directory_name);

// 返回当前正在执行的程序自身的完整路径。
[[nodiscard]] extern ASG_API Path executable_file_path();

// 以 C 风格 fopen 打开文件，适配 Path（Windows 下走宽字符版本以支持非 ASCII 路径）。
// 失败返回 nullptr。
extern ASG_API FILE* fopen(const Path& path, const char* mode);

} // namespace asg
