#pragma once

// ---------------------------------------------------------------------------
// Mat4<T> 4×4 矩阵，参考 VulkanSceneGraph 的 vsg::t_mat4 迁移（原版 MIT
// License）。采用列主序（column-major）存储，与 Diligent/Vulkan/OpenGL 一致：
// value[0]~value[3] 分别为第 0~3 列，每列是一个 Vec4<T>。是图形变换的核心类型。
//
// 命名说明：模板类命名为 Mat4（PascalCase，遵循 asg 规范）；具体别名保持小写
// （mat4/dmat4/ldmat4），沿用图形 API/GLSL 通用惯例，与 vsg 生态一致。
//
// 依赖：asg/maths/plane.h（Plane<T>，用于矩阵·平面乘法）、
//      asg/maths/vec3.h、asg/maths/vec4.h。不依赖任何图形 API。
//
// 注：原版两个矩阵·平面乘法存在返回类型与函数体不一致的笔误（mat4*plane 声明
// 返回 t_plane<R> 却 return t_plane<T>），此处已按声明语义修复为返回 t_plane<R>。
// ---------------------------------------------------------------------------

#include <asg/maths/plane.h>
#include <asg/maths/vec3.h>
#include <asg/maths/vec4.h>

namespace asg
{

// 4×4 列主序矩阵模板。
template<typename T>
struct Mat4
{
public:
    using value_type = T;
    using column_type = Vec4<T>;

    column_type value[4]; // 四列，每列一个 Vec4<T>

    // 默认构造：单位矩阵（对角线为 1，其余为 0）。
    constexpr Mat4() noexcept :
        value{{Numbers<value_type>::one(), Numbers<value_type>::zero(), Numbers<value_type>::zero(),
               Numbers<value_type>::zero()},
              {Numbers<value_type>::zero(), Numbers<value_type>::one(), Numbers<value_type>::zero(),
               Numbers<value_type>::zero()},
              {Numbers<value_type>::zero(), Numbers<value_type>::zero(), Numbers<value_type>::one(),
               Numbers<value_type>::zero()},
              {Numbers<value_type>::zero(), Numbers<value_type>::zero(), Numbers<value_type>::zero(),
               Numbers<value_type>::one()}} {}

    // 标量对角构造：生成对角矩阵（主对角为 v，其余为 0）。
    constexpr explicit Mat4(value_type v) noexcept :
        value{{v, Numbers<value_type>::zero(), Numbers<value_type>::zero(), Numbers<value_type>::zero()},
              {Numbers<value_type>::zero(), v, Numbers<value_type>::zero(), Numbers<value_type>::zero()},
              {Numbers<value_type>::zero(), Numbers<value_type>::zero(), v, Numbers<value_type>::zero()},
              {Numbers<value_type>::zero(), Numbers<value_type>::zero(), Numbers<value_type>::zero(), v}} {}

    // 按列主序由 16 个分量构造：v0~v3 第 0 列，v4~v7 第 1 列，v8~v11 第 2 列，v12~v15 第 3 列。
    constexpr Mat4(value_type v0, value_type v1, value_type v2, value_type v3,       // 第 0 列
                   value_type v4, value_type v5, value_type v6, value_type v7,       // 第 1 列
                   value_type v8, value_type v9, value_type v10, value_type v11,     // 第 2 列
                   value_type v12, value_type v13, value_type v14, value_type v15) noexcept : // 第 3 列
        value{{v0, v1, v2, v3},
              {v4, v5, v6, v7},
              {v8, v9, v10, v11},
              {v12, v13, v14, v15}} {}

    // 由连续 16 分量数组构造（列主序）。
    constexpr explicit Mat4(value_type v[16]) noexcept :
        value{{v[0], v[1], v[2], v[3]},
              {v[4], v[5], v[6], v[7]},
              {v[8], v[9], v[10], v[11]},
              {v[12], v[13], v[14], v[15]}} {}

