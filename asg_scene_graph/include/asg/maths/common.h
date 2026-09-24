#pragma once

// ---------------------------------------------------------------------------
// 通用数学定义，参考 VulkanSceneGraph 的 vsg::maths::common 迁移（原版 MIT
// License）。提供：π 常量（PI / PIf）、角度↔弧度换算、平方、Hermite 插值
// （smoothstep）、线性插值（mix），以及跨平台 long double 位宽查询。
//
// 与原版差异：
//   - 精简冗余 include（原版引入 mat3/mat4/quat/vec3/ConstVisitor/visit，
//     本文件实际仅依赖 numbers）；
//   - numbers 结构体 → Numbers（PascalCase）；
//   - smoothstep/mix 加 constexpr + noexcept（纯算术，可编译期求值）；
//   - native_long_double_bits 实现拆到 src/maths/common.cpp。
//
// 依赖：pls/maths/numbers.h（Numbers<T>）、pls/export.h（ASG_API）、
//       <cstdint>（uint32_t）。不依赖任何图形 API。
// ---------------------------------------------------------------------------

#include <asg/export.h>
#include <asg/maths/numbers.h>

#include <cstdint>

namespace asg
{

// π 常量（float 版本）。PI / PIf 保留大写，与 Numbers<T>::PI() 一致
// （数学常量 π 的惯例，延续 numbers.h 的特例）。
constexpr float PIf = Numbers<float>::PI();

// π 常量（double 版本），见上说明。
constexpr double PI = Numbers<double>::PI();

// 角度 → 弧度。
constexpr float radians(float degrees) noexcept { return degrees * Numbers<float>::degrees_to_radians(); }
constexpr double radians(double degrees) noexcept { return degrees * Numbers<double>::degrees_to_radians(); }

// 弧度 → 角度。
constexpr float degrees(float radians) noexcept { return radians * Numbers<float>::radians_to_degrees(); }
constexpr double degrees(double radians) noexcept { return radians * Numbers<double>::radians_to_degrees(); }

// 平方（value * value）。
constexpr float square(float value) noexcept { return value * value; }
constexpr double square(double value) noexcept { return value * value; }

// 区间 Hermite 插值：x <= edge0 返回 edge0，x >= edge1 返回 edge1，区间内做
// 三次平滑过渡，返回 edge0 ~ edge1 之间的值（与 vsg 原版语义一致）。
template<typename T>
constexpr T smoothstep(T edge0, T edge1, T x) noexcept
{
    if (x <= edge0) return edge0;
    if (x >= edge1) return edge1;
    T r = (x - edge0) / (edge1 - edge0);
    return edge0 + (r * r * (Numbers<T>::three() - Numbers<T>::two() * r)) * (edge1 - edge0);
}

// 标准 Hermite 插值（0 ~ 1 区间）：r <= 0 返回 0，r >= 1 返回 1。
template<typename T>
constexpr T smoothstep(T r) noexcept
{
    if (r <= Numbers<T>::zero()) return Numbers<T>::zero();
    if (r >= Numbers<T>::one()) return Numbers<T>::one();
    return r * r * (Numbers<T>::three() - Numbers<T>::two() * r);
}

// 线性插值：r = 0 返回 start，r = 1 返回 end。
template<typename T>
constexpr T mix(T start, T end, T r) noexcept
{
    T one_minus_r = Numbers<T>::one() - r;
    return start * one_minus_r + end * r;
}

// 返回当前平台 long double 的有效位数（64 / 80 / 128）。
// Visual Studio 默认 64 位（存 8 字节）；Linux x86_64 默认 80 位（存 16 字节）；
// 部分架构支持完整 128 位。用于二进制序列化时跨平台对齐。
extern ASG_API uint32_t native_long_double_bits();

} // namespace asg
