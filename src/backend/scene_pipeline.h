#pragma once

// backend 私有组件：统一纹理管线的 shader/PSO/SRB/MVP 缓冲与默认采样器。
//
// 职责（roadmap_v3 E.1.5 pipeline_state 拆分；E.2 shader 资源外置的挂载点）：
//   - 创建 PSO（单一 HLSL 源，全后端一致）+ DYNAMIC MVP 缓冲 + immutable 线性采样器；
//   - 持有多 SRB（E3-s-a）：并行录制下每 worker（含单线程路径）各持一个独立 SRB，
//     避免共享 SRB 变量被多线程改写（为 per-draw SetBufferRange/Offset 铺路）。各 SRB
//     都绑同一 array SRV 与 MVP buffer（只读共享），由 record() 在 TextureBank::rebuild
//     成功后调 bind_texture() 一并重建。
//
// 与 TextureBank 解耦：本组件不认识纹理资源本身，只接收"当前 array 的 SRV"做绑定。
// 与 GeometryCache 解耦：顶点打包在 GeometryCache（共享 vertex_layout.h 常量）。

#include <vector>

#include "Common/interface/RefCntAutoPtr.hpp"

namespace Diligent
{
struct IBuffer;
struct IPipelineState;
struct IRenderDevice;
struct IShaderResourceBinding;
struct ISwapChain;
struct ITextureView;
} // namespace Diligent

namespace pls
{
namespace backend
{

class ScenePipeline
{
public:
    // device / swap_chain：DG 观察指针（生命周期归 RenderEngine）。swap_chain 用于取
    // 交换链颜色/深度格式建 PSO，需在惰性 create() 时已可用。
    // num_srbs：需创建的 SRB 数（1 + worker 数；单线程只用索引 0）。
    ScenePipeline(Diligent::IRenderDevice* device, Diligent::ISwapChain* swap_chain,
                  size_t num_srbs = 1);
    ~ScenePipeline();
    ScenePipeline(const ScenePipeline&) = delete;
    ScenePipeline& operator=(const ScenePipeline&) = delete;

    // 惰性建 PSO + MVP 缓冲（幂等；中途失败释放全部关键资源以便重试）。
    bool create();

    // texture array 就绪后为全部 SRB 重建绑定（array SRV + MVP buffer）。
    bool bind_texture(Diligent::ITextureView* array_srv);

    Diligent::IPipelineState* pso() const noexcept { return pso_; }
    // 指定索引的 SRB（越界返回 nullptr；no-arg 重载取索引 0 = 单线程路径）。
    Diligent::IShaderResourceBinding* srb(size_t index) const noexcept;
    Diligent::IShaderResourceBinding* srb() const noexcept { return srb(0); }
    Diligent::IBuffer* mvp_buffer() const noexcept { return mvp_buffer_; }
    // E.4 灯光参数 uniform（DYNAMIC，每帧每录制 ctx Map 一次；帧粒度，GL 安全）。
    Diligent::IBuffer* light_buffer() const noexcept { return light_buffer_; }
    size_t srb_count() const noexcept { return srbs_.size(); }

private:
    Diligent::IRenderDevice* device_ = nullptr;
    Diligent::ISwapChain* swap_chain_ = nullptr;
    size_t num_srbs_ = 1;

    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_;
    // 每录制路径一个 SRB（索引 0 = 单线程/immediate；其余对应 worker deferred）。
    std::vector<Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>> srbs_;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> mvp_buffer_;
    // E.4 灯光参数 uniform（cbuffer LightParams，20 floats = 80B）。
    Diligent::RefCntAutoPtr<Diligent::IBuffer> light_buffer_;
};

} // namespace backend
} // namespace pls
