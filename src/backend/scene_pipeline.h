#pragma once

// backend 私有组件：统一纹理管线的 shader/PSO/SRB/MVP 缓冲与默认采样器。
//
// 职责（roadmap_v3 E.1.5 pipeline_state 拆分；E.2 shader 资源外置的挂载点）：
//   - 创建 PSO（单一 HLSL 源，全后端一致）+ DYNAMIC MVP 缓冲 + immutable 线性采样器；
//   - 持有单 SRB：E.2 之后 SRB 的 g_tex 绑 texture array SRV、SceneAttribs 绑 mvp_buffer，
//     由 record() 在 TextureBank::rebuild 成功后调 bind_texture() 重建。
//
// 与 TextureBank 解耦：本组件不认识纹理资源本身，只接收"当前 array 的 SRV"做绑定。
// 与 GeometryCache 解耦：顶点打包在 GeometryCache（共享 vertex_layout.h 常量）。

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
    ScenePipeline(Diligent::IRenderDevice* device, Diligent::ISwapChain* swap_chain);
    ~ScenePipeline();
    ScenePipeline(const ScenePipeline&) = delete;
    ScenePipeline& operator=(const ScenePipeline&) = delete;

    // 惰性建 PSO + MVP 缓冲（幂等；中途失败释放全部关键资源以便重试）。
    bool create();

    // texture array 就绪后绑定单 SRB（array SRV + MVP buffer），重建旧 SRB。
    bool bind_texture(Diligent::ITextureView* array_srv);

    Diligent::IPipelineState* pso() const noexcept { return pso_; }
    Diligent::IShaderResourceBinding* srb() const noexcept { return srb_; }
    Diligent::IBuffer* mvp_buffer() const noexcept { return mvp_buffer_; }

private:
    Diligent::IRenderDevice* device_ = nullptr;
    Diligent::ISwapChain* swap_chain_ = nullptr;

    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb_;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> mvp_buffer_;
};

} // namespace backend
} // namespace pls
