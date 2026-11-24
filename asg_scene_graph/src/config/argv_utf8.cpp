// argv 的 UTF-8 转换（见 include/asg/config/argv_utf8.h 的说明）。
//
// Windows 上 `main` 的 `argv` 是系统 ANSI 代码页（中文 Windows = GBK/CP936）。
// 这里改用 `GetCommandLineW` + `CommandLineToArgvW` 拿宽字符参数，再逐项转 UTF-8。

#include <asg/config/argv_utf8.h>

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  define NOMINMAX
#  include <windows.h>
#  include <shellapi.h> // CommandLineToArgvW
#endif

namespace asg::config
{
namespace
{
#if defined(_WIN32)
std::string wide_to_utf8(const wchar_t* text)
{
    if (text == nullptr)
    {
        return {};
    }
    // 先用 -1（含结尾 NUL）问长度，再按 UTF-8 写。`size - 1` 去掉结尾 NUL。
    const int size = ::WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 0)
    {
        return {};
    }
    std::string out(static_cast<std::size_t>(size - 1), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
    return out;
}
#endif
} // namespace

ArgvUtf8::ArgvUtf8(int argc, char** argv)
{
#if defined(_WIN32)
    int wide_argc = 0;
    if (LPWSTR* wide_argv = ::CommandLineToArgvW(::GetCommandLineW(), &wide_argc); wide_argv != nullptr)
    {
        storage_.reserve(static_cast<std::size_t>(wide_argc));
        for (int i = 0; i < wide_argc; ++i)
        {
            storage_.push_back(wide_to_utf8(wide_argv[i]));
        }
        ::LocalFree(wide_argv);
        argc_ = wide_argc;
    }
#endif

    // 非 Windows，或上面的宽字符路径失败 ⇒ 原样拷贝（不改调用方的 argv）。
    if (storage_.empty())
    {
        storage_.reserve(static_cast<std::size_t>(argc));
        for (int i = 0; i < argc; ++i)
        {
            storage_.push_back(argv[i] != nullptr ? argv[i] : "");
        }
        argc_ = argc;
    }

    // ⚠️ `storage_` 在构造后不再增删 ⇒ `data()` 地址稳定，可安全取裸指针。
    argv_.reserve(storage_.size() + 1);
    for (std::string& item : storage_)
    {
        argv_.push_back(item.data());
    }
    argv_.push_back(nullptr); // C 约定：argv[argc] == nullptr
}

} // namespace asg::config
