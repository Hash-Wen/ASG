#pragma once

// ---------------------------------------------------------------------------
// Mat3<T> 3×3 矩阵，参考 VulkanSceneGraph 的 vsg::t_mat3 迁移（原版 MIT
// License）。采用列主序（column-major）存储，与 Diligent/Vulkan/OpenGL 一致：
// value[0]/value[1]/value[2] 分别为第 0/1/2 列，每列是一个 Vec3<T>。
//
// 命名说明：模板类命名为 Mat3（PascalCase，遵循 asg 规范）；具体别名保持小写
// （mat3/dmat3），沿用图形 API/GLSL 通用惯例，与 vsg 生态一致。
//
// 依赖：asg/maths/vec3.h（Vec3<T> 作为列类型）。不依赖任何图形 API。
// ---------------------------------------------------------------------------

#include <asg/maths/vec3.h>

namespace asg
{

// 3×3 列主序矩阵模板。
template<typename T>
struct Mat3
{
public:
    using value_type = T;
    using column_type = Vec3<T>;

    column_type value[3]; // 三列，每列一个 Vec3<T>

    // 默认构造：单位矩阵（对角线为 1，其余为 0）。
    constexpr Mat3() noexcept :
        value{{Numbers<value_type>::one(), Numbers<value_type>::zero(), Numbers<value_type>::zero()},
              {Numbers<value_type>::zero(), Numbers<value_type>::one(), Numbers<value_type>::zero()},
              {Numbers<value_type>::zero(), Numbers<value_type>::zero(), Numbers<value_type>::one()}} {}

    // 标量对角构造：生成对角矩阵（主对角为 v，其余为 0）。
    constexpr explicit Mat3(value_type v) noexcept :
        value{{v, Numbers<value_type>::zero(), Numbers<value_type>::zero()},
              {Numbers<value_type>::zero(), v, Numbers<value_type>::zero()},
              {Numbers<value_type>::zero(), Numbers<value_type>::zero(), v}} {}

    // 按列主序由 9 个分量构造：v0~v2 为第 0 列，v3~v5 为第 1 列，v6~v8 为第 2 列。
    constexpr Mat3(value_type v0, value_type v1, value_type v2, // 第 0 列
                   value_type v3, value_type v4, value_type v5, // 第 1 列
                   value_type v6, value_type v7, value_type v8) noexcept : // 第 2 列
        value{{v0, v1, v2},
              {v3, v4, v5},
              {v6, v7, v8}} {}

    // 由连续 9 分量数组构造（列主序）。
    constexpr explicit Mat3(value_type v[9]) noexcept :
        value{{v[0], v[1], v[2]},
              {v[3], v[4], v[5]},
              {v[6], v[7], v[8]}} {}

    // 由三列向量构造。
    constexpr Mat3(const column_type& c0, const column_type& c1, const column_type& c2) noexcept :
        value{c0, c1, c2} {}

    // 由不同类型矩阵显式转换构造。
    template<typename R>
    explicit Mat3(const Mat3<R>& rhs) noexcept
    {
        value[0] = rhs[0];
        value[1] = rhs[1];
        value[2] = rhs[2];
    }

    // 元素总数、列数、行数（编译期常量）。
    constexpr static std::size_t size() noexcept { return 9; }
    constexpr static std::size_t columns() noexcept { return 3; }
    constexpr static std::size_t rows() noexcept { return 3; }

    // 按列访问（返回整列向量）。
    column_type& operator[](std::size_t c) noexcept { return value[c]; }
    const column_type& operator[](std::size_t c) const noexcept { return value[c]; }

    // 按（列, 行）访问单个元素。
    value_type& operator()(std::size_t c, std::size_t r) noexcept { return value[c][r]; }
    value_type operator()(std::size_t c, std::size_t r) const noexcept { return value[c][r]; }

    // 由不同类型矩阵赋值。
    template<typename R>
    Mat3& operator=(const Mat3<R>& rhs) noexcept
    {
        value[0] = rhs[0];
        value[1] = rhs[1];
        value[2] = rhs[2];
        return *this;
    }

    // 按列主序一次性设置 9 个分量。
    void set(value_type v0, value_type v1, value_type v2, // 第 0 列
             value_type v3, value_type v4, value_type v5, // 第 1 列
             value_type v6, value_type v7, value_type v8) noexcept // 第 2 列
    {
        value[0].set(v0, v1, v2);
        value[1].set(v3, v4, v5);
        value[2].set(v6, v7, v8);
    }

