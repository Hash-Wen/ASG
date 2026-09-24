#pragma once

// ---------------------------------------------------------------------------
// Vec3<T> 三维向量，参考 VulkanSceneGraph 的 vsg::t_vec3 迁移（原版 MIT
// License）。提供标量/向量算术、比较、长度、归一化、点积、叉积、线性插值、
// 正交向量等常用运算，具体类型别名（vec3/dvec3/ivec3 等）覆盖浮点与整型。
//
// 命名说明：模板类命名为 Vec3（PascalCase，遵循 asg 规范）；具体别名保持
// 小写（vec3/dvec3/ivec3 等），沿用图形 API/GLSL 通用惯例，与 vsg 生态一致。
//
// 依赖：asg/maths/vec2.h（Vec2<T>，用于由二维向量 + z 分量构造）。不依赖
// 任何图形 API。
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

#include <asg/maths/vec2.h>

namespace asg
{

// 三维向量模板，存储 3 个 value_type 分量，内存连续（可直接 data()）。
template<typename T>
struct Vec3
{
    using value_type = T;

    union
    {
        value_type value[3]; // 连续分量数组
        struct
        {
            value_type x, y, z; // 空间坐标语义
        };
        struct
        {
            value_type r, g, b; // 颜色语义
        };
        struct
        {
            value_type s, t, p; // 纹理坐标语义
        };
    };

    // 默认构造：分量零初始化。
    constexpr Vec3() noexcept :
        value{} {}

    // 拷贝构造。
    constexpr Vec3(const Vec3& v) noexcept :
        value{v.x, v.y, v.z} {}

    // 拷贝赋值。
    constexpr Vec3& operator=(const Vec3&) = default;

    // 由三个分量构造。
    constexpr Vec3(value_type in_x, value_type in_y, value_type in_z) noexcept :
        value{in_x, in_y, in_z} {}

    // 由二维向量 + z 分量构造（分量类型可不同）。
    template<typename R>
    constexpr Vec3(const Vec2<R>& v, value_type in_z) noexcept :
        value{static_cast<value_type>(v.x), static_cast<value_type>(v.y), in_z} {}

    // 由不同类型三维向量显式转换构造。
    template<typename R>
    constexpr explicit Vec3(const Vec3<R>& v) noexcept :
        value{static_cast<value_type>(v.x), static_cast<value_type>(v.y), static_cast<value_type>(v.z)} {}

    // 分量数量（编译期常量）。
    constexpr static std::size_t size() noexcept { return 3; }

    // 下标访问（无边界检查，与 vsg 一致）。
    value_type& operator[](std::size_t i) noexcept { return value[i]; }
    value_type operator[](std::size_t i) const noexcept { return value[i]; }

    // 由不同类型向量赋值。
    template<typename R>
    Vec3& operator=(const Vec3<R>& rhs) noexcept
    {
        value[0] = static_cast<value_type>(rhs[0]);
        value[1] = static_cast<value_type>(rhs[1]);
        value[2] = static_cast<value_type>(rhs[2]);
        return *this;
    }

    // 底层连续内存指针。
    value_type* data() noexcept { return value; }
    const value_type* data() const noexcept { return value; }

    // 一次性设置三个分量。
    void set(value_type in_x, value_type in_y, value_type in_z) noexcept
    {
        x = in_x;
        y = in_y;
        z = in_z;
    }

    // 逐分量加。
    Vec3& operator+=(const Vec3& rhs) noexcept
    {
        value[0] += rhs.value[0];
        value[1] += rhs.value[1];
        value[2] += rhs.value[2];
        return *this;
    }

    // 逐分量减。
    Vec3& operator-=(const Vec3& rhs) noexcept
    {
        value[0] -= rhs.value[0];
        value[1] -= rhs.value[1];
        value[2] -= rhs.value[2];
        return *this;
    }

