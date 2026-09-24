#pragma once

// ---------------------------------------------------------------------------
// 颜色工具函数，参考 VulkanSceneGraph 的 vsg/maths/color.h 迁移（原版 MIT
// License）。提供：
//   - color_cast<T>(r,g,b,a)：把 RGBA 分量（0~1 浮点）转换为各种颜色类型
//     （float/vec2/vec3/vec4/ubvec4，其中 ubvec4 自动放大到 0~255）。
//   - 四个常用常量颜色生成函数：transparent_black/opaque_black/transparent_white/
//     opaque_white。
//
// 依赖：asg/maths/vec4.h（vec2/vec3/vec4/ubvec4 均由它传递包含）。
// 不依赖任何图形 API。
//
// 注：
//   1. 原版 color_cast<T>(VkBorderColor) 重载是 Vulkan 胶水（把 VkBorderColor
//      枚举映射到常量颜色），已删除；将来 render 层按 Diligent 的边框色枚举
//      自行调用这 4 个常量函数即可。
//   2. 原版 opaque_white() 返回 {0,0,1,1}（蓝色）属笔误，此处修正为 {1,1,1,1}。
//   3. 原版用 return {r,g,b,a} 聚合初始化，asg 的 Vec4<T> 带用户定义构造，
//      故改为显式返回 Vec4<T>(...)。
// ---------------------------------------------------------------------------

#include <asg/maths/vec4.h>

namespace asg
{

// 把 RGBA 分量（0~1 浮点）转换为目标颜色类型 T（主模板，供具四分量构造的类型使用）。
template<typename T>
constexpr T color_cast(float r, float g, float b, float a) noexcept
{
    return T{r, g, b, a};
}

// 特化：仅返回红色分量（标量）。
template<>
constexpr float color_cast<float>(float r, float, float, float) noexcept
{
    return r;
}

// 特化：返回二维颜色（r/g）。
template<>
constexpr Vec2<float> color_cast<Vec2<float>>(float r, float g, float, float) noexcept
{
    return Vec2<float>(r, g);
}

// 特化：返回三维颜色（r/g/b）。
template<>
constexpr Vec3<float> color_cast<Vec3<float>>(float r, float g, float b, float) noexcept
{
    return Vec3<float>(r, g, b);
}

// 特化：返回四维颜色（r/g/b/a）。
template<>
constexpr Vec4<float> color_cast<Vec4<float>>(float r, float g, float b, float a) noexcept
{
    return Vec4<float>(r, g, b, a);
}

// 特化：返回 8 位无符号四维颜色（分量放大到 0~255）。
template<>
constexpr Vec4<uint8_t> color_cast<Vec4<uint8_t>>(float r, float g, float b, float a) noexcept
{
    return Vec4<uint8_t>(static_cast<uint8_t>(r * 255.0f), static_cast<uint8_t>(g * 255.0f),
                         static_cast<uint8_t>(b * 255.0f), static_cast<uint8_t>(a * 255.0f));
}

// 透明黑（alpha=0）。
template<typename T>
constexpr T transparent_black() noexcept
{
    return color_cast<T>(0.0f, 0.0f, 0.0f, 0.0f);
}

// 不透明黑（alpha=1）。
template<typename T>
constexpr T opaque_black() noexcept
{
    return color_cast<T>(0.0f, 0.0f, 0.0f, 1.0f);
}

// 透明白（alpha=0）。
template<typename T>
constexpr T transparent_white() noexcept
{
    return color_cast<T>(1.0f, 1.0f, 1.0f, 0.0f);
}

// 不透明白（alpha=1）。
template<typename T>
constexpr T opaque_white() noexcept
{
    return color_cast<T>(1.0f, 1.0f, 1.0f, 1.0f);
}

} // namespace asg
