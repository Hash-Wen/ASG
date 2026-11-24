#pragma once

// ---------------------------------------------------------------------------
// ShadowMap（v7 阴影 `S2b`）—— **有向光单级**阴影图的资源壳。
//
// 形态（"成熟稳定路线"）：
//   · 可采样深度靶：`D32_FLOAT` + `BIND_DEPTH_STENCIL | BIND_SHADER_RESOURCE`（探针 P1 已证四端可用）；
//   · depth-only PSO：`NumRenderTargets = 0`（探针 P1 已证）；
//   · **逐物体 MVP 列表**：CPU 端预算 `light_view_proj × world`，每项一个 `mat4`（64B），
//     VS 只做一次 `mul`。**不复用**主路径的 `DrawItem` 槽 —— 两套 SRB 对同一块缓冲的
//     `SetBufferRange` 策略会互相干扰（实测触发 DG 的 range/dynamic-offset 断言）。
//
// 生命周期：`ModernPath::create()` 按 `RenderSettings::shadow_map_size` 建一次；
// 档位 0（默认）⇒ 不建 ⇒ 既有场景零扰动（构造性）。
// ---------------------------------------------------------------------------

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/PipelineState.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/ShaderResourceBinding.h"
#include "Graphics/GraphicsEngine/interface/Texture.h"
#include "Graphics/GraphicsEngine/interface/TextureView.h"

#include <cstdint>
#include <vector>

namespace asg
{
namespace backend
{

// 每个物体一个 `mat4`（列主序），但**按 256 字节步长排布**：
// 常量缓冲的逐 draw 偏移要求 **256 字节对齐**（`ConstantBufferOffsetAlignment`，
// D3D12 / WebGPU 的硬要求；`SetBufferOffset(64)` 会直接断言）。
// 代价 = 每个 draw 多 192B 常量内存（可忽略）。
inline constexpr std::uint32_t k_shadow_mvp_bytes = 256u;

class ShadowMap
{
public:
    // 建靶 + PSO + MVP 缓冲。`size == 0` ⇒ 直接返回 false（= 关闭档）。
    bool initialize(Diligent::IRenderDevice* device, std::uint32_t size);

    [[nodiscard]] bool valid() const noexcept { return texture_ != nullptr && pso_ != nullptr; }
    [[nodiscard]] std::uint32_t size() const noexcept { return size_; }

    [[nodiscard]] Diligent::ITextureView* dsv() const noexcept { return dsv_; }
    [[nodiscard]] Diligent::ITextureView* srv() const noexcept { return srv_; }
    [[nodiscard]] Diligent::IPipelineState* pso() const noexcept { return pso_.RawPtr(); }
    [[nodiscard]] Diligent::IShaderResourceBinding* srb() const noexcept { return srb_.RawPtr(); }
    // **每个 draw item 一块独立常量缓冲**（64B）。为什么不用"大缓冲 + 逐 draw 偏移"：
    // 实测 DG 的动态偏移在本路径上不按预期生效（第一个 draw 会沿用到上一帧最后一个偏移
    // ⇒ 地板拿到立方体的矩阵 ⇒ 地板整片假阴影），改用"每项一块 buffer + `Set()`"后行为确定。
    [[nodiscard]] Diligent::IBuffer* object_mvp(std::size_t index) const noexcept
    {
        return index < mvp_buffers_.size() ? mvp_buffers_[index].RawPtr() : nullptr;
    }
    // 第 i 个物体的 MVP 在缓冲里的字节偏移（配合 `SetBufferOffset` 使用）。
    // **每项一个 SRB**：ObjectMvp 在建 SRB 时就绑好，逐 draw 只切 SRB —— 不依赖`Set()/`SetBufferOffset() 的逐 draw 改写（实测那条路会残留上一帧的绑定）。
    [[nodiscard]] Diligent::IShaderResourceBinding* srb_at(std::size_t index) const noexcept
    {
        return index < item_srbs_.size() ? item_srbs_[index].RawPtr() : nullptr;
    }