    // 标量乘（缩放）。
    Vec3& operator*=(value_type rhs) noexcept
    {
        value[0] *= rhs;
        value[1] *= rhs;
        value[2] *= rhs;
        return *this;
    }

    // 向量乘标量（右）。
    friend constexpr Vec3 operator*(const Vec3& lhs, value_type rhs) noexcept
    {
        return Vec3(lhs[0] * rhs, lhs[1] * rhs, lhs[2] * rhs);
    }

    // 标量乘向量（左）。
    friend constexpr Vec3 operator*(value_type lhs, const Vec3& rhs) noexcept
    {
        return Vec3(lhs * rhs[0], lhs * rhs[1], lhs * rhs[2]);
    }

    // 逐分量乘。
    Vec3& operator*=(const Vec3& rhs) noexcept
    {
        value[0] *= rhs.value[0];
        value[1] *= rhs.value[1];
        value[2] *= rhs.value[2];
        return *this;
    }

    // 标量除。浮点用倒数相乘（更快），整型直接除。
    Vec3& operator/=(value_type rhs) noexcept
    {
        if constexpr (std::is_floating_point_v<value_type>)
        {
            value_type inv = Numbers<value_type>::one() / rhs;
            value[0] *= inv;
            value[1] *= inv;
            value[2] *= inv;
        }
        else
        {
            value[0] /= rhs;
            value[1] /= rhs;
            value[2] /= rhs;
        }
        return *this;
    }

