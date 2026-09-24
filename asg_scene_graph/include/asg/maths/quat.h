#pragma once

// ---------------------------------------------------------------------------
// Quat<T> 四元数，参考 VulkanSceneGraph 的 vsg::t_quat 迁移（原版 MIT
// License）。用于表示三维旋转（x/y/z/w，w 为实部），支持轴角构造、向量间
// 旋转构造、共轭、求逆、归一化、球面线性插值 slerp（mix）、向量旋转等。
//
// 命名说明：模板类命名为 Quat（PascalCase，遵循 asg 规范）；具体别名保持
// 小写（quat/dquat/ldquat），沿用图形 API/GLSL 通用惯例，与 vsg 生态一致。
//
// 依赖：asg/maths/vec3.h（Vec3<T>/dvec3，用于旋转轴与向量运算）。
// 原版 include mat4.h 属冗余（本文件未使用任何矩阵符号），已改为最小依赖
// vec3.h。不依赖任何图形 API。
// ---------------------------------------------------------------------------

// 匿名 union/struct 组合在 GCC/Clang 下会产生警告，仅对本文档屏蔽。
#if defined(__GNUC__)
#    pragma GCC diagnostic push
#    pragma GCC diagnostic ignored "-Wpedantic"
#endif
#if defined(__clang__)
#    pragma clang diagnostic push
#    pragma clang diagnostic ignored "-Wgnu-anonymous-struct"
#    pragma clang diagnostic ignored "-Wnested-anon-types"
#endif

#include <asg/maths/vec3.h>

namespace asg
{

// 四元数模板（x/y/z 为虚部，w 为实部）。
template<typename T>
struct Quat
{
    using value_type = T;

    union
    {
        value_type value[4]; // 连续 4 分量（x/y/z/w）
        struct
        {
            value_type x, y, z, w; // 分量视角（w 为实部）
        };
    };

    // 默认构造：单位四元数（恒等旋转）。
    constexpr Quat() noexcept :
        value{Numbers<value_type>::zero(), Numbers<value_type>::zero(), Numbers<value_type>::zero(),
              Numbers<value_type>::one()} {}

    // 拷贝构造。
    constexpr Quat(const Quat& v) noexcept :
        value{v.x, v.y, v.z, v.w} {}

    // 由四个分量构造。
    constexpr Quat(value_type in_x, value_type in_y, value_type in_z, value_type in_w) noexcept :
        value{in_x, in_y, in_z, in_w} {}

    // 由绕轴旋转角构造（axis 需非零，否则回退为单位四元数）。
    constexpr Quat(value_type angle_radians, const Vec3<value_type>& axis) noexcept { set(angle_radians, axis); }

    // 由两个方向向量构造（表示从 from 旋转到 to 的四元数）。
    constexpr Quat(const Vec3<value_type>& from, const Vec3<value_type>& to) noexcept { set(from, to); }

    // 由不同类型四元数显式转换构造。
    template<typename R>
    constexpr explicit Quat(const Quat<R>& v) noexcept :
        value{static_cast<T>(v.x), static_cast<T>(v.y), static_cast<T>(v.z), static_cast<T>(v.w)} {}

    // 拷贝赋值。
    constexpr Quat& operator=(const Quat&) = default;

    // 分量数量（编译期常量）。
    constexpr static std::size_t size() noexcept { return 4; }

    // 下标访问。
    value_type& operator[](std::size_t i) noexcept { return value[i]; }
    value_type operator[](std::size_t i) const noexcept { return value[i]; }

    // 由不同类型四元数赋值。
    template<typename R>
    Quat& operator=(const Quat<R>& rhs) noexcept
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

    // 由绕轴旋转角设置（axis 需非零，否则回退为单位四元数）。
    void set(value_type angle_radians, const Vec3<value_type>& axis) noexcept
    {
        value_type len = length(axis);
        if (len < Numbers<value_type>::epsilon())
        {
            // 轴近乎零向量，重置为恒等旋转。
            *this = {};
            return;
        }

        value_type inversenorm = Numbers<value_type>::one() / len;
        value_type coshalfangle = std::cos(Numbers<value_type>::half() * angle_radians);
        value_type sinhalfangle = std::sin(Numbers<value_type>::half() * angle_radians);

        x = axis.x * sinhalfangle * inversenorm;
        y = axis.y * sinhalfangle * inversenorm;
        z = axis.z * sinhalfangle * inversenorm;
        w = coshalfangle;
    }

