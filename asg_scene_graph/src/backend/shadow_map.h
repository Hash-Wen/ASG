#pragma once

// ---------------------------------------------------------------------------
// ShadowMap（v7 阴影 `S2a`）—— **有向光单级**阴影图的资源壳。
//
// 本步只做"资源与 PSO 就绪"，**不插渲染趟**（那是 `S2b`）：
//   · 可采样深度靶：`D32_FLOAT` + `BIND_DEPTH_STENCIL | BIND_SHADER_RESOURCE`
//     （四端可用性已由 `asg_verification/shadow_probe` 的 P1 实测）；
//   · depth-only PSO：`NumRenderTargets = 0`（P1 实测），VS 用光视图矩阵变换，PS 空输出；
//   · 光视图矩阵的 cbuffer：单独一块（T1 契约要求"加新数据另开 cbuffer"，
//     见 `shader_contract.h` / `decisions.md D82`）。
//
// 生命周期：由 `ModernPath` 在**初始化期**按 `RenderSettings::shadow_map_size` 建一次；
// 档位为 0（默认）⇒ 整个对象不建 ⇒ 既有场景零扰动是构造性的。
// ---------------------------------------------------------------------------

#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/PipelineState.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/Texture.h"
#include "Graphics/GraphicsEngine/interface/TextureView.h"
#include "Common/interface/RefCntAutoPtr.hpp"

#include <cstdint>

namespace asg
{
namespace backend
{

// 光视图 + 光投影后的 VP，以及深度比较用的两条参数。
// 布局：4x4 矩阵（64B）+ bias 两个 float + 留白 ⇒ 与 HLSL 的 cbuffer 严格对齐。
struct ShadowParams
{
    float light_view_proj[16] = {}; // 列主序：光空间 → 裁剪空间
    float depth_bias = 0.0015f;     // 深度偏移（避免 shadow acne；`S3` 会做敏感性扫描）
    float normal_bias = 1.5f;       // 法线方向偏移（单位 ≈ 阴影图纹素）
    float pad[2] = {};
};

class ShadowMap
{
public:
    // 建靶 + PSO。`size == 0` ⇒ 直接返回 false（= 关闭档，不建任何资源）。
    bool initialize(Diligent::IRenderDevice* device, std::uint32_t size);

    [[nodiscard]] bool valid() const noexcept { return texture_ != nullptr && pso_ != nullptr; }
    [[nodiscard]] std::uint32_t size() const noexcept { return size_; }

    [[nodiscard]] Diligent::ITextureView* dsv() const noexcept { return dsv_; }
    [[nodiscard]] Diligent::ITextureView* srv() const noexcept { return srv_; }
    [[nodiscard]] Diligent::IPipelineState* pso() const noexcept { return pso_.RawPtr(); }
    [[nodiscard]] Diligent::IBuffer* params() const noexcept { return params_.RawPtr(); }
    // 逐 draw 录制用：SRB 上已绑好 `ShadowParams`；调用方再用主路径的
    // `set_draw_item_offset(srb, path, block, slot)` 把 `DrawItem` 指到该项的槽。
    [[nodiscard]] Diligent::IShaderResourceBinding* srb() const noexcept { return srb_.RawPtr(); }

    // 每帧上传光视图矩阵（`S2b` 调用；本步只提供入口）。
    void update_params(Diligent::IDeviceContext* context, const ShadowParams& params);

private:
    std::uint32_t size_ = 0;
    Diligent::RefCntAutoPtr<Diligent::ITexture> texture_;
    Diligent::ITextureView* dsv_ = nullptr; // 由 texture_ 持有，不单独 Release
    Diligent::ITextureView* srv_ = nullptr;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> params_;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_;
};

} // namespace backend
} // namespace asg