    // 显式 bool 转换：任一分量非零即为真。
    explicit operator bool() const noexcept
    {
        return value[0] != Numbers<value_type>::zero() || value[1] != Numbers<value_type>::zero() ||
               value[2] != Numbers<value_type>::zero();
    }
};

// 常用具体类型别名（float/double/long double 及整型）。
using vec3 = Vec3<float>;
using dvec3 = Vec3<double>;
using ldvec3 = Vec3<long double>;
using bvec3 = Vec3<int8_t>;
using svec3 = Vec3<int16_t>;
using ivec3 = Vec3<int32_t>;
using ubvec3 = Vec3<uint8_t>;
using usvec3 = Vec3<uint16_t>;
using uivec3 = Vec3<uint32_t>;

// 逐分量相等比较。
template<typename T>
[[nodiscard]] constexpr bool operator==(const Vec3<T>& lhs, const Vec3<T>& rhs) noexcept
{
    return lhs[0] == rhs[0] && lhs[1] == rhs[1] && lhs[2] == rhs[2];
}

// 逐分量不等比较。
template<typename T>
[[nodiscard]] constexpr bool operator!=(const Vec3<T>& lhs, const Vec3<T>& rhs) noexcept
{
    return lhs[0] != rhs[0] || lhs[1] != rhs[1] || lhs[2] != rhs[2];
}

// 字典序小于（依次比 x/y/z），用于容器排序。
template<typename T>
[[nodiscard]] constexpr bool operator<(const Vec3<T>& lhs, const Vec3<T>& rhs) noexcept
{
    if (lhs[0] < rhs[0]) return true;
    if (lhs[0] > rhs[0]) return false;
    if (lhs[1] < rhs[1]) return true;
    if (lhs[1] > rhs[1]) return false;
    return lhs[2] < rhs[2];
}

// 向量减。
template<typename T>
[[nodiscard]] constexpr Vec3<T> operator-(const Vec3<T>& lhs, const Vec3<T>& rhs) noexcept
{
    return Vec3<T>(lhs[0] - rhs[0], lhs[1] - rhs[1], lhs[2] - rhs[2]);
}

// 一元取负。
template<typename T>
[[nodiscard]] constexpr Vec3<T> operator-(const Vec3<T>& v) noexcept
{
    return Vec3<T>(-v[0], -v[1], -v[2]);
}

// 向量加。
template<typename T>
[[nodiscard]] constexpr Vec3<T> operator+(const Vec3<T>& lhs, const Vec3<T>& rhs) noexcept
{
    return Vec3<T>(lhs[0] + rhs[0], lhs[1] + rhs[1], lhs[2] + rhs[2]);
}

// 向量逐分量乘。
template<typename T>
[[nodiscard]] constexpr Vec3<T> operator*(const Vec3<T>& lhs, const Vec3<T>& rhs) noexcept
{
    return Vec3<T>(lhs[0] * rhs[0], lhs[1] * rhs[1], lhs[2] * rhs[2]);
}

// 向量除标量。浮点用倒数相乘（更快），整型直接除。
template<typename T>
[[nodiscard]] constexpr Vec3<T> operator/(const Vec3<T>& lhs, T rhs) noexcept
{
    if constexpr (std::is_floating_point_v<T>)
    {
        T inv = Numbers<T>::one() / rhs;
        return Vec3<T>(lhs[0] * inv, lhs[1] * inv, lhs[2] * inv);
    }
    else
    {
        return Vec3<T>(lhs[0] / rhs, lhs[1] / rhs, lhs[2] / rhs);
    }
}

// 向量长度（欧氏范数）。
template<typename T>
[[nodiscard]] constexpr T length(const Vec3<T>& v) noexcept
{
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

// 向量长度平方（免开方）。
template<typename T>
[[nodiscard]] constexpr T length2(const Vec3<T>& v) noexcept
{
    return v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
}

// 归一化（单位向量）。
template<typename T>
[[nodiscard]] constexpr Vec3<T> normalize(const Vec3<T>& v) noexcept
{
    return v / length(v);
}

// 点积。
template<typename T>
[[nodiscard]] constexpr T dot(const Vec3<T>& lhs, const Vec3<T>& rhs) noexcept
{
    return lhs[0] * rhs[0] + lhs[1] * rhs[1] + lhs[2] * rhs[2];
}

// 三维叉积（右手坐标系）。
template<typename T>
[[nodiscard]] constexpr Vec3<T> cross(const Vec3<T>& lhs, const Vec3<T>& rhs) noexcept
{
    return Vec3<T>(lhs[1] * rhs[2] - rhs[1] * lhs[2],
                   lhs[2] * rhs[0] - rhs[2] * lhs[0],
                   lhs[0] * rhs[1] - rhs[0] * lhs[1]);
}

// 线性插值：start + (end - start) * r。
template<typename T>
[[nodiscard]] constexpr Vec3<T> mix(const Vec3<T>& start, const Vec3<T>& end, T r) noexcept
{
    T one_minus_r = Numbers<T>::one() - r;
    return Vec3<T>(start[0] * one_minus_r + end[0] * r,
                   start[1] * one_minus_r + end[1] * r,
                   start[2] * one_minus_r + end[2] * r);
}

// 返回与输入向量正交的向量：选取绝对值最小的轴分量做叉积，以获得数值上最稳定
// 的正交结果（避免与近似平行的轴叉积导致精度损失）。
template<typename T>
[[nodiscard]] constexpr Vec3<T> orthogonal(const Vec3<T>& v) noexcept
{
    auto abs_x = std::fabs(v.x);
    auto abs_y = std::fabs(v.y);
    auto abs_z = std::fabs(v.z);
    if (abs_x < abs_y)
    {
        if (abs_x < abs_z) return Vec3<T>(Numbers<T>::zero(), v.z, -v.y); // x 分量最短，用 x 轴叉积
    }
    else if (abs_y < abs_z)
    {
        return Vec3<T>(-v.z, Numbers<T>::zero(), v.x); // y 分量最短，用 y 轴叉积
    }
    return Vec3<T>(v.y, -v.x, Numbers<T>::zero()); // z 分量最短，用 z 轴叉积
}

} // namespace asg

#if defined(__clang__)
#    pragma clang diagnostic pop
#endif
#if defined(__GNUC__)
#    pragma GCC diagnostic pop
#endif
