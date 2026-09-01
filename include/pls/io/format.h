#pragma once

// ---------------------------------------------------------------------------
// std::formatter 特化
//
// 为 PLS 的数学类型与路径类型提供 std::format / std::format_to 支持，使
// Logger（io 阶段 3）能用 C++20 的 std::format 取代 ostringstream 做字符串
// 拼接——后者需构造流对象并加载 locale facet，性能显著更差。
//
// 为什么放在 io 域而非 maths 域：
//   格式化属于「输出」关注点，与序列化（stream.h）同属 io 职责；maths 域
//   保持纯粹的数学概念，不掺入格式化逻辑。集中一处也便于统一维护。
//
// 与 stream.h 的 operator<< 的关系（不是重复，是分工）：
//   - operator<< / >> 服务于**序列化**：双向、紧凑、可解析（如 AsciiOutput）；
//   - formatter 服务于**日志输出**：单向、面向人眼，格式可更可读。
//   std::format 没有「输入」对应物，无法替代 operator>>，故两者并存。
//
// 关于特化位置：std::formatter 必须在 std 命名空间内特化，这是标准允许的
// （对程序定义类型特化 std 模板）。特化需在类型完整定义之后，故本头文件
// 包含各类型头文件。
// ---------------------------------------------------------------------------

#include <pls/io/path.h>
#include <pls/maths/box.h>
#include <pls/maths/mat2.h>
#include <pls/maths/mat3.h>
#include <pls/maths/mat4.h>
#include <pls/maths/plane.h>
#include <pls/maths/quat.h>
#include <pls/maths/sphere.h>
#include <pls/maths/vec2.h>
#include <pls/maths/vec3.h>
#include <pls/maths/vec4.h>

#include <format>
#include <string_view>

// ---------------------------------------------------------------------------
// 一个共用基类：让所有特化共享「不接受格式说明符」的 parse 实现。
//
// PLS 的格式化需求目前只需默认输出（不带 {:.3f} 之类的说明符），故统一在
// parse 中要求格式串为空或 '}'，否则抛 format_error。
// ---------------------------------------------------------------------------
template<typename T>
struct pls_formatter_base
{
    constexpr auto parse(std::format_parse_context& ctx)
    {
        auto it = ctx.begin();
        // 不支持格式说明符：遇到非 '}' 即视为格式串非法。
        if (it != ctx.end() && *it != '}')
        {
            throw std::format_error("PLS 类型的 formatter 不支持格式说明符");
        }
        return it;
    }
};

// --- Vec2 -------------------------------------------------------------------

template<typename T>
struct std::formatter<pls::Vec2<T>> : pls_formatter_base<pls::Vec2<T>>
{
    template<typename FormatContext>
    auto format(const pls::Vec2<T>& v, FormatContext& ctx) const
    {
        return std::format_to(ctx.out(), "({}, {})", v.x, v.y);
    }
};

// --- Vec3 -------------------------------------------------------------------

template<typename T>
struct std::formatter<pls::Vec3<T>> : pls_formatter_base<pls::Vec3<T>>
{
    template<typename FormatContext>
    auto format(const pls::Vec3<T>& v, FormatContext& ctx) const
    {
        return std::format_to(ctx.out(), "({}, {}, {})", v.x, v.y, v.z);
    }
};

// --- Vec4 -------------------------------------------------------------------

template<typename T>
struct std::formatter<pls::Vec4<T>> : pls_formatter_base<pls::Vec4<T>>
{
    template<typename FormatContext>
    auto format(const pls::Vec4<T>& v, FormatContext& ctx) const
    {
        return std::format_to(ctx.out(), "({}, {}, {}, {})", v.x, v.y, v.z, v.w);
    }
};

// --- Quat -------------------------------------------------------------------

template<typename T>
struct std::formatter<pls::Quat<T>> : pls_formatter_base<pls::Quat<T>>
{
    template<typename FormatContext>
    auto format(const pls::Quat<T>& q, FormatContext& ctx) const
    {
        // w 为实部，放在末位与构造顺序（x, y, z, w）一致。
        return std::format_to(ctx.out(), "({}, {}, {}, {})", q.x, q.y, q.z, q.w);
    }
};

