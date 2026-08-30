#pragma once

// ---------------------------------------------------------------------------
// Vec2<T> 二维向量，参考 VulkanSceneGraph 的 vsg::t_vec2 迁移（原版 MIT
// License）。提供标量/向量算术、比较、长度、归一化、点积、叉积、线性插值等
// 常用运算，具体类型别名（vec2/dvec2/ivec2 等）覆盖浮点与整型。
//
// 命名说明：模板类命名为 Vec2（PascalCase，遵循 PLS 规范，vsg 原版为
// t_vec2）；具体别名保持小写（vec2/dvec2/ivec2 等），沿用图形 API/GLSL 的
// 通用惯例，与 vsg 生态一致（类比 ref_ptr 的 snake_case 例外）。
//
// 依赖：pls/maths/numbers.h（Numbers<T> 常量）。不依赖任何图形 API。
// ---------------------------------------------------------------------------

// 匿名 union/struct 组合是 GCC/Clang 的扩展（C++ 标准仅支持匿名 union，
// 不支持 union 内的匿名 struct），用于提供 x/y、r/g、s/t 命名访问。为保留
// 与 vsg 一致的便利访问，此处对 GCC/Clang 屏蔽相关警告。
#if defined(__GNUC__)
#    pragma GCC diagnostic push
#    pragma GCC diagnostic ignored "-Wpedantic"
#endif
#if defined(__clang__)
#    pragma clang diagnostic push
#    pragma clang diagnostic ignored "-Wgnu-anonymous-struct"
#    pragma clang diagnostic ignored "-Wnested-anon-types"
#endif

#include <pls/maths/numbers.h>

#include <cmath>
#include <cstdint>
#include <type_traits>

namespace pls
{

// 二维向量模板，存储 2 个 value_type 分量，并保证内存连续（可直接 data()）。
template<typename T>
struct Vec2
{
    using value_type = T;

    union
    {
        value_type value[2]; // 连续分量数组，便于 data() 与批量操作
        struct
        {
            value_type x, y; // 空间坐标语义
        };
        struct
        {
            value_type r, g; // 颜色语义
        };
        struct
        {
            value_type s, t; // 纹理坐标语义
        };
    };

    // 默认构造：分量零初始化。
    constexpr Vec2() noexcept :
        value{} {}

    // 拷贝构造。
    constexpr Vec2(const Vec2& v) noexcept :
        value{v.x, v.y} {}

    // 拷贝赋值。
    constexpr Vec2& operator=(const Vec2&) = default;

    // 由两个分量构造。
    constexpr Vec2(value_type in_x, value_type in_y) noexcept :
        value{in_x, in_y} {}

    // 由不同类型向量显式转换构造（窄化需显式，故用 explicit）。
    template<typename R>
    constexpr explicit Vec2(const Vec2<R>& v) noexcept :
        value{static_cast<value_type>(v.x), static_cast<value_type>(v.y)} {}

    // 分量数量（编译期常量）。
    constexpr static std::size_t size() noexcept { return 2; }

    // 下标访问（无边界检查，与 vsg 一致）。
    value_type& operator[](std::size_t i) noexcept { return value[i]; }
    value_type operator[](std::size_t i) const noexcept { return value[i]; }

    // 由不同类型向量赋值。
    template<typename R>
    Vec2& operator=(const Vec2<R>& rhs) noexcept
    {
        value[0] = static_cast<value_type>(rhs[0]);
        value[1] = static_cast<value_type>(rhs[1]);
        return *this;
    }

    // 底层连续内存指针，便于与图形 API/批量运算对接。
    value_type* data() noexcept { return value; }
    const value_type* data() const noexcept { return value; }

    // 一次性设置两个分量。
    void set(value_type in_x, value_type in_y) noexcept
    {
        x = in_x;
        y = in_y;
    }

    // 逐分量加。
    Vec2& operator+=(const Vec2& rhs) noexcept
    {
        value[0] += rhs.value[0];
        value[1] += rhs.value[1];
        return *this;
    }

    // 逐分量减。
    Vec2& operator-=(const Vec2& rhs) noexcept
    {
        value[0] -= rhs.value[0];
        value[1] -= rhs.value[1];
        return *this;
    }

    // 标量乘（缩放）。
    Vec2& operator*=(value_type rhs) noexcept
    {
        value[0] *= rhs;
        value[1] *= rhs;
        return *this;
    }

    // 逐分量乘。
    Vec2& operator*=(const Vec2& rhs) noexcept
    {
        value[0] *= rhs.value[0];
        value[1] *= rhs.value[1];
        return *this;
    }

    // 向量乘标量（右）。
    friend constexpr Vec2 operator*(const Vec2& lhs, value_type rhs) noexcept
    {
        return Vec2(lhs[0] * rhs, lhs[1] * rhs);
    }

    // 标量乘向量（左）。
    friend constexpr Vec2 operator*(value_type lhs, const Vec2& rhs) noexcept
    {
        return Vec2(lhs * rhs[0], lhs * rhs[1]);
    }

    // 标量除。浮点类型用乘以倒数（更快），整型直接除。
    Vec2& operator/=(value_type rhs) noexcept
    {
        if constexpr (std::is_floating_point_v<value_type>)
        {
            value_type inv = Numbers<value_type>::one() / rhs;
            value[0] *= inv;
            value[1] *= inv;
        }
        else
        {
            value[0] /= rhs;
            value[1] /= rhs;
        }
        return *this;
    }