    // 由两个方向向量设置（表示从 from 旋转到 to）。当两向量近似平行/反平行时，
    // 用 from 的正交向量代替叉积结果，避免叉积退化导致的数值不稳定。
    void set(const Vec3<value_type>& from, const Vec3<value_type>& to) noexcept
    {
        value_type dot_pd = asg::dot(from, to);
        value_type div = std::sqrt(length2(from) * length2(to));
        dvec3 axis;
        if (div - std::abs(dot_pd) < Numbers<value_type>::epsilon())
        {
            axis = orthogonal(from);
        }
        else
        {
            axis = cross(from, to);
        }

        value_type len = length(axis);

        double angle_radians = std::acos(dot_pd / div);

        value_type inversenorm = Numbers<value_type>::one() / len;
        value_type coshalfangle = std::cos(Numbers<value_type>::half() * angle_radians);
        value_type sinhalfangle = std::sin(Numbers<value_type>::half() * angle_radians);

        x = axis.x * sinhalfangle * inversenorm;
        y = axis.y * sinhalfangle * inversenorm;
        z = axis.z * sinhalfangle * inversenorm;
        w = coshalfangle;
    }

    // 显式 bool 转换：任一分量非零即为真。
    explicit operator bool() const noexcept
    {
        return value[0] != Numbers<value_type>::zero() || value[1] != Numbers<value_type>::zero() ||
               value[2] != Numbers<value_type>::zero() || value[3] != Numbers<value_type>::zero();
    }
};

// 常用具体类型别名（float/double/long double）。
using quat = Quat<float>;
using dquat = Quat<double>;
using ldquat = Quat<long double>;

// 逐分量相等比较。
template<typename T>
[[nodiscard]] constexpr bool operator==(const Quat<T>& lhs, const Quat<T>& rhs) noexcept
{
    return lhs[0] == rhs[0] && lhs[1] == rhs[1] && lhs[2] == rhs[2] && lhs[3] == rhs[3];
}

// 逐分量不等比较。
template<typename T>
[[nodiscard]] constexpr bool operator!=(const Quat<T>& lhs, const Quat<T>& rhs) noexcept
{
    return lhs[0] != rhs[0] || lhs[1] != rhs[1] || lhs[2] != rhs[2] || lhs[3] != rhs[3];
}

// 字典序小于，用于容器排序。
template<typename T>
[[nodiscard]] constexpr bool operator<(const Quat<T>& lhs, const Quat<T>& rhs) noexcept
{
    if (lhs[0] < rhs[0]) return true;
    if (lhs[0] > rhs[0]) return false;
    if (lhs[1] < rhs[1]) return true;
    if (lhs[1] > rhs[1]) return false;
    if (lhs[2] < rhs[2]) return true;
    if (lhs[2] > rhs[2]) return false;
    return lhs[3] < rhs[3];
}

// 四元数逐分量相减。
template<typename T>
[[nodiscard]] constexpr Quat<T> operator-(const Quat<T>& lhs, const Quat<T>& rhs) noexcept
{
    return Quat<T>(lhs[0] - rhs[0], lhs[1] - rhs[1], lhs[2] - rhs[2], lhs[3] - rhs[3]);
}

// 共轭四元数（虚部取负，实部不变）。
template<typename T>
[[nodiscard]] constexpr Quat<T> conjugate(const Quat<T>& v) noexcept
{
    return Quat<T>(-v[0], -v[1], -v[2], v[3]);
}

// 一元取负：四元数的共轭（对单位四元数等价于逆旋转）。
template<typename T>
[[nodiscard]] constexpr Quat<T> operator-(const Quat<T>& v) noexcept
{
    return conjugate(v);
}

// 四元数逐分量相加。
template<typename T>
[[nodiscard]] constexpr Quat<T> operator+(const Quat<T>& lhs, const Quat<T>& rhs) noexcept
{
    return Quat<T>(lhs[0] + rhs[0], lhs[1] + rhs[1], lhs[2] + rhs[2], lhs[3] + rhs[3]);
}

// 四元数乘四元数（旋转复合，满足 (lhs*rhs) 先应用 rhs 再应用 lhs）。
template<typename T>
[[nodiscard]] constexpr Quat<T> operator*(const Quat<T>& lhs, const Quat<T>& rhs) noexcept
{
    Quat<T> q(rhs[3] * lhs[0] + rhs[0] * lhs[3] + rhs[1] * lhs[2] - rhs[2] * lhs[1],
              rhs[3] * lhs[1] - rhs[0] * lhs[2] + rhs[1] * lhs[3] + rhs[2] * lhs[0],
              rhs[3] * lhs[2] + rhs[0] * lhs[1] - rhs[1] * lhs[0] + rhs[2] * lhs[3],
              rhs[3] * lhs[3] - rhs[0] * lhs[0] - rhs[1] * lhs[1] - rhs[2] * lhs[2]);
    return q;
}

// 用四元数旋转向量（nVidia SDK 优化实现）。
template<typename T>
[[nodiscard]] constexpr Vec3<T> operator*(const Quat<T>& q, const Vec3<T>& v) noexcept
{
    Vec3<T> uv, uuv;
    Vec3<T> qvec(q[0], q[1], q[2]);
    uv = cross(qvec, v);
    uuv = cross(qvec, uv);
    uv *= (Numbers<T>::two() * q[3]);
    uuv *= Numbers<T>::two();
    return v + uv + uuv;
}

// 四元数乘标量。
template<typename T>
[[nodiscard]] constexpr Quat<T> operator*(const Quat<T>& lhs, T rhs) noexcept
{
    return Quat<T>(lhs[0] * rhs, lhs[1] * rhs, lhs[2] * rhs, lhs[3] * rhs);
}

// 四元数除标量。
template<typename T>
[[nodiscard]] constexpr Quat<T> operator/(const Quat<T>& lhs, T rhs) noexcept
{
    T inv = Numbers<T>::one() / rhs;
    return Quat<T>(lhs[0] * inv, lhs[1] * inv, lhs[2] * inv, lhs[3] * inv);
}

// 四元数长度（范数）。
template<typename T>
[[nodiscard]] constexpr T length(const Quat<T>& v) noexcept
{
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + v[3] * v[3]);
}

