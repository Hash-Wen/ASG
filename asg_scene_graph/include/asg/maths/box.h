#pragma once

// ---------------------------------------------------------------------------
// Box<T> 轴对齐包围盒（Axis-Aligned Bounding Box），参考 VulkanSceneGraph 的
// vsg::t_box 迁移（原版 MIT License）。表示为最小角 min + 最大角 max 两个
// Vec3<T>，二者在内存中连续（data() 返回 6 个连续分量）。提供扩展（add 点/
// 盒）、有效性判断、比较与排序等运算。
//
// 命名说明：模板类命名为 Box（PascalCase，遵循 asg 规范）；具体别名保持小写
// （box/dbox/ldbox），与 vsg 生态一致。
//
// 依赖：asg/maths/vec3.h（Vec3<T> 作为角点）、标准库 <limits>。不依赖任何
// 图形 API。
// ---------------------------------------------------------------------------

#include <asg/maths/vec3.h>

#include <limits>

namespace asg
{

// 轴对齐包围盒模板（最小角 + 最大角）。
template<typename T>
struct Box
{
    using value_type = T;
    using vec_type = Vec3<T>;

    // 最小角。默认初始化为"空盒"哨兵：min 取正最大值、max 取最低值，
    // 使得空盒满足 min > max，valid() 返回 false。
    vec_type min = vec_type(std::numeric_limits<value_type>::max(),
                            std::numeric_limits<value_type>::max(),
                            std::numeric_limits<value_type>::max());
    // 最大角（空盒哨兵见上）。
    vec_type max = vec_type(std::numeric_limits<value_type>::lowest(),
                            std::numeric_limits<value_type>::lowest(),
                            std::numeric_limits<value_type>::lowest());

    // 默认构造：空盒（min > max）。
    constexpr Box() noexcept = default;

    // 拷贝构造。
    constexpr Box(const Box& b) noexcept = default;

    // 拷贝赋值。
    constexpr Box& operator=(const Box&) = default;

    // 由不同类型盒显式转换构造。
    template<typename R>
    constexpr explicit Box(const Box<R>& b) noexcept :
        min(b.min),
        max(b.max) {}

    // 由最小角 + 最大角构造。
    constexpr Box(const vec_type& in_min, const vec_type& in_max) noexcept :
        min(in_min),
        max(in_max) {}

    // 分量数量（6：min 3 分量 + max 3 分量）。
    constexpr static std::size_t size() noexcept { return 6; }

    // 下标访问（前 3 分量为 min，后 3 分量为 max；依赖两 Vec3 连续存储，
    // 与 vsg 原版一致）。
    value_type& operator[](std::size_t i) noexcept { return data()[i]; }
    value_type operator[](std::size_t i) const noexcept { return data()[i]; }

    // 有效性判断：原版仅以 min.x <= max.x 判断（reset 后 min.x > max.x 即
    // 为"空盒"哨兵，单轴判断已足够）。
    bool valid() const noexcept { return min.x <= max.x; }

    // 显式 bool 转换：等价 valid()。
    explicit operator bool() const noexcept { return valid(); }

    // 底层连续内存指针（min/max 共 6 个连续分量）。
    value_type* data() noexcept { return min.data(); }
    const value_type* data() const noexcept { return min.data(); }

    // 重置为空盒（恢复哨兵值）。
    void reset() noexcept
    {
        min = vec_type(std::numeric_limits<value_type>::max(),
                       std::numeric_limits<value_type>::max(),
                       std::numeric_limits<value_type>::max());
        max = vec_type(std::numeric_limits<value_type>::lowest(),
                       std::numeric_limits<value_type>::lowest(),
                       std::numeric_limits<value_type>::lowest());
    }

    // 扩展包围盒以包含点（点分量类型可不同）。
    template<typename R>
    void add(const Vec3<R>& v) noexcept
    {
        add(v.x, v.y, v.z);
    }

    // 扩展包围盒以包含点。
    void add(value_type x, value_type y, value_type z) noexcept
    {
        if (x < min.x) min.x = x;
        if (y < min.y) min.y = y;
        if (z < min.z) min.z = z;
        if (x > max.x) max.x = x;
        if (y > max.y) max.y = y;
        if (z > max.z) max.z = z;
    }

    // 扩展包围盒以包含另一个盒（盒分量类型可不同）。
    template<typename R>
    void add(const Box<R>& bb) noexcept
    {
        if (bb.min.x < min.x) min.x = bb.min.x;
        if (bb.min.y < min.y) min.y = bb.min.y;
        if (bb.min.z < min.z) min.z = bb.min.z;
        if (bb.max.x > max.x) max.x = bb.max.x;
        if (bb.max.y > max.y) max.y = bb.max.y;
        if (bb.max.z > max.z) max.z = bb.max.z;
    }
};

// 常用具体类型别名（float/double/long double）。
using box = Box<float>;
using dbox = Box<double>;
using ldbox = Box<long double>;

// 逐角点相等比较。
template<typename T>
[[nodiscard]] constexpr bool operator==(const Box<T>& lhs, const Box<T>& rhs) noexcept
{
    return (lhs.min == rhs.min) && (lhs.max == rhs.max);
}

// 逐角点不等比较。
template<typename T>
[[nodiscard]] constexpr bool operator!=(const Box<T>& lhs, const Box<T>& rhs) noexcept
{
    return (lhs.min != rhs.min) || (lhs.max != rhs.max);
}

// 字典序小于（先比 min，再比 max），用于容器排序。
template<typename T>
[[nodiscard]] constexpr bool operator<(const Box<T>& lhs, const Box<T>& rhs) noexcept
{
    if (lhs.min < rhs.min) return true;
    if (rhs.min < lhs.min) return false;
    return lhs.max < rhs.max;
}

} // namespace asg