    // 由四列向量构造。
    constexpr Mat4(const column_type& c0, const column_type& c1, const column_type& c2,
                   const column_type& c3) noexcept :
        value{c0, c1, c2, c3} {}

    // 由不同类型矩阵显式转换构造。
    template<typename R>
    explicit Mat4(const Mat4<R>& rhs) noexcept
    {
        value[0] = rhs[0];
        value[1] = rhs[1];
        value[2] = rhs[2];
        value[3] = rhs[3];
    }

    // 元素总数、列数、行数（编译期常量）。
    constexpr static std::size_t size() noexcept { return 16; }
    constexpr static std::size_t columns() noexcept { return 4; }
    constexpr static std::size_t rows() noexcept { return 4; }

    // 按列访问（返回整列向量）。
    column_type& operator[](std::size_t c) noexcept { return value[c]; }
    const column_type& operator[](std::size_t c) const noexcept { return value[c]; }

    // 按（列, 行）访问单个元素。
    value_type& operator()(std::size_t c, std::size_t r) noexcept { return value[c][r]; }
    value_type operator()(std::size_t c, std::size_t r) const noexcept { return value[c][r]; }

    // 由不同类型矩阵赋值。
    template<typename R>
    Mat4& operator=(const Mat4<R>& rhs) noexcept
    {
        value[0] = rhs[0];
        value[1] = rhs[1];
        value[2] = rhs[2];
        value[3] = rhs[3];
        return *this;
    }

    // 按列主序一次性设置 16 个分量。
    void set(value_type v0, value_type v1, value_type v2, value_type v3,     // 第 0 列
             value_type v4, value_type v5, value_type v6, value_type v7,     // 第 1 列
             value_type v8, value_type v9, value_type v10, value_type v11,   // 第 2 列
             value_type v12, value_type v13, value_type v14, value_type v15) noexcept // 第 3 列
    {
        value[0].set(v0, v1, v2, v3);
        value[1].set(v4, v5, v6, v7);
        value[2].set(v8, v9, v10, v11);
        value[3].set(v12, v13, v14, v15);
    }

    // 由不同类型矩阵整体赋值。
    template<typename R>
    void set(const Mat4<R>& rhs) noexcept
    {
        value[0] = rhs[0];
        value[1] = rhs[1];
        value[2] = rhs[2];
        value[3] = rhs[3];
    }