// 四元数归一化（单位四元数）。
template<typename T>
[[nodiscard]] constexpr Quat<T> normalize(const Quat<T>& v) noexcept
{
    T inverse_len = Numbers<T>::one() / length(v);
    return Quat<T>(v[0] * inverse_len, v[1] * inverse_len, v[2] * inverse_len, v[3] * inverse_len);
}

// 四元数点积。
template<typename T>
[[nodiscard]] constexpr T dot(const Quat<T>& lhs, const Quat<T>& rhs) noexcept
{
    return lhs[0] * rhs[0] + lhs[1] * rhs[1] + lhs[2] * rhs[2] + lhs[3] * rhs[3];
}

// 四元数求逆（共轭后按长度平方缩放）。
template<typename T>
[[nodiscard]] constexpr Quat<T> inverse(const Quat<T>& v) noexcept
{
    Quat<T> c = conjugate(v);
    T inverse_len = Numbers<T>::one() / length(v);
    return Quat<T>(c[0] * inverse_len, c[1] * inverse_len, c[2] * inverse_len, c[3] * inverse_len);
}

// 四元数球面线性插值（slerp）。为避免绕远路，若两四元数点积为负则翻转其一；
// 夹角很小时退化为线性插值（nlerp）。
template<typename T>
[[nodiscard]] constexpr Quat<T> mix(const Quat<T>& from, Quat<T> to, T r) noexcept
{
    T cosomega = dot(from, to);
    if (cosomega < Numbers<T>::zero())
    {
        cosomega = -cosomega;
        to.x = -to.x;
        to.y = -to.y;
        to.z = -to.z;
        to.w = -to.w;
    }

    if ((Numbers<T>::one() - cosomega) > Numbers<T>::epsilon())
    {
        T omega = std::acos(cosomega);
        T sinomega = std::sin(omega);
        T scale_from = std::sin((Numbers<T>::one() - r) * omega) / sinomega;
        T scale_to = std::sin(r * omega) / sinomega;
        return (from * scale_from) + (to * scale_to);
    }
    else
    {
        // 两个四元数几乎重合，直接线性插值。
        return (from * (Numbers<T>::one() - r)) + (to * r);
    }
}

} // namespace asg

#if defined(__clang__)
#    pragma clang diagnostic pop
#endif
#if defined(__GNUC__)
#    pragma GCC diagnostic pop
#endif
