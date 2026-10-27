#pragma once


// ---------------------------------------------------------------------------
// 色调映射（v7 `V7.10`）—— **纯函数**，无设备依赖、可单测。
//
// 为什么需要：光照结果（线性 HDR）此前**直接写进 8-bit sRGB 靶**（`RGBA8_UNORM_SRGB`），
// 超过 1.0 的部分被硬裁剪 ⇒ 高光无滚降、中间调压平、暗部发闷
//（`docs/decisions/backlog.md` 2026-10-22 有实测记录：哑光红布被渲成接近黑褐色）。
//
// 本头只负责"线性值 → 线性值"这一步；**sRGB 编码仍由靶格式的硬件完成**
//（我们的颜色靶是 `TEX_FORMAT_RGBA8_UNORM_SRGB`，PS 输出线性值最省事且四端一致）。
//
// 两个算子：
//   · ACES 拟合（Narkowicz 2015）—— 工程界最常用的近似，单调、白点平滑收敛；
//   · Reinhard 扩展（`x(1+x/w²)/(1+x)`）—— 可用白点参数控制"多亮算纯白"，便于判据。
// `None` **必须逐位原样返回**（关闭档零扰动的构造性保证）。
//
// ⚠️ shader 侧（`record.hlsl`）有**同式**实现，两边必须逐式一致：
//     改这里就得改那里，否则 CPU 单测与画面会静默分叉。
// ---------------------------------------------------------------------------

#include <asg/maths/vec3.h>

#include <algorithm>
#include <cmath>

namespace asg
{
namespace render
{

// 算子编号与 shader 的 `g_tonemap.x` 一一对应（0/1/2），**不得重排**。
enum class ToneMapOperator : int
{
    None = 0,
    Aces = 1,
    Reinhard = 2,
};

struct ToneMapSettings
{
    ToneMapOperator op = ToneMapOperator::None;
    // 曝光：线性乘子（`exposure = 1.0` 时不改变输入 ⇒ 关闭档可逐位保持）。
    float exposure = 1.0f;
    // 白点：仅 Reinhard 使用。`tone_map(white)` 收敛到 1.0（超出部分压平）。
    float white_point = 3.0f;
};

// ACES 电影级色调映射的**拟合近似**（Krzysztof Narkowicz 2015）。
// 输入线性 HDR，输出 [0,1)：单调递增、无硬裁剪；x=0 ⇒ 0。
inline vec3 tonemap_aces(const vec3& x) noexcept
{
    constexpr float a = 2.51f;
    constexpr float b = 0.03f;
    constexpr float c = 2.43f;
    constexpr float d = 0.59f;
    constexpr float e = 0.14f;
    const auto curve = [](float v) {
        const float num = v * (a * v + b);
        const float den = v * (c * v + d) + e;
        return (den > 0.0f) ? (num / den) : 0.0f;
    };
    return vec3{std::clamp(curve(x.x), 0.0f, 1.0f), std::clamp(curve(x.y), 0.0f, 1.0f),
                std::clamp(curve(x.z), 0.0f, 1.0f)};
}

// Reinhard 扩展式：`x * (1 + x/w²) / (1 + x)`。
// `white_point` 越大 ⇒ 越晚饱和（越接近线性）。
// ⚠️ 注意两个端点语义（别按直觉猜，见 `tests/render/tonemap_test.cpp`）：
//   · `w = 1`  ⇒ **恒等**（`x(1+x)/(1+x) = x`，等价于关闭）；
//   · `w → ∞`  ⇒ 经典 Reinhard `x/(1+x)`。
// 我们默认 `w = 3`（DG `GLTFViewer` 的 white point 也是 3.0）。
inline vec3 tonemap_reinhard(const vec3& x, float white_point) noexcept
{
    const float w = (white_point > 1e-4f) ? white_point : 1e-4f;
    const float inv_w2 = 1.0f / (w * w);
    const auto curve = [inv_w2](float v) {
        const float num = v * (1.0f + v * inv_w2);
        const float den = 1.0f + v;
        return (den > 0.0f) ? (num / den) : 0.0f;
    };
    return vec3{std::clamp(curve(x.x), 0.0f, 1.0f), std::clamp(curve(x.y), 0.0f, 1.0f),
                std::clamp(curve(x.z), 0.0f, 1.0f)};
}

// 统一入口：先曝光、再曲线。
// ⚠️ `op == None` 时**必须逐位返回输入**（不做任何算术）——
// 这是"默认档零扰动"的构造性保证（同 `asg_shadow_factor` 关闭档恒返回 1.0 的手法）。
inline vec3 tone_map(const vec3& linear, const ToneMapSettings& settings) noexcept
{
    if (settings.op == ToneMapOperator::None)
    {
        return linear;
    }
    const vec3 exposed = linear * settings.exposure;
    if (settings.op == ToneMapOperator::Aces)
    {
        return tonemap_aces(exposed);
    }
    return tonemap_reinhard(exposed, settings.white_point);
}

} // namespace render
} // namespace asg
