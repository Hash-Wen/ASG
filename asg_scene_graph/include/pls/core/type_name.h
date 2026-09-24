#pragma once

#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <typeinfo>
#include <utility>

#if defined(__GNUC__) || defined(__clang__)
#include <cxxabi.h>
#endif

namespace pls
{

// ---------------------------------------------------------------------------
// type_name<T>()
//
// 编译期类型 T 的可读名称，参考 vsg::type_name 设计。用于调试日志、序列化、
// 错误消息等场景。
//
// 平台差异：
//   - MSVC：typeid(T).name() 直接返回可读名（如 "class pls::Group"），
//     裁剪编译器前缀即可；
//   - GCC/Clang：typeid(T).name() 返回 mangled 名，需 __cxa_demangle
//     （编译器运行时的内置函数，无第三方依赖）还原。
// 两路最终都去除 "pls::" 命名空间限定（含模板参数中的），返回如 "Group"、
// "ref_ptr<Group>"。
//
// 注意：依赖 RTTI（typeid），与 ref_ptr::cast 的动态转型前提一致。
// ---------------------------------------------------------------------------

namespace detail
{

// 去除编译器关键字前缀与所有 pls:: 限定。
inline std::string strip_qualifiers(const char* name)
{
    std::string result = name;
#if defined(_MSC_VER)
    // MSVC 的 typeid 名会在每个类/结构/枚举类型前加关键字前缀，嵌套模板
    // 参数也不例外（如 "class pls::ref_ptr<class pls::Group>"），需全局去除。
    const std::string prefixes[] = {"class ", "struct ", "enum "};
    for (const auto& prefix : prefixes)
    {
        std::string::size_type pos = 0;
        while ((pos = result.find(prefix, pos)) != std::string::npos)
        {
            result.erase(pos, prefix.size());
        }
    }
#endif
    std::string::size_type pos = 0;
    while ((pos = result.find("pls::", pos)) != std::string::npos)
    {
        result.erase(pos, 5);
    }
    // MSVC 嵌套模板的 "> >"（模板参数尾部 + 外层模板结尾）规范化为 ">>"：
    // typeid 名如 "Array<Vec3<float> >" 中间的空格会让 ascii 序列化按
    // istream >> 分词时把类名截断成 "Array<Vec3<float>"（create 未命中）。
    // GCC/Clang demangle 后即 ">>"，此规范化对两者幂等、安全。
    pos = 0;
    while ((pos = result.find("> >", pos)) != std::string::npos)
    {
        result.erase(pos + 1, 1);
    }
    // 内置类型名跨编译器统一到 cstdint 别名：MSVC typeid 展开（uint16_t ->
    // "unsigned short"）、GCC/Clang demangle 形式（"short unsigned int"）
    // 均含空格且互不一致。空格会让 ascii 序列化按 istream >> 分词时把类名
    // 截断（"Array<unsigned short>" -> "Array<unsigned"），故统一规范化。
    // 只替换「含空格」的展开名（分词唯一杀手）：无空格的原生名（int/float/
    // double/long 等）保持原样，与 type_name 既有断言一致。按最长优先替换，
    // 避免子串部分替换（如 "unsigned long long" 先于 "unsigned long"）。
    const std::pair<const char*, const char*> builtin_names[] = {
        {"long long unsigned int", "uint64_t"},
        {"unsigned long long", "uint64_t"},
        {"long long int", "int64_t"},
        {"short unsigned int", "uint16_t"},
        {"long unsigned int", "uint32_t"},
        {"unsigned long", "uint32_t"},
        {"unsigned short", "uint16_t"},
        {"unsigned int", "uint32_t"},
        // 注意顺序：unsigned char 是 signed char 的超串（含 "signed char" 子串），
        // 必须先替换较长的 unsigned char，否则 uint8_t 会被错切成 "unint8_t"。
        {"unsigned char", "uint8_t"},
        {"signed char", "int8_t"},
        {"long long", "int64_t"},
        {"long int", "int32_t"},
        {"short int", "int16_t"},
    };
    for (const auto& [from, to] : builtin_names)
    {
        pos = 0;
        while ((pos = result.find(from, pos)) != std::string::npos)
        {
            result.replace(pos, std::strlen(from), to);
            pos += std::strlen(to);
        }
    }
    return result;
}

} // namespace detail

template<typename T>
[[nodiscard]] std::string type_name()
{
#if defined(_MSC_VER)
    return detail::strip_qualifiers(typeid(T).name());
#elif defined(__GNUC__) || defined(__clang__)
    // __cxa_demangle 的结果由 free 释放；失败（非零状态）时退回原始 mangled 名。
    int status = 0;
    std::unique_ptr<char, decltype(&std::free)> demangled(
        abi::__cxa_demangle(typeid(T).name(), nullptr, nullptr, &status), &std::free);
    if (status == 0 && demangled)
    {
        return detail::strip_qualifiers(demangled.get());
    }
    return typeid(T).name();
#else
    return detail::strip_qualifiers(typeid(T).name());
#endif
}

} // namespace pls