    // 显式 bool 转换：任一分量非零即为真（用于非零判断）。
    explicit operator bool() const noexcept
    {
        return value[0] != Numbers<value_type>::zero() || value[1] != Numbers<value_type>::zero();
    }
};

// 常用具体类型别名（float/double/long double 及整型）。
using vec2 = Vec2<float>;
using dvec2 = Vec2<double>;
using ldvec2 = Vec2<long double>;
using bvec2 = Vec2<int8_t>;
using svec2 = Vec2<int16_t>;
using ivec2 = Vec2<int32_t>;
using ubvec2 = Vec2<uint8_t>;
using usvec2 = Vec2<uint16_t>;
using uivec2 = Vec2<uint32_t>;

// 逐分量相等比较。
template<typename T>
[[nodiscard]] constexpr bool operator==(const Vec2<T>& lhs, const Vec2<T>& rhs) noexcept
{
    return lhs[0] == rhs[0] && lhs[1] == rhs[1];
}

// 逐分量不等比较。
template<typename T>
[[nodiscard]] constexpr bool operator!=(const Vec2<T>& lhs, const Vec2<T>& rhs) noexcept
{
    return lhs[0] != rhs[0] || lhs[1] != rhs[1];
}

// 字典序小于（先比 x，再比 y），用于容器排序。
template<typename T>
[[nodiscard]] constexpr bool operator<(const Vec2<T>& lhs, const Vec2<T>& rhs) noexcept
{
    if (lhs[0] < rhs[0]) return true;
    if (lhs[0] > rhs[0]) return false;
    return lhs[1] < rhs[1];
}

// 向量减。
template<typename T>
[[nodiscard]] constexpr Vec2<T> operator-(const Vec2<T>& lhs, const Vec2<T>& rhs) noexcept
{
    return Vec2<T>(lhs[0] - rhs[0], lhs[1] - rhs[1]);
}

// 一元取负。
template<typename T>
[[nodiscard]] constexpr Vec2<T> operator-(const Vec2<T>& v) noexcept
{
    return Vec2<T>(-v[0], -v[1]);
}

// 向量加。
template<typename T>
[[nodiscard]] constexpr Vec2<T> operator+(const Vec2<T>& lhs, const Vec2<T>& rhs) noexcept
{
    return Vec2<T>(lhs[0] + rhs[0], lhs[1] + rhs[1]);
}

// 向量逐分量乘。
template<typename T>
[[nodiscard]] constexpr Vec2<T> operator*(const Vec2<T>& lhs, const Vec2<T>& rhs) noexcept
{
    return Vec2<T>(lhs[0] * rhs[0], lhs[1] * rhs[1]);
}

// 向量除标量。浮点用倒数相乘（更快），整型直接除。
template<typename T>
[[nodiscard]] constexpr Vec2<T> operator/(const Vec2<T>& lhs, T rhs) noexcept
{
    if constexpr (std::is_floating_point_v<T>)
    {
        T inv = Numbers<T>::one() / rhs;
        return Vec2<T>(lhs[0] * inv, lhs[1] * inv);
    }
    else
    {
        return Vec2<T>(lhs[0] / rhs, lhs[1] / rhs);
    }
}

// 向量长度（欧氏范数）。
template<typename T>
[[nodiscard]] constexpr T length(const Vec2<T>& v) noexcept
{
    return std::sqrt(v[0] * v[0] + v[1] * v[1]);
}

// 向量长度平方（免开方，用于比较距离等场景）。
template<typename T>
[[nodiscard]] constexpr T length2(const Vec2<T>& v) noexcept
{
    return v[0] * v[0] + v[1] * v[1];
}

// 归一化（单位向量）。
template<typename T>
[[nodiscard]] constexpr Vec2<T> normalize(const Vec2<T>& v) noexcept
{
    return v / length(v);
}

// 点积。
template<typename T>
[[nodiscard]] constexpr T dot(const Vec2<T>& lhs, const Vec2<T>& rhs) noexcept
{
    return lhs[0] * rhs[0] + lhs[1] * rhs[1];
}

// 二维叉积：可视为 z=0 的三维向量叉积，返回结果向量的 z 分量，即两向量构成的
// 平行四边形有向面积（rhs 相对 lhs 顺时针时为负）。
template<typename T>
[[nodiscard]] constexpr T cross(const Vec2<T>& lhs, const Vec2<T>& rhs) noexcept
{
    return (lhs[0] * rhs[1] - rhs[0] * lhs[1]);
}

// 线性插值：start + (end - start) * r。
template<typename T>
[[nodiscard]] constexpr Vec2<T> mix(const Vec2<T>& start, const Vec2<T>& end, T r) noexcept
{
    T one_minus_r = Numbers<T>::one() - r;
    return Vec2<T>(start[0] * one_minus_r + end[0] * r,
                   start[1] * one_minus_r + end[1] * r);
}

} // namespace pls

#if defined(__clang__)
#    pragma clang diagnostic pop
#endif
#if defined(__GNUC__)
#    pragma GCC diagnostic pop
#endif
