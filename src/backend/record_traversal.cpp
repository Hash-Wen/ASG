// RecordTraversal 实现（v4 F.2 起为薄编排器）：
//
//   解析渲染目标 + 收集绘制项 + 打包帧粒度 MVP/灯参 → 交给 RenderPath（提交策略）执行。
//
// 「每 draw 可变状态如何送达 shader」的分叉只在 create_render_path（工厂）判定一处；
// 本文件不含任何 if (backend == GL) 分支（roadmap_v4 §3 MD1）。

#include <pls/backend/record_traversal.h>

#include <pls/app/camera.h>
#include <pls/app/view.h>
#include <pls/maths/mat4.h>

#include "dg_context.h"
#include "light_array.h"
#include "light_params.h"
#include "render_path.h"
#include "scene_collect.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/SwapChain.h"

#include <memory>
#include <vector>

namespace pls
{

namespace
{
using namespace Diligent;
} // namespace

struct RecordTraversal::Impl
{
    // DG 设备/上下文/交换链：生命周期归 RenderEngine（经 DgContext 传入，观察不持有），
    // 用裸指针避免与 RenderEngine 的 RefCntAutoPtr double-free。
    IRenderDevice* device = nullptr;
    IDeviceContext* context = nullptr;
    ISwapChain* swap_chain = nullptr;

    // F.1 离屏渲染：offscreen = true 时目标是固定离屏纹理，且不做 Present。
    bool offscreen = false;
    backend::RenderTarget offscreen_target{};

    // 渲染路径（提交策略；构造期创建对象，资源在首个带 view 的帧惰性创建）。
    std::unique_ptr<backend::RenderPath> path;

    // 解析本帧渲染目标：窗口模式每帧现取交换链 back buffer（resize 后自动跟随尺寸）；
    // 离屏模式返回固定离屏目标。
    backend::RenderTarget resolve_target() const
    {
        if (offscreen)
        {
            return offscreen_target;
        }
        backend::RenderTarget target;
        if (swap_chain != nullptr)
        {
            target.rtv = swap_chain->GetCurrentBackBufferRTV();
            target.dsv = swap_chain->GetDepthBufferDSV();
            const auto& desc = swap_chain->GetDesc();
            target.width = desc.Width;
            target.height = desc.Height;
        }
        return target;
    }
};

RecordTraversal::RecordTraversal(const DgContext& dg_context) : impl_(std::make_unique<Impl>())
{
    // 从 DgContext 取 DG 观察裸指针（生命周期归 RenderEngine，见 Impl 注释）。
    impl_->device = dg_context.device;
    impl_->context = dg_context.context;
    impl_->swap_chain = dg_context.swap_chain;
    impl_->offscreen = dg_context.offscreen;
    impl_->offscreen_target = dg_context.offscreen_target;

    // 创建渲染路径（唯一分叉判定点）：此时 dg_context 的 worker 观察指针仍有效，路径内部
    // addref 保存（RenderEngine 的 raw 数组是栈 buffer，本构造返回后即失效，见
    // RenderEngine::create_traversal 注释）。路径资源在首个带 view 的帧惰性创建。
    impl_->path = backend::create_render_path(dg_context);
}

RecordTraversal::~RecordTraversal()
{
    // [bench] 退出前补打未满阈值的均值：短跑（< 30 帧）关闭窗口也能留下基线。
    if (impl_ && impl_->path)
    {
        impl_->path->report_bench();
    }
}

UserShaderState RecordTraversal::user_shader_state(const std::string& shader_file) const
{
    // 路径在构造期即创建（见构造实现），但为空时仍按"从未请求"处理，避免空指针。
    return impl_->path ? impl_->path->user_shader_state(shader_file) : UserShaderState::NotRequested;
}

void RecordTraversal::resize(int width, int height)
{
    // 离屏模式目标尺寸固定（由 initialize_offscreen 指定），无交换链可 resize。
    if (impl_->swap_chain && !impl_->offscreen)
    {
        impl_->swap_chain->Resize(static_cast<Uint32>(width), static_cast<Uint32>(height));
    }
}

bool RecordTraversal::record(const ref_ptr<View>& view)
{
    if (!impl_->device || !impl_->context || !impl_->path)
    {
        return false;
    }
    // 窗口模式必须有交换链；离屏模式（F.1）由 DgContext::offscreen_target 提供目标。
    if (!impl_->offscreen && !impl_->swap_chain)
    {
        return false;
    }

    // 空 view（无场景）直接返回：不初始化资源、不清屏、不 Flush。
    // 修复（2026-09）：空帧内的资源初始化 + SetPipelineState + Flush 在 GL 后端会破坏状态，
    // 导致后续 Draw 命令提交但像素不上屏；故空 view 一律不做任何 GL 动作，惰性初始化推迟
    // 到首个带 view 的帧。
    if (!view)
    {
        return false;
    }

    backend::FrameInput input;
    input.context = impl_->context;
    input.target = impl_->resolve_target();
    if (input.target.rtv == nullptr)
    {
        return false;
    }

    // 帧粒度 MVP（列主序 projection × view；缺 camera 时为单位阵，仅清屏）与灯参
    //（双轨共用的共享打包，见 light_params.h）。
    if (view->camera())
    {
        const auto& camera = view->camera();
        input.view_proj = camera->projection_matrix() * camera->view_transform();
    }
    // 灯光收集（v5 G2 收尾：`Light` 是场景图节点）→ 灯连同其**世界变换**一起取出，
    // 再打包成帧粒度 uniform（单灯参 + 多灯数组）。
    std::vector<backend::LightInstance> lights;
    backend::collect_lights(*view, lights);
    backend::pack_light_params(*view, lights, input.light_params);
    // 多光源数组：与上面的单灯参**并列**，供 pls_pbr 的多灯循环。
    backend::pack_light_array(lights, input.light_array);

    // Scene Transform（ST1）：主线程收集「几何 + 世界矩阵」绘制项，一次遍历决定全帧 draw 序
    //（单线程与并行共用同一列表；MatrixTransform 局部矩阵在收集期累乘成世界矩阵）。
    std::vector<backend::DrawGeometry> draw_items;
    backend::collect_draw_items(*view, draw_items);
    input.draw_items = &draw_items;

    return impl_->path->render_frame(*view, input);
}

} // namespace pls
