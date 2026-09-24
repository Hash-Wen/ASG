#pragma once

// ---------------------------------------------------------------------------
// Plane<T> 平面，参考 VulkanSceneGraph 的 vsg::t_plane 迁移（原版 MIT
// License）。采用 Hessian 法式（Hessian Normal Form）：n·x = -p，n 为单位
// 法向量、p 为有向偏移。另提供点到平面距离 distance、包围球/点与凸多面体
// （平面列表）的相交/包含测试 intersect/inside。
//
// 命名说明：模板类命名为 Plane（PascalCase）；别名保持小写（plane/dplane/
// ldplane）。依赖 asg/maths/sphere.h（Sphere<T>）。不依赖任何图形 API。
//
// 注：原版存在 template<typename R> explicit t_plane(const t_vec4<T>&) 重载，
// 其模板参数 R 未使用且与非模板版本签名相同（原版笔误），此处删除；功能由
// 非模板 explicit Plane(const Vec4<T>&) 完整覆盖。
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

#include <asg/maths/sphere.h>

namespace asg
{

// 平面模板（Hessian 法式）。
template<typename T>
struct Plane
{
    using value_type = T;
    using vec_type = Vec4<T>;
    using normal_type = Vec3<T>;

    union
    {
        value_type value[4]; // 连续 4 分量（nx/ny/nz/p）
        vec_type vec;        // 以 Vec4 视角访问
        struct
        {
            normal_type n; // 法向量
            value_type p;  // 有向偏移（满足 n·x = -p）
        };
    };

    // 默认构造：零平面。
    constexpr Plane() noexcept :
        value{Numbers<value_type>::zero(), Numbers<value_type>::zero(), Numbers<value_type>::zero(),
              Numbers<value_type>::zero()} {}

    // 拷贝构造。
    constexpr Plane(const Plane& pl) noexcept :
        value{pl[0], pl[1], pl[2], pl[3]} {}

    // 拷贝赋值。
    constexpr Plane& operator=(const Plane&) = default;

    // 由 Vec4 显式构造（分量直接对应 nx/ny/nz/p）。
    constexpr explicit Plane(const Vec4<T>& v) noexcept :
        value{v[0], v[1], v[2], v[3]} {}

    // 由四个分量构造。
    constexpr Plane(value_type nx, value_type ny, value_type nz, value_type in_p) noexcept :
        value{nx, ny, nz, in_p} {}

    // 由法向量 + 偏移构造。
    constexpr Plane(const normal_type& normal, value_type in_p) noexcept :
        value{normal.x, normal.y, normal.z, in_p} {}

    // 由平面上一点 + 法向量构造（偏移 p = -dot(position, normal)）。
    constexpr Plane(const normal_type& position, const normal_type& normal) noexcept :
        value{normal.x, normal.y, normal.z, -dot(position, normal)} {}

    // 由不同类型平面显式转换构造。
    template<typename R>
    constexpr explicit Plane(const Plane<R>& v) noexcept :
        value{v[0], v[1], v[2], v[3]} {}

    // 分量数量（编译期常量）。
    constexpr static std::size_t size() noexcept { return 4; }

    // 下标访问。
    value_type& operator[](std::size_t i) noexcept { return value[i]; }
    value_type operator[](std::size_t i) const noexcept { return value[i]; }

    // 由不同类型平面赋值。
    template<typename R>
    Plane& operator=(const Plane<R>& rhs) noexcept
    {
        value[0] = static_cast<value_type>(rhs[0]);
        value[1] = static_cast<value_type>(rhs[1]);
        value[2] = static_cast<value_type>(rhs[2]);
        value[3] = static_cast<value_type>(rhs[3]);
        return *this;
    }

    // 一次性设置四个分量。
    void set(value_type in_x, value_type in_y, value_type in_z, value_type in_p) noexcept
    {
        value[0] = in_x;
        value[1] = in_y;
        value[2] = in_z;
        value[3] = in_p;
    }

    // 有效性判断：法向量任一分量非零即为有效平面。
    bool valid() const noexcept
    {
        return n.x != Numbers<value_type>::zero() || n.y != Numbers<value_type>::zero() ||
               n.z != Numbers<value_type>::zero();
    }

