#pragma once

// ---------------------------------------------------------------------------
// 纹理坐标寻址相关的数值工具，参考 VulkanSceneGraph 的 vsg::clamp 迁移
// （原版 MIT License）。
//
// 这里仅保留与图形 API 无关的纯数学函数（clamp_to_edge / repeat /
// mirror_repeat），用于把纹理坐标 uv 规约到 [0,1] 区间。原版中接收
// VkSamplerAddressMode 枚举的重载函数 clamp(mode, coord) 被移除——它只是
// 把 Vulkan 枚举 switch 到下面三个函数的"胶水"，而 maths 层约定不依赖任何
// 图形 API。将来 render 层需要按采样寻址模式处理坐标时，再以 Diligent 的
// 寻址模式枚举（TEXTURE_ADDRESS_MODE）重新实现该映射。
// ---------------------------------------------------------------------------

#include <cmath>

namespace pls
{

// 将值钳制到 [0,1] 区间，对应 Vulkan 的 CLAMP_TO_EDGE 采样寻址模式。
template<typename T>
constexpr T clamp_to_edge(T value)
{
    return value <= T(0.0) ? T(0.0) : value >= T(1.0) ? T(1.0) : value;
}

// 将值平铺重复到 [0,1) 区间，对应 Vulkan 的 REPEAT 采样寻址模式。
// 处理方式：取小数部分；边界处（结果恰为 0）按符号回退到 0 或 1。
template<typename T>
constexpr T repeat(T value)
{
    T result = value - std::floor(value);
    if (result != T(0.0)) return result;
    return (value > T(0.0)) ? T(1.0) : T(0.0);
}

// 将值镜像反射到 [0,1] 区间，对应 Vulkan 的 MIRRORED_REPEAT 采样寻址模式。
// 处理方式：按 0.5 周期取小数后，以 1.0 为中心做折叠反射。
template<typename T>
constexpr T mirror_repeat(T value)
{
    T half_value = (std::abs(value) * T(0.5));
    T v_fract = half_value - std::floor(half_value);
    return T(1.0) - std::abs(T(1.0) - v_fract * T(2.0));
}

} // namespace pls