    // 由不同类型矩阵整体赋值。
    template<typename R>
    void set(const Mat3<R>& rhs) noexcept
    {
        value[0] = rhs[0];
        value[1] = rhs[1];
        value[2] = rhs[2];
    }

    // 底层连续内存指针（列主序，9 个 value_type 连续）。
    value_type* data() noexcept { return value[0].data(); }
    const value_type* data() const noexcept { return value[0].data(); }
};

// 常用具体类型别名（float/double）。
using mat3 = Mat3<float>;
using dmat3 = Mat3<double>;

// 逐列相等比较。
template<typename T>
[[nodiscard]] constexpr bool operator==(const Mat3<T>& lhs, const Mat3<T>& rhs) noexcept
{
    return lhs.value[0] == rhs.value[0] && lhs.value[1] == rhs.value[1] && lhs.value[2] == rhs.value[2];
}

// 逐列不等比较。
template<typename T>
[[nodiscard]] constexpr bool operator!=(const Mat3<T>& lhs, const Mat3<T>& rhs) noexcept
{
    return lhs.value[0] != rhs.value[0] || lhs.value[1] != rhs.value[1] || lhs.value[2] != rhs.value[2];
}

// 逐列字典序小于，用于容器排序。
template<typename T>
[[nodiscard]] constexpr bool operator<(const Mat3<T>& lhs, const Mat3<T>& rhs) noexcept
{
    if (lhs.value[0] < rhs.value[0]) return true;
    if (rhs.value[0] < lhs.value[0]) return false;
    if (lhs.value[1] < rhs.value[1]) return true;
    if (rhs.value[1] < lhs.value[1]) return false;
    return lhs.value[2] < rhs.value[2];
}

// 矩阵乘法辅助：计算 lhs * rhs 结果中第 c 列第 r 行元素。
// （即 lhs 第 r 行与 rhs 第 c 列的点积，列主序下标下等价于下述求和。）
template<typename T>
[[nodiscard]] constexpr T dot(const Mat3<T>& lhs, const Mat3<T>& rhs, std::size_t c, std::size_t r) noexcept
{
    return lhs[0][r] * rhs[c][0] + lhs[1][r] * rhs[c][1] + lhs[2][r] * rhs[c][2];
}

// 矩阵乘矩阵。
template<typename T>
[[nodiscard]] constexpr Mat3<T> operator*(const Mat3<T>& lhs, const Mat3<T>& rhs) noexcept
{
    return Mat3<T>(dot(lhs, rhs, 0, 0), dot(lhs, rhs, 0, 1), dot(lhs, rhs, 0, 2),
                   dot(lhs, rhs, 1, 0), dot(lhs, rhs, 1, 1), dot(lhs, rhs, 1, 2),
                   dot(lhs, rhs, 2, 0), dot(lhs, rhs, 2, 1), dot(lhs, rhs, 2, 2));
}

// 矩阵乘列向量（列主序：结果第 i 行为矩阵第 i 行与向量点积）。
template<typename T>
[[nodiscard]] constexpr Vec3<T> operator*(const Mat3<T>& lhs, const Vec3<T>& rhs) noexcept
{
    return Vec3<T>(lhs[0][0] * rhs[0] + lhs[1][0] * rhs[1] + lhs[2][0] * rhs[2],
                   lhs[0][1] * rhs[0] + lhs[1][1] * rhs[1] + lhs[2][1] * rhs[2],
                   lhs[0][2] * rhs[0] + lhs[1][2] * rhs[1] + lhs[2][2] * rhs[2]);
}

// 行向量乘矩阵（结果第 i 列为行向量与矩阵第 i 列点积）。
template<typename T>
[[nodiscard]] constexpr Vec3<T> operator*(const Vec3<T>& lhs, const Mat3<T>& rhs) noexcept
{
    return Vec3<T>(lhs[0] * rhs[0][0] + lhs[1] * rhs[0][1] + lhs[2] * rhs[0][2],
                   lhs[0] * rhs[1][0] + lhs[1] * rhs[1][1] + lhs[2] * rhs[1][2],
                   lhs[0] * rhs[2][0] + lhs[1] * rhs[2][1] + lhs[2] * rhs[2][2]);
}

} // namespace asg
