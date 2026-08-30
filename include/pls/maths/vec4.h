#pragma once

// ---------------------------------------------------------------------------
// Vec4<T> 四维向量，参考 VulkanSceneGraph 的 vsg::t_vec4 迁移（原版 MIT
// License）。提供标量/向量算术、比较、长度、归一化、线性插值等常用运算，具体
// 类型别名（vec4/dvec4/ivec4 等）覆盖浮点与整型。
//
// 命名说明：模板类命名为 Vec4（PascalCase，遵循 PLS 规范）；具体别名保持小写
// （vec4/dvec4/ivec4 等），沿用图形 API/GLSL 通用惯例，与 vsg 生态一致。
//
// 依赖：pls/maths/vec3.h（Vec3<T>，用于 xyz/rgb 子向量成员及 Vec3+w 构造）。
// 不依赖任何图形 API。原版依赖 vsg/vk/vulkan.h 的 VkClearColorValue 转换已
// 删除（Vulkan 胶水逻辑，将来由 render 层按 Diligent 类型自行处理）。
// ---------------------------------------------------------------------------

#if defined(__GNUC__)
#    pragma GCC diagnostic push
#    pragma GCC diagnostic ignored "-Wpedantic"
#endif
#if defined(__clang__)
#    pragma clang diagnostic push
#    pragma clang diagnostic ignored "-Wgnu-anonymous-struct"
#    pragma clang diagnostic ignored "-Wnested-anon-types"
#endif

#include <pls/maths/vec3.h>

namespace pls
{

// 四维向量模板，存储 4 个 value_type 分量，内存连续（可直接 data()）。
template<typename T>
struct Vec4
{
    using value_type = T;

    union
    {
        value_type value[4]; // 连续分量数组
        struct
        {
            value_type x, y, z, w; // 齐次坐标语义
        };
        struct
        {
            value_type r, g, b, a; // 颜色语义（含 alpha）
        };
        struct
        {
            value_type s, t, p, q; // 纹理坐标语义
        };
        Vec3<T> xyz; // 前三个分量组成的子向量
        Vec3<T> rgb; // 前三个分量组成的颜色子向量
    };

    // 默认构造：分量零初始化。
    constexpr Vec4() noexcept :
        value{} {}

    // 拷贝构造。
    constexpr Vec4(const Vec4& v) noexcept :
        value{v.x, v.y, v.z, v.w} {}

    // 拷贝赋值。
    constexpr Vec4& operator=(const Vec4&) = default;

    // 由四个分量构造。
    constexpr Vec4(value_type in_x, value_type in_y, value_type in_z, value_type in_w) noexcept :
        value{in_x, in_y, in_z, in_w} {}

    // 由不同类型四维向量显式转换构造。
    template<typename R>
    constexpr explicit Vec4(const Vec4<R>& v) noexcept :
        value{static_cast<value_type>(v.x), static_cast<value_type>(v.y), static_cast<value_type>(v.z),
              static_cast<value_type>(v.w)} {}

    // 由二维向量 + z + w 构造（分量类型可不同）。
    template<typename R>
    constexpr Vec4(const Vec2<R>& v, value_type in_z, value_type in_w) noexcept :
        value{static_cast<value_type>(v.x), static_cast<value_type>(v.y), in_z, in_w} {}

    // 由三维向量 + w 构造（分量类型可不同）。
    template<typename R>
    constexpr Vec4(const Vec3<R>& v, value_type in_w) noexcept :
        value{static_cast<value_type>(v.x), static_cast<value_type>(v.y), static_cast<value_type>(v.z), in_w} {}

    // 分量数量（编译期常量）。
    constexpr static std::size_t size() noexcept { return 4; }

    // 下标访问（无边界检查，与 vsg 一致）。
    value_type& operator[](std::size_t i) noexcept { return value[i]; }
    value_type operator[](std::size_t i) const noexcept { return value[i]; }

