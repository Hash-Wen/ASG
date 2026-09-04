// backend 域内部私有头：强类型声明 Diligent 渲染资源交接。
//
// 仅供 src/backend/ 内的实现文件 include，不对外暴露（不进 include/pls/）。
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

namespace pls
{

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

    // 后端是否为 OpenGL：GL 端走原生 GLSL 着色器源（显式 layout(location=...)），绕开
    // DG 的 HLSL→GLSL attribute 语义映射 bug（多 attribute 场景 GL 端把 position 当作
    // uv 采样，导致 model_viewer -m gl 贴图被压成竖条纹）。其他后端继续用 HLSL 源。
    bool is_gl = false;
};

} // namespace pls
