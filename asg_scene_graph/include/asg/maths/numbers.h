#pragma once

// ---------------------------------------------------------------------------
// Numbers<T>
//
// 数值常量工具，参考 VulkanSceneGraph 的 vsg::numbers 迁移（原版 MIT License）。
// 以模板形式集中提供常用标量常量，避免业务代码散落魔法数字，并保证返回类型
// 与模板参数 T 一致（如 Numbers<float>::PI() 返回 float）。
//
// 命名说明：结构体命名为 Numbers（PascalCase），遵循 asg 命名规范（vsg 原版
// 为小写 numbers）。PI() 保留大写，符合数学常量 π 的通用惯例。
// ---------------------------------------------------------------------------

#include <limits>

namespace asg
{

template<typename T>
struct Numbers
{
    // 零值 / 常用小数常量。
    static constexpr T zero() { return static_cast<T>(0.0); }
    static constexpr T half() { return static_cast<T>(0.5); }
    static constexpr T one() { return static_cast<T>(1.0); }
    static constexpr T two() { return static_cast<T>(2.0); }
    static constexpr T three() { return static_cast<T>(3.0); }

    // 负一，常用于反向 / 取反运算。
    static constexpr T minus_one() { return static_cast<T>(-1.0); }

    // 机器精度（最小可分辨增量），用于浮点比较的容差判断。
    static constexpr T epsilon() { return std::numeric_limits<T>::epsilon(); }

    // 圆周率 π。
    static constexpr T PI() { return static_cast<T>(3.14159265358979323846); }

    // 角度 ↔ 弧度换算系数。
    static constexpr T degrees_to_radians() { return PI() / static_cast<T>(180.0); }
    static constexpr T radians_to_degrees() { return static_cast<T>(180.0) / PI(); }
};

} // namespace asg