    // 显式 bool 转换：等价 valid()。
    explicit operator bool() const noexcept { return valid(); }

    // 底层连续内存指针。
    value_type* data() noexcept { return value; }
    const value_type* data() const noexcept { return value; }
};

// 常用具体类型别名（float/double/long double）。
using plane = Plane<float>;
using dplane = Plane<double>;
using ldplane = Plane<long double>;

// 逐分量相等比较。
template<typename T>
[[nodiscard]] constexpr bool operator==(const Plane<T>& lhs, const Plane<T>& rhs) noexcept
{
    return lhs[0] == rhs[0] && lhs[1] == rhs[1] && lhs[2] == rhs[2] && lhs[3] == rhs[3];
}

// 逐分量不等比较。
template<typename T>
[[nodiscard]] constexpr bool operator!=(const Plane<T>& lhs, const Plane<T>& rhs) noexcept
{
    return lhs[0] != rhs[0] || lhs[1] != rhs[1] || lhs[2] != rhs[2] || lhs[3] != rhs[3];
}

// 字典序小于，用于容器排序。
template<typename T>
[[nodiscard]] constexpr bool operator<(const Plane<T>& lhs, const Plane<T>& rhs) noexcept
{
    if (lhs[0] < rhs[0]) return true;
    if (lhs[0] > rhs[0]) return false;
    if (lhs[1] < rhs[1]) return true;
    if (lhs[1] > rhs[1]) return false;
    if (lhs[2] < rhs[2]) return true;
    if (lhs[2] > rhs[2]) return false;
    return lhs[3] < rhs[3];
}

// 点到平面的有符号距离（Hessian 法式下为 dot(n, v) + p）。
template<typename T>
[[nodiscard]] constexpr T distance(const Plane<T>& pl, const Vec3<T>& v) noexcept
{
    return dot(pl.n, v) + pl.p;
}

// 点到平面的有符号距离（点类型可不同）。
template<typename T, typename R>
[[nodiscard]] constexpr T distance(const Plane<T>& pl, const Vec3<R>& v) noexcept
{
    using normal_type = typename Plane<T>::normal_type;
    return dot(pl.n, normal_type(v)) + pl.p;
}

// 判断包围球是否与凸多面体（法向量朝内的平面列表）整体或部分相交。
template<class PlaneItr, typename T>
[[nodiscard]] constexpr bool intersect(PlaneItr first, PlaneItr last, const Sphere<T>& s) noexcept
{
    auto negative_radius = -s.radius;
    for (auto itr = first; itr != last; ++itr)
    {
        if (distance(*itr, s.center) < negative_radius) return false;
    }
    return true;
}

// 判断包围球是否与凸多面体相交（多面体以容器形式传入）。
template<class Polytope, typename T>
[[nodiscard]] constexpr bool intersect(const Polytope& polytope, const Sphere<T>& s) noexcept
{
    return intersect(polytope.begin(), polytope.end(), s);
}

// 判断点是否在凸多面体内部（法向量朝内的平面列表）。
template<class PlaneItr, typename T>
[[nodiscard]] constexpr bool inside(PlaneItr first, PlaneItr last, const Vec3<T>& v,
                                    T epsilon = static_cast<T>(1e-10)) noexcept
{
    const auto negative_epsilon = -epsilon;
    for (auto itr = first; itr != last; ++itr)
    {
        if (distance(*itr, v) < negative_epsilon) return false;
    }
    return true;
}

// 判断点是否在凸多面体内部（多面体以容器形式传入）。
template<class Polytope, typename T>
[[nodiscard]] constexpr bool inside(const Polytope& polytope, const Vec3<T>& v,
                                    T epsilon = static_cast<T>(1e-10)) noexcept
{
    return inside(polytope.begin(), polytope.end(), v, epsilon);
}

} // namespace asg

#if defined(__clang__)
#    pragma clang diagnostic pop
#endif
#if defined(__GNUC__)
#    pragma GCC diagnostic pop
#endif
