#pragma once

// ---------------------------------------------------------------------------
// 路径编码工具（Windows 中文路径的"检测 + 转换"）。
//
// 背景：`main(int argc, char** argv)` 的 `argv` 是**系统 ANSI**（中文 Windows = GBK/CP936），
// 而 `asg::Path` 内部是 **UTF-16**（Windows）/ UTF-8（POSIX），`Path(const std::string&)`
// 会把输入**当 UTF-8** ⇒ 直接 `Path{argv[1]}` 会乱码。
//
// 两个能力（用户 2026-10-29 明确要的）：
//   - `path_from_argv(const char*)`：按**系统 ANSI** 解码 argv → `Path`（检测 + 转换一体）；
//   - `path_to_ansi(const Path&)`：转回**系统 ANSI** 的 `std::string`（给只认 `const char*`
//     的旧 API / 第三方库，如 generic-osgb 的 `std::ifstream` 入口）。
//
// 平台：
//   - Windows：`MultiByteToWideChar` / `WideCharToMultiByte`（CP_ACP）；
//   - POSIX：argv 本来就是 UTF-8，直接透传。
// ---------------------------------------------------------------------------

#include <asg/io/path.h>

#include <string>

#if defined(_WIN32)
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#endif

namespace asg
{

// 从 `main` 的 argv（系统 ANSI 编码）构造 Path。
inline Path path_from_argv(const char* arg)
{
    if (arg == nullptr)
    {
        return Path{};
    }
#if defined(_WIN32)
    // CP_ACP = 系统 ANSI（中文 Windows = GBK）。
    const int len = ::MultiByteToWideChar(CP_ACP, 0, arg, -1, nullptr, 0);
    if (len <= 0)
    {
        return Path{};
    }
    std::wstring wide(static_cast<std::size_t>(len), L'\0');
    ::MultiByteToWideChar(CP_ACP, 0, arg, -1, wide.data(), len);
    if (!wide.empty() && wide.back() == L'\0')
    {
        wide.pop_back();
    }
    return Path{wide};
#else
    return Path{std::string{arg}}; // POSIX：argv 本来就是 UTF-8
#endif
}

// 把 Path 转成系统 ANSI 的 std::string（给只认 const char* 的旧 API / 第三方库）。
inline std::string path_to_ansi(const Path& path)
{
#if defined(_WIN32)
    const std::wstring wide = path.wstring();
    if (wide.empty())
    {
        return {};
    }
    const int len = ::WideCharToMultiByte(CP_ACP, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0)
    {
        return {};
    }
    std::string ansi(static_cast<std::size_t>(len), '\0');
    ::WideCharToMultiByte(CP_ACP, 0, wide.c_str(), -1, ansi.data(), len, nullptr, nullptr);
    if (!ansi.empty() && ansi.back() == '\0')
    {
        ansi.pop_back();
    }
    return ansi;
#else
    return path.string(); // POSIX：UTF-8
#endif
}

} // namespace asg