// --- Plane（法线 + 距离）-----------------------------------------------------

template<typename T>
struct std::formatter<pls::Plane<T>> : pls_formatter_base<pls::Plane<T>>
{
    template<typename FormatContext>
    auto format(const pls::Plane<T>& p, FormatContext& ctx) const
    {
        return std::format_to(ctx.out(), "({}, {}, {}, {})", p.value[0], p.value[1], p.value[2], p.value[3]);
    }
};

// --- Sphere（球心 + 半径）----------------------------------------------------

template<typename T>
struct std::formatter<pls::Sphere<T>> : pls_formatter_base<pls::Sphere<T>>
{
    template<typename FormatContext>
    auto format(const pls::Sphere<T>& s, FormatContext& ctx) const
    {
        return std::format_to(ctx.out(), "(center({}, {}, {}), r{})", s.x, s.y, s.z, s.r);
    }
};

// --- Box（最小角 + 最大角）---------------------------------------------------

template<typename T>
struct std::formatter<pls::Box<T>> : pls_formatter_base<pls::Box<T>>
{
    template<typename FormatContext>
    auto format(const pls::Box<T>& b, FormatContext& ctx) const
    {
        return std::format_to(ctx.out(), "[min{} max{}]", b.min, b.max);
    }
};

// --- Mat2 / Mat3 / Mat4 -----------------------------------------------------
//
// 矩阵为列主序（value[列][行]），但按数学书写习惯**逐行**打印：外层遍历行、
// 内层遍历列，与 stream.h 保持一致。
// ---------------------------------------------------------------------------

template<typename T>
struct std::formatter<pls::Mat2<T>> : pls_formatter_base<pls::Mat2<T>>
{
    template<typename FormatContext>
    auto format(const pls::Mat2<T>& m, FormatContext& ctx) const
    {
        auto out = ctx.out();
        out = std::format_to(out, "\n    {} {}\n    {} {}", m(0, 0), m(1, 0), m(0, 1), m(1, 1));
        return out;
    }
};

template<typename T>
struct std::formatter<pls::Mat3<T>> : pls_formatter_base<pls::Mat3<T>>
{
    template<typename FormatContext>
    auto format(const pls::Mat3<T>& m, FormatContext& ctx) const
    {
        auto out = ctx.out();
        out = std::format_to(out, "\n    {} {} {}", m(0, 0), m(1, 0), m(2, 0));
        out = std::format_to(out, "\n    {} {} {}", m(0, 1), m(1, 1), m(2, 1));
        out = std::format_to(out, "\n    {} {} {}", m(0, 2), m(1, 2), m(2, 2));
        return out;
    }
};

template<typename T>
struct std::formatter<pls::Mat4<T>> : pls_formatter_base<pls::Mat4<T>>
{
    template<typename FormatContext>
    auto format(const pls::Mat4<T>& m, FormatContext& ctx) const
    {
        auto out = ctx.out();
        out = std::format_to(out, "\n    {} {} {} {}", m(0, 0), m(1, 0), m(2, 0), m(3, 0));
        out = std::format_to(out, "\n    {} {} {} {}", m(0, 1), m(1, 1), m(2, 1), m(3, 1));
        out = std::format_to(out, "\n    {} {} {} {}", m(0, 2), m(1, 2), m(2, 2), m(3, 2));
        out = std::format_to(out, "\n    {} {} {} {}", m(0, 3), m(1, 3), m(2, 3), m(3, 3));
        return out;
    }
};

// --- Path -------------------------------------------------------------------
//
// 内部按平台宽窄存储，统一以 UTF-8 文本输出（与 stream.h 的 operator<< 一致）。
// ---------------------------------------------------------------------------

template<>
struct std::formatter<pls::Path> : pls_formatter_base<pls::Path>
{
    template<typename FormatContext>
    auto format(const pls::Path& path, FormatContext& ctx) const
    {
        return std::format_to(ctx.out(), "{}", path.string());
    }
};