    // 由不同类型向量赋值。
    template<typename R>
    Vec4& operator=(const Vec4<R>& rhs) noexcept
    {
        value[0] = static_cast<value_type>(rhs[0]);
        value[1] = static_cast<value_type>(rhs[1]);
        value[2] = static_cast<value_type>(rhs[2]);
        value[3] = static_cast<value_type>(rhs[3]);
        return *this;
    }

    // 底层连续内存指针。
    value_type* data() noexcept { return value; }
    const value_type* data() const noexcept { return value; }

    // 一次性设置四个分量。
    void set(value_type in_x, value_type in_y, value_type in_z, value_type in_w) noexcept
    {
        x = in_x;
        y = in_y;
        z = in_z;
        w = in_w;
    }

    // 逐分量加。
    Vec4& operator+=(const Vec4& rhs) noexcept
    {
        value[0] += rhs.value[0];
        value[1] += rhs.value[1];
        value[2] += rhs.value[2];
        value[3] += rhs.value[3];
        return *this;
    }

    // 逐分量减。
    Vec4& operator-=(const Vec4& rhs) noexcept
    {
        value[0] -= rhs.value[0];
        value[1] -= rhs.value[1];
        value[2] -= rhs.value[2];
        value[3] -= rhs.value[3];
        return *this;
    }

    // 标量乘（缩放）。
    Vec4& operator*=(value_type rhs) noexcept
    {
        value[0] *= rhs;
        value[1] *= rhs;
        value[2] *= rhs;
        value[3] *= rhs;
        return *this;
    }

    // 逐分量乘。
    Vec4& operator*=(const Vec4& rhs) noexcept
    {
        value[0] *= rhs.value[0];
        value[1] *= rhs.value[1];
        value[2] *= rhs.value[2];
        value[3] *= rhs.value[3];
        return *this;
    }

    // 向量乘标量（右）。
    friend constexpr Vec4 operator*(const Vec4& lhs, value_type rhs) noexcept
    {
        return Vec4(lhs[0] * rhs, lhs[1] * rhs, lhs[2] * rhs, lhs[3] * rhs);
    }

    // 标量乘向量（左）。
    friend constexpr Vec4 operator*(value_type lhs, const Vec4& rhs) noexcept
    {
        return Vec4(lhs * rhs[0], lhs * rhs[1], lhs * rhs[2], lhs * rhs[3]);
    }

    // 标量除。浮点用倒数相乘（更快），整型直接除。
    Vec4& operator/=(value_type rhs) noexcept
    {
        if constexpr (std::is_floating_point_v<value_type>)
        {
            value_type inv = Numbers<value_type>::one() / rhs;
            value[0] *= inv;
            value[1] *= inv;
            value[2] *= inv;
            value[3] *= inv;
        }
        else
        {
            value[0] /= rhs;
            value[1] /= rhs;
            value[2] /= rhs;
            value[3] /= rhs;
        }
        return *this;
    }

