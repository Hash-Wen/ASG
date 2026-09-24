// backend 域内部私有头：强类型声明 Diligent 渲染资源交接。
//
// 仅供 src/backend/ 内的实现文件 include，不对外暴露（不进 include/asg/）。
// 用途：RenderEngine（持有 DG 设备/上下文/交换链）与 RecordTraversal（持有
// PSO/缓冲/纹理）之间传递强类型 DG 指针，避免公共头泄漏 Diligent 类型，同时
// 杜绝此前用裸 void* 强转的类型不安全问题。
//
// 本头只 include Diligent 的接口头（header-only 前向类型），不引入实现。

#pragma once

#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/PipelineState.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/SwapChain.h"
#include "Graphics/GraphicsEngine/interface/TextureView.h"

namespace asg
{

namespace backend
{

// 渲染目标格式（PSO 的 RTVFormats/DSVFormat 来源）：窗口模式取交换链 desc，
// 离屏模式取离屏纹理格式。F.1（对拍基建）起 PSO 不再直接依赖 ISwapChain，
// 见 docs/planning/roadmap_v4.md §3 MD7。
struct RenderTargetDesc
{
    Diligent::TEXTURE_FORMAT color_format = Diligent::TEX_FORMAT_UNKNOWN;
    Diligent::TEXTURE_FORMAT depth_format = Diligent::TEX_FORMAT_UNKNOWN;
};

// 一帧的渲染目标（视图 + 尺寸）：窗口 = 交换链当前 back buffer；离屏 = 离屏纹理。
// 由本结构传递、不持有所有权（生命周期归 RenderEngine / 交换链）。
struct RenderTarget
{
    Diligent::ITextureView* rtv = nullptr;
    Diligent::ITextureView* dsv = nullptr;
    Diligent::Uint32 width = 0;
    Diligent::Uint32 height = 0;
};

} // namespace backend

// backend 域内部统一的 DG 资源句柄集合：由 RenderEngine 创建，交付给
// RecordTraversal 用于建 PSO/缓冲/纹理并执行绘制。均以观察裸指针持有
// （生命周期归 RenderEngine），本结构只做传递、不接管所有权。
struct DgContext
{
    Diligent::IRenderDevice* device = nullptr;
    Diligent::IDeviceContext* context = nullptr;
    Diligent::ISwapChain* swap_chain = nullptr;
    // Present 的 SyncInterval：1 = 等垂直同步（锁帧），0 = 立即呈现。由 vsync 决定。
    Diligent::Uint32 sync_interval = 1;

    // 后端显示名（"D3D11"/"D3D12"/"OpenGL"/"Vulkan"）：供 bench/日志等输出区分来源
    //（多窗口同进程共享 stdout 时，[record-bench] 需按后端标识归属）。
    const char* backend_name = "unknown";

    // E.1c：worker 并行录制用的 deferred contexts（仅 VK/D3D12/D3D11，由 RenderEngine
    // 持有并传入观察指针数组；生命周期归 RenderEngine）。OpenGL 为 null/0。
    Diligent::IDeviceContext* const* worker_contexts = nullptr;
    Diligent::Uint32 num_worker_contexts = 0;

    // 渲染目标格式（PSO 创建用）：窗口 / 离屏两模式都由 RenderEngine 计算后传入。
    backend::RenderTargetDesc target_desc;

    // F.1 离屏渲染：offscreen = true 时 RecordTraversal 渲染到 offscreen_target 且不
    // Present（读回由 RenderEngine::render_to_image 负责）；窗口模式（默认 false）下
    // 目标由 swap_chain 每帧现取（resize 后自动跟随，无需更新本结构）。
    bool offscreen = false;
    backend::RenderTarget offscreen_target;

    // v4 F.2 分叉判定依据：是否「不按 draw 重放 per-draw 状态」的 DG GL 后端（legacy 模拟）。
    // true → attribute 折入路径（GlCompatPath）；false → 现代 per-draw uniform 槽（ModernPath）。
    // 由 RenderEngine 在装配 DgContext 时设置（见 create_render_path，唯一分叉点）。
    bool legacy_gl = false;
};

} // namespace asg
