#pragma once

// ---------------------------------------------------------------------------
// Mat2<T> 2×2 矩阵，参考 VulkanSceneGraph 的 vsg::t_mat2 迁移（原版 MIT
// License）。采用列主序（column-major）存储，与 Diligent/Vulkan/OpenGL 一致：
// value[0] 为第 0 列、value[1] 为第 1 列，每列是一个 Vec2<T>。
//
// 命名说明：模板类命名为 Mat2（PascalCase，遵循 asg 规范）；具体别名保持小写
// （mat2/dmat2），沿用图形 API/GLSL 通用惯例，与 vsg 生态一致。
//
// 依赖：asg/maths/vec2.h（Vec2<T> 作为列类型）。不依赖任何图形 API。
// ---------------------------------------------------------------------------

#include <asg/maths/vec2.h>

namespace asg
{

// 2×2 列主序矩阵模板。
template<typename T>
struct Mat2
{
public:
    using value_type = T;
    using column_type = Vec2<T>;

    column_type value[2]; // 两列，每列一个 Vec2<T>

    // 默认构造：单位矩阵（对角线为 1，其余为 0）。
    constexpr Mat2() noexcept :
        value{{Numbers<value_type>::one(), Numbers<value_type>::zero()},
              {Numbers<value_type>::zero(), Numbers<value_type>::one()}} {}

    // 标量对角构造：生成对角矩阵（主对角为 v，其余为 0）。
    constexpr explicit Mat2(value_type v) noexcept :
        value{{v, Numbers<value_type>::zero()},
              {Numbers<value_type>::zero(), v}} {}

    // 按列主序由 4 个分量构造：v0/v1 为第 0 列，v2/v3 为第 1 列。
    constexpr Mat2(value_type v0, value_type v1, // 第 0 列
                   value_type v2, value_type v3) noexcept : // 第 1 列
        value{{v0, v1},
              {v2, v3}} {}

    // 由连续 4 分量数组构造（列主序）。
    constexpr explicit Mat2(value_type v[4]) noexcept :
        value{{v[0], v[1]},
              {v[2], v[3]}} {}

    // 由两列向量构造。
    constexpr Mat2(const column_type& c0, const column_type& c1) noexcept :
        value{c0, c1} {}

    // 由不同类型矩阵显式转换构造。
    template<typename R>
    explicit Mat2(const Mat2<R>& rhs) noexcept
    {
        value[0] = rhs[0];
        value[1] = rhs[1];
    }

    // 元素总数、列数、行数（编译期常量）。
    constexpr static std::size_t size() noexcept { return 4; }
    constexpr static std::size_t columns() noexcept { return 2; }
    constexpr static std::size_t rows() noexcept { return 2; }

    // 按列访问（返回整列向量）。
    column_type& operator[](std::size_t c) noexcept { return value[c]; }
    const column_type& operator[](std::size_t c) const noexcept { return value[c]; }

    // 按（列, 行）访问单个元素。
    value_type& operator()(std::size_t c, std::size_t r) noexcept { return value[c][r]; }
    value_type operator()(std::size_t c, std::size_t r) const noexcept { return value[c][r]; }

    // 由不同类型矩阵赋值。
    template<typename R>
    Mat2& operator=(const Mat2<R>& rhs) noexcept
    {
        value[0] = rhs[0];
        value[1] = rhs[1];
        return *this;
    }

    // 按列主序一次性设置 4 个分量。
    void set(value_type v0, value_type v1, // 第 0 列
             value_type v2, value_type v3) noexcept // 第 1 列
    {
        value[0].set(v0, v1);
        value[1].set(v2, v3);
    }

    // 由不同类型矩阵整体赋值。
    template<typename R>
    void set(const Mat2<R>& rhs) noexcept
    {
        value[0] = rhs[0];
        value[1] = rhs[1];
    }

    // 底层连续内存指针（列主序，4 个 value_type 连续）。
    value_type* data() noexcept { return value[0].data(); }
    const value_type* data() const noexcept { return value[0].data(); }
};

// 常用具体类型别名（float/double）。
using mat2 = Mat2<float>;
using dmat2 = Mat2<double>;

// 逐列相等比较。
template<typename T>
[[nodiscard]] constexpr bool operator==(const Mat2<T>& lhs, const Mat2<T>& rhs) noexcept
{
    return lhs.value[0] == rhs.value[0] && lhs.value[1] == rhs.value[1];
}

// 逐列不等比较。
template<typename T>
[[nodiscard]] constexpr bool operator!=(const Mat2<T>& lhs, const Mat2<T>& rhs) noexcept
{
    return lhs.value[0] != rhs.value[0] || lhs.value[1] != rhs.value[1];
}

// 逐列字典序小于，用于容器排序。
template<typename T>
[[nodiscard]] constexpr bool operator<(const Mat2<T>& lhs, const Mat2<T>& rhs) noexcept
{
    if (lhs.value[0] < rhs.value[0]) return true;
    if (rhs.value[0] < lhs.value[0]) return false;
    return lhs.value[1] < rhs.value[1];
}

// 矩阵乘法辅助：计算 lhs * rhs 结果中第 c 列第 r 行元素。
// （即 lhs 第 r 行与 rhs 第 c 列的点积，列主序下标下等价于下述求和。）
template<typename T>
[[nodiscard]] constexpr T dot(const Mat2<T>& lhs, const Mat2<T>& rhs, std::size_t c, std::size_t r) noexcept
{
    return lhs[0][r] * rhs[c][0] + lhs[1][r] * rhs[c][1];
}

// 矩阵乘矩阵。
template<typename T>
[[nodiscard]] constexpr Mat2<T> operator*(const Mat2<T>& lhs, const Mat2<T>& rhs) noexcept
{
    return Mat2<T>(dot(lhs, rhs, 0, 0), dot(lhs, rhs, 0, 1),
                   dot(lhs, rhs, 1, 0), dot(lhs, rhs, 1, 1));
}

// 矩阵乘列向量（列主序：结果第 i 行为矩阵第 i 行与向量点积）。
template<typename T>
[[nodiscard]] constexpr Vec2<T> operator*(const Mat2<T>& lhs, const Vec2<T>& rhs) noexcept
{
    return Vec2<T>(lhs[0][0] * rhs[0] + lhs[1][0] * rhs[1],
                   lhs[0][1] * rhs[0] + lhs[1][1] * rhs[1]);
}

// 行向量乘矩阵（结果第 i 列为行向量与矩阵第 i 列点积）。
template<typename T>
[[nodiscard]] constexpr Vec2<T> operator*(const Vec2<T>& lhs, const Mat2<T>& rhs) noexcept
{
    return Vec2<T>(lhs[0] * rhs[0][0] + lhs[1] * rhs[0][1],
                   lhs[0] * rhs[1][0] + lhs[1] * rhs[1][1]);
}

} // namespace asg
