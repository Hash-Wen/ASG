#pragma once

#include <asg/export.h>

#include <concepts>
#include <string>

namespace asg
{

// ---------------------------------------------------------------------------
// convert_utf —— UTF-8 / UTF-16 编码互转（参考 vsg::convert_utf）
//
// Path 在 Windows 下用 wchar_t（UTF-16）、POSIX 下用 char（UTF-8）存储，
// 因此需要一套统一的转换入口，让上层无需关心平台的字符宽度差异。
//
// 重载集分三类，命名一致、靠参数类型分派：
//   1. 真正做编码转换的两个 extern 函数（UTF-8 <-> 宽字符），实现见 convert_utf.cpp；
//   2. 同类型直传（string->string、wstring->wstring 等），无需转换；
//   3. 单字符版本与便捷模板（把转换结果作为返回值）。
//
// 与 VSG 原版差异：
//   - 便捷模板加 utf_string 概念约束（C++20），错误在调用点即报，而非深入模板内部；
//   - 便捷模板加 [[nodiscard]]，避免"转换结果被丢弃"这类静默 bug。
// ---------------------------------------------------------------------------

// 可参与转换的字符串类型（用于便捷模板的约束）。
template<typename T>
concept utf_string = std::same_as<T, std::string> || std::same_as<T, std::wstring>
#if defined(__cpp_char8_t)
                     || std::same_as<T, std::u8string>
#endif
    ;

// --- 真正做编码转换的两个函数（实现见 convert_utf.cpp）----------------------

// 将 UTF-8 字符串按当前平台宽字符编码解码（Windows 下为 UTF-16）。
extern ASG_API void convert_utf(const std::string& src, std::wstring& dst);

// 将宽字符串（Windows 下为 UTF-16）编码为 UTF-8 字符串。
extern ASG_API void convert_utf(const std::wstring& src, std::string& dst);

// --- 同类型直传（无需编码转换）---------------------------------------------

inline void convert_utf(const std::string& src, std::string& dst) { dst = src; }
inline void convert_utf(const std::wstring& src, std::wstring& dst) { dst = src; }

#if defined(__cpp_char8_t)
inline void convert_utf(const std::u8string& src, std::u8string& dst) { dst = src; }

// 宽字符串 -> UTF-8：先转成 std::string，再逐字节拷入 u8string。
inline void convert_utf(const std::wstring& src, std::u8string& dst)
{
    std::string temp_dst;
    convert_utf(src, temp_dst);
    dst.assign(temp_dst.begin(), temp_dst.end());
}

// UTF-8 -> 宽字符串：先按字节还原成 std::string，再走宽字符转换。
inline void convert_utf(const std::u8string& src, std::wstring& dst)
{
    const std::string temp_src(src.begin(), src.end());
    convert_utf(temp_src, dst);
}

inline void convert_utf(const char8_t c, std::u8string& dst)
{
    dst.clear();
    dst.push_back(c);
}
inline void convert_utf(const char8_t c, std::string& dst)
{
    dst.clear();
    dst.push_back(c);
}
inline void convert_utf(const char8_t c, std::wstring& dst)
{
    dst.clear();
    dst.push_back(static_cast<wchar_t>(c));
}

// UTF-8 字符串 -> 指定字符串类型 T（便捷模板，返回转换结果）。
template<utf_string T>
[[nodiscard]] T convert_utf(const std::u8string& src)
{
    T dst;
    convert_utf(src, dst);
    return dst;
}
#endif

// --- 单字符版本 -------------------------------------------------------------

inline void convert_utf(const char c, std::string& dst)
{
    dst.clear();
    dst.push_back(c);
}
inline void convert_utf(const char c, std::wstring& dst)
{
    dst.clear();
    dst.push_back(static_cast<wchar_t>(c));
}

// 单个宽字符可能是代理对的一半，故先组装成单字符宽串再整体转换。
inline void convert_utf(const wchar_t c, std::string& dst)
{
    std::wstring src;
    src.push_back(c);
    convert_utf(src, dst);
}
inline void convert_utf(const wchar_t c, std::wstring& dst)
{
    dst.clear();
    dst.push_back(c);
}

// --- 便捷模板（把转换结果作为返回值）----------------------------------------

// UTF-8 字符串 -> 指定类型 T。
template<utf_string T>
[[nodiscard]] T convert_utf(const std::string& src)
{
    T dst;
    convert_utf(src, dst);
    return dst;
}

// C 风格 UTF-8 字符串 -> 指定类型 T（依赖 const char* 到 string 的隐式转换）。
template<utf_string T>
[[nodiscard]] T convert_utf(const char* src)
{
    T dst;
    convert_utf(src, dst);
    return dst;
}

// 单个窄字符 -> 指定类型 T。
template<utf_string T>
[[nodiscard]] T convert_utf(const char c)
{
    T dst;
    convert_utf(c, dst);
    return dst;
}

// 宽字符串 -> 指定类型 T。
template<utf_string T>
[[nodiscard]] T convert_utf(const std::wstring& src)
{
    T dst;
    convert_utf(src, dst);
    return dst;
}

// C 风格宽字符串 -> 指定类型 T。
template<utf_string T>
[[nodiscard]] T convert_utf(const wchar_t* src)
{
    T dst;
    convert_utf(src, dst);
    return dst;
}

// 单个宽字符 -> 指定类型 T。
template<utf_string T>
[[nodiscard]] T convert_utf(const wchar_t c)
{
    T dst;
    convert_utf(c, dst);
    return dst;
}

} // namespace asg