    // 底层连续内存指针（列主序，16 个 value_type 连续）。
    value_type* data() noexcept { return value[0].data(); }
    const value_type* data() const noexcept { return value[0].data(); }
};

// 常用具体类型别名（float/double/long double）。
using mat4 = Mat4<float>;
using dmat4 = Mat4<double>;
using ldmat4 = Mat4<long double>;

// 逐列相等比较。
template<typename T>
[[nodiscard]] constexpr bool operator==(const Mat4<T>& lhs, const Mat4<T>& rhs) noexcept
{
    return lhs.value[0] == rhs.value[0] && lhs.value[1] == rhs.value[1] && lhs.value[2] == rhs.value[2] &&
           lhs.value[3] == rhs.value[3];
}

// 逐列不等比较。
template<typename T>
[[nodiscard]] constexpr bool operator!=(const Mat4<T>& lhs, const Mat4<T>& rhs) noexcept
{
    return lhs.value[0] != rhs.value[0] || lhs.value[1] != rhs.value[1] || lhs.value[2] != rhs.value[2] ||
           lhs.value[3] != rhs.value[3];
}

// 逐列字典序小于，用于容器排序。
template<typename T>
[[nodiscard]] constexpr bool operator<(const Mat4<T>& lhs, const Mat4<T>& rhs) noexcept
{
    if (lhs.value[0] < rhs.value[0]) return true;
    if (rhs.value[0] < lhs.value[0]) return false;
    if (lhs.value[1] < rhs.value[1]) return true;
    if (rhs.value[1] < lhs.value[1]) return false;
    if (lhs.value[2] < rhs.value[2]) return true;
    if (rhs.value[2] < lhs.value[2]) return false;
    return lhs.value[3] < rhs.value[3];
}

// 矩阵乘法辅助：计算 lhs * rhs 结果中第 c 列第 r 行元素。
template<typename T>
[[nodiscard]] constexpr T dot(const Mat4<T>& lhs, const Mat4<T>& rhs, std::size_t c, std::size_t r) noexcept
{
    return lhs[0][r] * rhs[c][0] + lhs[1][r] * rhs[c][1] + lhs[2][r] * rhs[c][2] + lhs[3][r] * rhs[c][3];
}

// 矩阵乘矩阵。
template<typename T>
[[nodiscard]] constexpr Mat4<T> operator*(const Mat4<T>& lhs, const Mat4<T>& rhs) noexcept
{
    return Mat4<T>(dot(lhs, rhs, 0, 0), dot(lhs, rhs, 0, 1), dot(lhs, rhs, 0, 2), dot(lhs, rhs, 0, 3),
                   dot(lhs, rhs, 1, 0), dot(lhs, rhs, 1, 1), dot(lhs, rhs, 1, 2), dot(lhs, rhs, 1, 3),
                   dot(lhs, rhs, 2, 0), dot(lhs, rhs, 2, 1), dot(lhs, rhs, 2, 2), dot(lhs, rhs, 2, 3),
                   dot(lhs, rhs, 3, 0), dot(lhs, rhs, 3, 1), dot(lhs, rhs, 3, 2), dot(lhs, rhs, 3, 3));
}

// 矩阵乘列向量。
template<typename T>
[[nodiscard]] constexpr Vec4<T> operator*(const Mat4<T>& lhs, const Vec4<T>& rhs) noexcept
{
    return Vec4<T>(lhs[0][0] * rhs[0] + lhs[1][0] * rhs[1] + lhs[2][0] * rhs[2] + lhs[3][0] * rhs[3],
                   lhs[0][1] * rhs[0] + lhs[1][1] * rhs[1] + lhs[2][1] * rhs[2] + lhs[3][1] * rhs[3],
                   lhs[0][2] * rhs[0] + lhs[1][2] * rhs[1] + lhs[2][2] * rhs[2] + lhs[3][2] * rhs[3],
                   lhs[0][3] * rhs[0] + lhs[1][3] * rhs[1] + lhs[2][3] * rhs[2] + lhs[3][3] * rhs[3]);
}

// 矩阵右乘平面：把平面从某坐标系变换到另一坐标系。注意不能直接用于坐标变换，
// 应使用矩阵的逆转置；结果按法向量长度归一化以保持 Hessian 法式。
template<typename T, typename R>
[[nodiscard]] Plane<R> operator*(const Mat4<T>& lhs, const Plane<R>& rhs) noexcept
{
    Plane<R> transformed(lhs[0][0] * rhs[0] + lhs[1][0] * rhs[1] + lhs[2][0] * rhs[2] + lhs[3][0] * rhs[3],
                         lhs[0][1] * rhs[0] + lhs[1][1] * rhs[1] + lhs[2][1] * rhs[2] + lhs[3][1] * rhs[3],
                         lhs[0][2] * rhs[0] + lhs[1][2] * rhs[1] + lhs[2][2] * rhs[2] + lhs[3][2] * rhs[3],
                         lhs[0][3] * rhs[0] + lhs[1][3] * rhs[1] + lhs[2][3] * rhs[2] + lhs[3][3] * rhs[3]);
    R inv = static_cast<R>(1.0) / length(transformed.n);
    return Plane<R>(transformed[0] * inv, transformed[1] * inv, transformed[2] * inv, transformed[3] * inv);
}

// 行向量乘矩阵（等价于矩阵转置乘列向量）。
template<typename T>
[[nodiscard]] constexpr Vec4<T> operator*(const Vec4<T>& lhs, const Mat4<T>& rhs) noexcept
{
    return Vec4<T>(lhs[0] * rhs[0][0] + lhs[1] * rhs[0][1] + lhs[2] * rhs[0][2] + lhs[3] * rhs[0][3],
                   lhs[0] * rhs[1][0] + lhs[1] * rhs[1][1] + lhs[2] * rhs[1][2] + lhs[3] * rhs[1][3],
                   lhs[0] * rhs[2][0] + lhs[1] * rhs[2][1] + lhs[2] * rhs[2][2] + lhs[3] * rhs[2][3],
                   lhs[0] * rhs[3][0] + lhs[1] * rhs[3][1] + lhs[2] * rhs[3][2] + lhs[3] * rhs[3][3]);
}

// 平面左乘矩阵：若矩阵为 local-to-world 的逆（即 world-to-local），则可将平面
// 从局部坐标变换到世界坐标；结果按法向量长度归一化以保持 Hessian 法式。
template<typename T, typename R>
[[nodiscard]] Plane<T> operator*(const Plane<T>& lhs, const Mat4<R>& rhs) noexcept
{
    Plane<T> transformed(lhs[0] * rhs[0][0] + lhs[1] * rhs[0][1] + lhs[2] * rhs[0][2] + lhs[3] * rhs[0][3],
                         lhs[0] * rhs[1][0] + lhs[1] * rhs[1][1] + lhs[2] * rhs[1][2] + lhs[3] * rhs[1][3],
                         lhs[0] * rhs[2][0] + lhs[1] * rhs[2][1] + lhs[2] * rhs[2][2] + lhs[3] * rhs[2][3],
                         lhs[0] * rhs[3][0] + lhs[1] * rhs[3][1] + lhs[2] * rhs[3][2] + lhs[3] * rhs[3][3]);
    T inv = Numbers<T>::one() / length(transformed.n);
    return Plane<T>(transformed[0] * inv, transformed[1] * inv, transformed[2] * inv, transformed[3] * inv);
}

// 矩阵乘三维向量（齐次坐标下乘，再做透视除法）。
template<typename T>
[[nodiscard]] constexpr Vec3<T> operator*(const Mat4<T>& lhs, const Vec3<T>& rhs) noexcept
{
    T inv = Numbers<T>::one() / (lhs[0][3] * rhs[0] + lhs[1][3] * rhs[1] + lhs[2][3] * rhs[2] + lhs[3][3]);
    return Vec3<T>((lhs[0][0] * rhs[0] + lhs[1][0] * rhs[1] + lhs[2][0] * rhs[2] + lhs[3][0]) * inv,
                   (lhs[0][1] * rhs[0] + lhs[1][1] * rhs[1] + lhs[2][1] * rhs[2] + lhs[3][1]) * inv,
                   (lhs[0][2] * rhs[0] + lhs[1][2] * rhs[1] + lhs[2][2] * rhs[2] + lhs[3][2]) * inv);
}

// 三维向量乘矩阵（行向量形式，等价于矩阵转置乘向量，再做透视除法）。
template<typename T>
[[nodiscard]] constexpr Vec3<T> operator*(const Vec3<T>& lhs, const Mat4<T>& rhs) noexcept
{
    T inv = Numbers<T>::one() / (lhs[0] * rhs[3][0] + lhs[1] * rhs[3][1] + lhs[2] * rhs[3][2] + rhs[3][3]);
    return Vec3<T>((lhs[0] * rhs[0][0] + lhs[1] * rhs[0][1] + lhs[2] * rhs[0][2] + rhs[0][3]) * inv,
                   (lhs[0] * rhs[1][0] + lhs[1] * rhs[1][1] + lhs[2] * rhs[1][2] + rhs[1][3]) * inv,
                   (lhs[0] * rhs[2][0] + lhs[1] * rhs[2][1] + lhs[2] * rhs[2][2] + rhs[2][3]) * inv);
}

} // namespace asg