    // 显式 bool 转换：任一分量非零即为真。
    explicit operator bool() const noexcept
    {
        return value[0] != Numbers<value_type>::zero() || value[1] != Numbers<value_type>::zero() ||
               value[2] != Numbers<value_type>::zero() || value[3] != Numbers<value_type>::zero();
    }
};

// 常用具体类型别名（float/double/long double 及整型）。
using vec4 = Vec4<float>;
using dvec4 = Vec4<double>;
using ldvec4 = Vec4<long double>;
using bvec4 = Vec4<int8_t>;
using svec4 = Vec4<int16_t>;
using ivec4 = Vec4<int32_t>;
using ubvec4 = Vec4<uint8_t>;
using usvec4 = Vec4<uint16_t>;
using uivec4 = Vec4<uint32_t>;

// 逐分量相等比较。
template<typename T>
[[nodiscard]] constexpr bool operator==(const Vec4<T>& lhs, const Vec4<T>& rhs) noexcept
{
    return lhs[0] == rhs[0] && lhs[1] == rhs[1] && lhs[2] == rhs[2] && lhs[3] == rhs[3];
}

// 逐分量不等比较。
template<typename T>
[[nodiscard]] constexpr bool operator!=(const Vec4<T>& lhs, const Vec4<T>& rhs) noexcept
{
    return lhs[0] != rhs[0] || lhs[1] != rhs[1] || lhs[2] != rhs[2] || lhs[3] != rhs[3];
}

// 字典序小于（依次比 x/y/z/w），用于容器排序。
template<typename T>
[[nodiscard]] constexpr bool operator<(const Vec4<T>& lhs, const Vec4<T>& rhs) noexcept
{
    if (lhs[0] < rhs[0]) return true;
    if (lhs[0] > rhs[0]) return false;
    if (lhs[1] < rhs[1]) return true;
    if (lhs[1] > rhs[1]) return false;
    if (lhs[2] < rhs[2]) return true;
    if (lhs[2] > rhs[2]) return false;
    return lhs[3] < rhs[3];
}

// 向量减。
template<typename T>
[[nodiscard]] constexpr Vec4<T> operator-(const Vec4<T>& lhs, const Vec4<T>& rhs) noexcept
{
    return Vec4<T>(lhs[0] - rhs[0], lhs[1] - rhs[1], lhs[2] - rhs[2], lhs[3] - rhs[3]);
}

// 一元取负。
template<typename T>
[[nodiscard]] constexpr Vec4<T> operator-(const Vec4<T>& v) noexcept
{
    return Vec4<T>(-v[0], -v[1], -v[2], -v[3]);
}

// 向量加。
template<typename T>
[[nodiscard]] constexpr Vec4<T> operator+(const Vec4<T>& lhs, const Vec4<T>& rhs) noexcept
{
    return Vec4<T>(lhs[0] + rhs[0], lhs[1] + rhs[1], lhs[2] + rhs[2], lhs[3] + rhs[3]);
}

// 向量逐分量乘。
template<typename T>
[[nodiscard]] constexpr Vec4<T> operator*(const Vec4<T>& lhs, const Vec4<T>& rhs) noexcept
{
    return Vec4<T>(lhs[0] * rhs[0], lhs[1] * rhs[1], lhs[2] * rhs[2], lhs[3] * rhs[3]);
}

// 向量除标量。浮点用倒数相乘（更快），整型直接除。
template<typename T>
[[nodiscard]] constexpr Vec4<T> operator/(const Vec4<T>& lhs, T rhs) noexcept
{
    if constexpr (std::is_floating_point_v<T>)
    {
        T inv = Numbers<T>::one() / rhs;
        return Vec4<T>(lhs[0] * inv, lhs[1] * inv, lhs[2] * inv, lhs[3] * inv);
    }
    else
    {
        return Vec4<T>(lhs[0] / rhs, lhs[1] / rhs, lhs[2] / rhs, lhs[3] / rhs);
    }
}

// 向量长度（欧氏范数）。
template<typename T>
[[nodiscard]] constexpr T length(const Vec4<T>& v) noexcept
{
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + v[3] * v[3]);
}

// 向量长度平方（免开方）。
template<typename T>
[[nodiscard]] constexpr T length2(const Vec4<T>& v) noexcept
{
    return v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + v[3] * v[3];
}

// 归一化（单位向量）。
template<typename T>
[[nodiscard]] constexpr Vec4<T> normalize(const Vec4<T>& v) noexcept
{
    return v / length(v);
}

// 线性插值：start + (end - start) * r。
template<typename T>
[[nodiscard]] constexpr Vec4<T> mix(const Vec4<T>& start, const Vec4<T>& end, T r) noexcept
{
    T one_minus_r = Numbers<T>::one() - r;
    return Vec4<T>(start[0] * one_minus_r + end[0] * r,
                   start[1] * one_minus_r + end[1] * r,
                   start[2] * one_minus_r + end[2] * r,
                   start[3] * one_minus_r + end[3] * r);
}

} // namespace pls

#if defined(__clang__)
#    pragma clang diagnostic pop
#endif
#if defined(__GNUC__)
#    pragma GCC diagnostic pop
#endif