    [[nodiscard]] static std::uint32_t object_mvp_offset(std::uint32_t index) noexcept
    {
        return index * k_shadow_mvp_bytes;
    }

    // 读回深度图（调试/判据用）：`out` 为 `size*size` 个深度值（D32）。
    // 走 staging 纹理 + `CopyTexture`，会 `WaitForIdle` ⇒ **仅调试路径调用**。
    bool read_depth(Diligent::IDeviceContext* context, std::vector<float>& out);

    // 主 pass 采样用的帧级资源（v7 S3）：光视图投影 + 阴影参数 + 比较采样器。
    // ⚠️ **两块独立缓冲**（矩阵 64B / 参数 16B），不用"一块缓冲 + 区间"：
    // 常量缓冲的绑定偏移要求 **256 字节对齐**（`ConstantBufferOffsetAlignment`），
    // `SetBufferRange(buf, 64, 16)` 会触发 `VerifyConstantBufferBinding` 断言（实测）。
    // 两块各自的偏移恒为 0 ⇒ 四端一致。
    [[nodiscard]] Diligent::IBuffer* matrix_params() const noexcept
    {
        return matrix_buffer_.RawPtr();
    }
    [[nodiscard]] Diligent::IBuffer* frame_params() const noexcept { return params_buffer_.RawPtr(); }
    [[nodiscard]] Diligent::ISampler* comparison_sampler() const noexcept { return cmp_sampler_.RawPtr(); }

    // **普通（非比较）采样器**：只给 GL 用 —— GL 的 `SampleCmp` 路径实测"比较结果与 ref 无关"
    //（k 扫描：阴影区三个不同 ref 得到同一个常数），因此 GL 改为 `SampleLevel` 读深度后**手写比较**。
    [[nodiscard]] Diligent::ISampler* point_sampler() const noexcept
    {
        return point_sampler_.RawPtr();
    }

    // `world_extent` = 正交视锥的世界宽度（2×半径）：PS 用它把**纹素尺寸**换算成世界单位，
    // 从而给出"按纹素缩放的法线偏移"（纯常量 bias 在掠射角压不住自阴影）。
    void update_frame_params(Diligent::IDeviceContext* context, const float* light_view_proj,
                             float world_extent);

    // 把阴影图**显式**转到 `SHADER_RESOURCE`（主 pass 采样前调用）。
    // 为什么必须显式：这张纹理同时是 DSV 与 SRV，若依赖"Commit 时自动转换"，
    // 实测在 Vulkan 上 `Load()/SampleLevel()` 都读到 **0**（CPU 读回却有内容）——
    // 典型的"资源状态不对"表现。
    void transition_to_readable(Diligent::IDeviceContext* context);

    // 上传本帧的逐物体 MVP（`count` 个 `mat4`，列主序）。容量不足时自动扩容。
    void update_object_mvp(Diligent::IDeviceContext* context, const float* mvps,
                           std::uint32_t count);

private:
    std::uint32_t size_ = 0;
    Diligent::RefCntAutoPtr<Diligent::ITexture> texture_;
    Diligent::ITextureView* dsv_ = nullptr; // 由 texture_ 持有
    Diligent::ITextureView* srv_ = nullptr;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_;
    std::vector<Diligent::RefCntAutoPtr<Diligent::IBuffer>> mvp_buffers_; // 每 draw item 一块（64B）
    std::vector<Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>> item_srbs_; // 与 mvp_buffers_ 一一对应
    Diligent::RefCntAutoPtr<Diligent::IBuffer> matrix_buffer_; // 64B：光视图投影
    Diligent::RefCntAutoPtr<Diligent::IBuffer> params_buffer_; // 16B：texel / bias / enabled / debug
    Diligent::RefCntAutoPtr<Diligent::ISampler> cmp_sampler_;
    Diligent::RefCntAutoPtr<Diligent::ISampler> point_sampler_; // GL 手写比较用（点采样，深度格式不支持线性）
    Diligent::IRenderDevice* mvp_buffer_device_ = nullptr; // 扩容时重建用（非所有权）
    std::uint32_t capacity_ = 0;
};

} // namespace backend
} // namespace asg
