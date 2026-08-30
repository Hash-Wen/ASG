#pragma once

// ---------------------------------------------------------------------------
// Sphere<T> 包围球，参考 VulkanSceneGraph 的 vsg::t_sphere 迁移（原版 MIT
// License）。表示为球心 center + 半径 radius（4 分量：x/y/z/r），内存与
// Vec4<T> 兼容。用于包围体相交测试（与 plane.h 的 intersect 配合）。
//
// 命名说明：模板类命名为 Sphere（PascalCase，遵循 PLS 规范）；具体别名保持
// 小写（sphere/dsphere/ldsphere），与 vsg 生态一致。
//
// 依赖：pls/maths/vec3.h（Vec3<T> 作为球心）、pls/maths/vec4.h（Vec4<T> 兼容
// 存储）。不依赖任何图形 API。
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

#include <pls/maths/vec3.h>
#include <pls/maths/vec4.h>

namespace pls
{

// 包围球模板（球心 + 半径）。
template<typename T>
struct Sphere
{
    using value_type = T;
    using vec_type = Vec4<T>;
    using center_type = Vec3<T>;

    union
    {
        value_type value[4]; // 连续 4 分量（x/y/z/r）
        vec_type vec;        // 以 Vec4 视角访问
        struct
        {
            value_type x, y, z, r; // 分量视角
        };
        struct
        {
            center_type center; // 球心
            value_type radius;  // 半径
        };
    };

    // 默认构造：球心在原点，半径为 -1（表示无效球）。
    constexpr Sphere() noexcept :
        value{Numbers<value_type>::zero(), Numbers<value_type>::zero(), Numbers<value_type>::zero(),
              Numbers<value_type>::minus_one()} {}

    // 拷贝构造。
    constexpr Sphere(const Sphere& s) noexcept :
        value{s[0], s[1], s[2], s[3]} {}

    // 拷贝赋值。
    constexpr Sphere& operator=(const Sphere&) = default;

    // 由不同类型球显式转换构造。
    template<typename R>
    constexpr explicit Sphere(const Sphere<R>& s) noexcept :
        value{static_cast<value_type>(s[0]), static_cast<value_type>(s[1]), static_cast<value_type>(s[2]),
              static_cast<value_type>(s[3])} {}

    // 由球心 + 半径构造（球心类型可不同）。
    template<typename R>
    constexpr Sphere(const Vec3<R>& c, T rad) noexcept :
        value{static_cast<value_type>(c.x), static_cast<value_type>(c.y), static_cast<value_type>(c.z), rad} {}

    // 由四个标量构造（类型可不同）。
    template<typename R>
    constexpr Sphere(R sx, R sy, R sz, R sr) noexcept :
        value{static_cast<value_type>(sx), static_cast<value_type>(sy), static_cast<value_type>(sz),
              static_cast<value_type>(sr)} {}

    // 分量数量（编译期常量）。
    constexpr static std::size_t size() noexcept { return 4; }

    // 下标访问。
    value_type& operator[](std::size_t i) noexcept { return value[i]; }
    value_type operator[](std::size_t i) const noexcept { return value[i]; }

    // 由不同类型球赋值。
    template<typename R>
    Sphere& operator=(const Sphere<R>& rhs) noexcept
    {
        value[0] = static_cast<value_type>(rhs[0]);
        value[1] = static_cast<value_type>(rhs[1]);
        value[2] = static_cast<value_type>(rhs[2]);
        value[3] = static_cast<value_type>(rhs[3]);
        return *this;
    }

    // 一次性设置球心坐标与半径。
    void set(value_type in_x, value_type in_y, value_type in_z, value_type in_r) noexcept
    {
        x = in_x;
        y = in_y;
        z = in_z;
        r = in_r;
    }

    // 由球心向量 + 半径设置（球心类型可不同）。
    template<typename R>
    void set(const Vec3<R>& c, T rad) noexcept
    {
        x = static_cast<value_type>(c.x);
        y = static_cast<value_type>(c.y);
        z = static_cast<value_type>(c.z);
        r = rad;
    }

    // 有效性判断：半径非负即为有效球。
    bool valid() const noexcept { return radius >= Numbers<value_type>::zero(); }

    // 显式 bool 转换：等价 valid()。
    explicit operator bool() const noexcept { return valid(); }

    // 底层连续内存指针。
    value_type* data() noexcept { return value; }
    const value_type* data() const noexcept { return value; }

    // 重置为无效球（球心归零、半径 -1）。
    void reset() noexcept
    {
        center.set(Numbers<value_type>::zero(), Numbers<value_type>::zero(), Numbers<value_type>::zero());
        radius = Numbers<value_type>::minus_one();
    }
};

// 常用具体类型别名（float/double/long double）。
using sphere = Sphere<float>;
using dsphere = Sphere<double>;
using ldsphere = Sphere<long double>;

// 逐分量相等比较。
template<typename T>
[[nodiscard]] constexpr bool operator==(const Sphere<T>& lhs, const Sphere<T>& rhs) noexcept
{
    return (lhs.center == rhs.center) && (lhs.radius == rhs.radius);
}

// 逐分量不等比较。
template<typename T>
[[nodiscard]] constexpr bool operator!=(const Sphere<T>& lhs, const Sphere<T>& rhs) noexcept
{
    return (lhs.center != rhs.center) || (lhs.radius != rhs.radius);
}

// 字典序小于（先比球心，再比半径），用于容器排序。
template<typename T>
[[nodiscard]] constexpr bool operator<(const Sphere<T>& lhs, const Sphere<T>& rhs) noexcept
{
    if (lhs.center < rhs.center) return true;
    if (rhs.center < lhs.center) return false;
    return lhs.radius < rhs.radius;
}

} // namespace pls

#if defined(__clang__)
#    pragma clang diagnostic pop
#endif
#if defined(__GNUC__)
#    pragma GCC diagnostic pop
#endif
