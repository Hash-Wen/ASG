// RecordTraversal 实现（roadmap_v3 E.1.5 拆分后的薄编排器）：
//
// 遍历场景收集 Geometry → 编排三个 backend 私有组件完成一帧绘制：
//   - TextureBank   （texture_array.*）  场景贴图打包 texture array + slice 映射；
//   - GeometryCache （geometry_cache.*）  interleaved 顶点/索引缓冲打包缓存；
//   - ScenePipeline （scene_pipeline.*）  PSO / SRB / MVP 缓冲 / 采样器。
//
// 本文件保留：record() 主链（清屏/视口/MVP 上传/提交）、record_parallel（worker
// 并行录制）、draw_geometry（单 draw，经组件取 slice/顶点缓冲/索引缓冲/SRB）、
// bench 计时。组件间互不引用，所有协作（slice 取值、array 重建后的 srb 重绑与顶点
// 缓存失效、MVP 上传）均由本编排器按序串联。

#include <pls/backend/record_traversal.h>

#include <pls/app/camera.h>
#include <pls/app/view.h>
#include <pls/io/logger.h>
#include <pls/maths/mat4.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/node.h>

#include "dg_context.h"
#include "geometry_cache.h"
#include "scene_collect.h"
#include "scene_pipeline.h"
#include "texture_array.h"
#include "Graphics/GraphicsEngine/interface/CommandList.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/SwapChain.h"
#include "Graphics/GraphicsEngine/interface/TextureView.h"
#include "Graphics/GraphicsTools/interface/MapHelper.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace pls
{

namespace
{
using namespace Diligent;

// 清屏颜色（深蓝灰）。
constexpr float k_clear_color[] = {0.1f, 0.15f, 0.3f, 1.0f};

} // namespace

struct RecordTraversal::Impl
{
    // DG 设备/上下文/交换链：生命周期归 RenderEngine（经 DgContext 传入，观察不持有），
    // 用裸指针避免与 RenderEngine 的 RefCntAutoPtr double-free。
    IRenderDevice* device = nullptr;
    IDeviceContext* context = nullptr;
    ISwapChain* swap_chain = nullptr;
    // Present 的 SyncInterval（1 = 等 vsync，0 = 立即呈现）。
    Uint32 sync_interval = 1;

    // E.1c：worker 并行录制用的 deferred contexts。持 RefCntAutoPtr 强引用（addref 拷贝，
    // 见构造函数）：录制线程生命周期内对象必定存活。为空 → 单线程 immediate 路径。
    std::vector<Diligent::RefCntAutoPtr<Diligent::IDeviceContext>> worker_contexts;

    // E.1.5：三个 backend 私有组件（生命周期随本 Impl）。
    std::unique_ptr<backend::TextureBank> texture_bank;
    std::unique_ptr<backend::GeometryCache> geometry_cache;
    std::unique_ptr<backend::ScenePipeline> pipeline;

    bool initialized = false;

    // [bench] PLS_BENCH=1 时统计每帧「渲染提交主体」CPU 耗时（不含 vsync/Present），
    // 供里程碑 E.1 多线程改造前后对比基线。累计满 30 帧或 RecordTraversal 析构时
    // pls::info 打印一次均值（多窗口主循环约 15~20 fps，30 帧 ≈ 2 秒）。
    bool bench = false;
    // 后端显示名（"D3D11"/"D3D12"/"OpenGL"/"Vulkan"，来自 DgContext::backend_name）：
    // 多窗口同进程共享 stdout，bench 行按后端归属。
    std::string bench_label;
    double bench_ms = 0.0;
    uint32_t bench_frames = 0;

    // 打印累计的 bench 均值并清零（周期上报 / 析构 flush 共用）。
    void report_bench()
    {
        if (!bench || bench_frames == 0)
        {
            return;
        }
        const double avg_ms = bench_ms / static_cast<double>(bench_frames);
        pls::info("[record-bench][{}] cpu_submit avg = {:.3f} ms/frame over {} frames",
                  bench_label, avg_ms, bench_frames);
        bench_ms = 0.0;
        bench_frames = 0;
    }

    // 单 draw 提交的统一执行上下文（E.1a）：deferred 与 immediate 共用同一提交函数
    // draw_geometry(ctx, srb, geometry)——worker 持 deferred context 录制子集，GL 用
    // immediate。srb 为调用方所属路径的 SRB（E3-s-a：每录制路径独立 SRB，避免共享
    // SRB 变量被多线程改写）。
    struct DrawPass
    {
        Impl* impl = nullptr;
        IDeviceContext* ctx = nullptr;
        Diligent::IShaderResourceBinding* srb = nullptr;
    };

    // 处理单个 Geometry：打包 interleaved 顶点缓冲（含 slice）+ Commit 所属 SRB，
    // DrawIndexed（有索引）或 Draw。ctx/srb 由调用方给定（immediate 或 deferred）。
    // draw 间不切换纹理/绑定——统一由顶点 slice 选层。
    bool draw_geometry(IDeviceContext* ctx, Diligent::IShaderResourceBinding* srb,
                       Geometry& geometry)
    {
        if (ctx == nullptr || srb == nullptr)
        {
            return false;
        }
        if (!geometry.vertex_array || !geometry.vertex_array->data_available())
        {
            return true; // 无顶点则跳过
        }
        const auto vertex_count = geometry.vertex_array->value_count();

        // slice 层号来自 TextureBank（无贴图走白层，新贴图置 dirty 下帧重建）。
        const float slice = texture_bank->resolve_slice(geometry);

        // interleaved 顶点缓冲（pos+uv+slice+color 单 buffer，stride=36），按顶点数组
        // + image 缓存一次。
        IBuffer* vertex_buffer = geometry_cache->ensure_interleaved(geometry, slice);
        if (vertex_buffer == nullptr)
        {
            return false;
        }

        // 本录制路径的 SRB（ScenePipeline：array SRV + MVP）。
        ctx->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

        // 提交后再绑定单一 interleaved 顶点缓冲（对齐 DG 官方 Tutorial03 单缓冲写法）。
        IBuffer* vb = vertex_buffer;
        const Uint64 vb_offset = 0;
        ctx->SetVertexBuffers(0, 1, &vb, &vb_offset, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                              SET_VERTEX_BUFFERS_FLAG_NONE);

        // 索引缓冲（D4 提前）：有索引走 DrawIndexed，否则 Draw。
        if (geometry.indices && geometry.indices->data_available())
        {
            IBuffer* idx_buffer = geometry_cache->ensure_index(geometry.indices.get());
            if (idx_buffer == nullptr)
            {
                return false;
            }
            ctx->SetIndexBuffer(idx_buffer, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            DrawIndexedAttribs attribs;
            // 索引类型按实际索引元素宽度设置：UShortArray（uint16）→ VT_UINT16，
            // UIntArray（uint32）→ VT_UINT32。此前写死 VT_UINT16，assimp 加载的索引是
            // uint32（UIntArray），DG 按 uint16 错位解释 → 顶点乱连（见早期修复记录）。
            attribs.IndexType =
                geometry.indices->value_size() == sizeof(std::uint16_t) ? VT_UINT16 : VT_UINT32;
            attribs.NumIndices = static_cast<Uint32>(geometry.indices->value_count());
            ctx->DrawIndexed(attribs);
        }
        else
        {
            DrawAttribs attribs;
            attribs.NumVertices = static_cast<Uint32>(vertex_count);
            ctx->Draw(attribs);
        }
        return true;
    }

    // E.4：把 View 上的 Light 列表打包为 LightParams cbuffer（20 floats）。帧粒度、
    // 整帧恒定，随 MVP 同一机制每帧每录制 ctx Map（GL 安全）。
    // 布局与 record_ps.hlsl 的 cbuffer LightParams 严格对齐，不得漂移：
    //   [0..3]   g_ambient     (rgb = color×intensity)
    //   [4..7]   g_directional (rgb = color×intensity)
    //   [8..11]  g_dir.xyz     = 表面→光源单位方向（DirectionalLight.direction 取反）
    //   [12..15] g_view_pos.xyz = 相机世界位置（spec）
    //   [16..19] g_spec.x      = 高光幂
    void compute_light_params(const View& view, float (&out)[20]) const
    {
        for (int i = 0; i < 20; ++i)
        {
            out[i] = 0.0f;
        }
        // 默认：无环境灯 → 环境白光 1（等价旧「无光照」输出，既有示例不回退）。
        out[0] = out[1] = out[2] = 1.0f;
        out[3] = 1.0f;
        out[16] = 32.0f; // 默认 shininess

        bool has_ambient = false;
        bool has_directional = false;
        for (const auto& light : view.lights())
        {
            if (!light)
            {
                continue;
            }
            const float irr[3] = {light->color.r * light->intensity,
                                  light->color.g * light->intensity,
                                  light->color.b * light->intensity};
            if (auto* ambient = light->cast<AmbientLight>())
            {
                out[0] = irr[0];
                out[1] = irr[1];
                out[2] = irr[2];
                has_ambient = true;
            }
            else if (auto* directional = light->cast<DirectionalLight>())
            {
                out[4] = irr[0];
                out[5] = irr[1];
                out[6] = irr[2];
                pls::vec3 dir = directional->direction;
                const float len2 = pls::dot(dir, dir);
                if (len2 > 1e-6f)
                {
                    dir = pls::normalize(dir);
                }
                else
                {
                    dir = pls::vec3{0.0f, -1.0f, 0.0f}; // 默认自顶向下
                }
                out[8] = -dir.x; // 表面→光源
                out[9] = -dir.y;
                out[10] = -dir.z;
                has_directional = true;
            }
        }
        // 显式给了灯但没给环境光：压低调子避免纯黑（有光才有意义；model_viewer 示例
        // 会同时配 ambient + directional）。
        if (has_directional && !has_ambient)
        {
            out[0] = out[1] = out[2] = 0.15f;
        }

        // 相机位置（spec 的视线向量）。LookAt 策略暴露 eye；非 LookAt 则用原点。
        if (view.camera())
        {
            if (const auto* look_at = view.camera()->view_matrix()->cast<LookAt>())
            {
                out[12] = look_at->eye.x;
                out[13] = look_at->eye.y;
                out[14] = look_at->eye.z;
            }
        }
    }

    // E.1c：多线程并行录制——各 worker 在自己 deferred context 上录制场景的一个几何子集，
    // 完成后主线程 ExecuteCommandLists 统一提交。前置约定：
    //   - view_proj 已由调用方算好；MVP 缓冲由各 worker 在自己 deferred context 上 Map
    //     （DYNAMIC 缓冲必须在录制 draw 的 context 上 Map，见 record_chunk 内注释）；
    //   - 清屏/RT 已在 immediate 上完成；worker 各自 SetRenderTargets 用 VERIFY；
    //   - 顶点/索引 IMMUTABLE 缓存已在主线程预热（见 warmup 注释），并行段只读缓存。
    // 线程形态：每帧临时 spawn N 个 std::thread + join（录制是刚性同步、worker 数小，
    // 通用任务池反而引入队列/唤醒开销）。
    void record_parallel(View& view, ITextureView* rtv, ITextureView* dsv,
                         const Viewport& viewport, const Rect& scissor,
                         Uint32 rt_width, Uint32 rt_height,
                         const pls::mat4& view_proj)
    {
        const size_t num_workers = worker_contexts.size();
        if (num_workers == 0)
        {
            return;
        }
        std::vector<Geometry*> geoms;
        backend::collect_geometries(view, geoms);
        if (geoms.empty())
        {
            return;
        }
        const size_t count = geoms.size();

        // E.4：整帧灯参在主线程求值一次，worker 只读同一份拷贝。
        float light_params[20] = {0.0f};
        compute_light_params(view, light_params);

        // 主线程预热顶点/索引 IMMUTABLE 缓存（并行段 worker 仅只读缓存；dynamic 数据
        // 变动会触发重建，多线程路径暂不处理，见注释）。
        for (size_t i = 0; i < count; ++i)
        {
            geometry_cache->ensure_interleaved(*geoms[i],
                                               texture_bank->resolve_slice(*geoms[i]));
            if (geoms[i]->indices && geoms[i]->indices->data_available())
            {
                geometry_cache->ensure_index(geoms[i]->indices.get());
            }
        }
        // 均分：前 rem 个 worker 各多领 1 个。
        const size_t base = count / num_workers;
        const size_t rem = count % num_workers;

        std::vector<RefCntAutoPtr<ICommandList>> lists(num_workers);
        std::vector<std::thread> threads;
        threads.reserve(num_workers);

        // worker 录制的单一实现：在给定 deferred context 上录制 [begin,end) 几何子集。
        // 序列：Begin → MVP Map（必须在录制 draw 的 context 上 Map，否则 Vulkan 后端
        // DvpVerifyDynamicAllocation 报 "Dynamic buffer 'MVP' has not been mapped"）→
        // SetRenderTargets(VERIFY) → 视口/裁剪/PSO → 逐几何 draw → FinishCommandList。
        // 各 worker 各自 Map 一次同一 MVP buffer（写同一份内容）：deferred context 的
        // dynamic buffer Map 是在各自录制空间 reserve，可多 context 复用同一 buffer。
        auto record_chunk = [this, rtv, dsv, &viewport, &scissor, rt_width, rt_height, &geoms,
                             &lists, &view_proj, light_params](IDeviceContext* worker_ctx, size_t w,
                                                               size_t begin, size_t end) {
            // SetRenderTargets 第 2 参按 DG 声明是 ITextureView*[]，需非 const 局部指针
            //（lambda 捕获成员在 const operator() 内是 const，&rtv 类型不符）。
            ITextureView* rt_view = rtv;
            worker_ctx->Begin(0);
            {
                MapHelper<float> mvp(worker_ctx, pipeline->mvp_buffer(), MAP_WRITE,
                                     MAP_FLAG_DISCARD);
                if (!mvp)
                {
                    pls::error("[record] worker {} MVP Map on deferred ctx failed", w);
                }
                else
                {
                    std::memcpy(mvp, view_proj.data(), 16 * sizeof(float));
                }
            }
            {
                // E.4 灯参：与 MVP 同机制（录制 draw 的 ctx 上 Map DISCARD）。
                MapHelper<float> light(worker_ctx, pipeline->light_buffer(), MAP_WRITE,
                                       MAP_FLAG_DISCARD);
                if (!light)
                {
                    pls::error("[record] worker {} LightParams Map on deferred ctx failed", w);
                }
                else
                {
                    std::memcpy(light, light_params, 20 * sizeof(float));
                }
            }
            worker_ctx->SetRenderTargets(1, &rt_view, dsv, RESOURCE_STATE_TRANSITION_MODE_VERIFY);
            worker_ctx->SetViewports(1, &viewport, rt_width, rt_height);
            worker_ctx->SetScissorRects(1, &scissor, rt_width, rt_height);
            worker_ctx->SetPipelineState(pipeline->pso());
            // E3-s-a：worker w 用第 w 个 SRB（变量状态不与其他录制路径共享）。
            Diligent::IShaderResourceBinding* worker_srb = pipeline->srb(w);
            for (size_t i = begin; i < end; ++i)
            {
                draw_geometry(worker_ctx, worker_srb, *geoms[i]);
            }
            worker_ctx->FinishCommandList(&lists[w]);
        };

        if (num_workers == 1)
        {
            // 单 worker：主线内联执行同一 deferred 序列（免去 spawn/join 开销；多线程
            // 拆分只在场景足够大时才划算，见 E.1c 注释与 mt_stress 压测）。
            record_chunk(worker_contexts[0].RawPtr(), 0, 0, count);
        }
        else
        {
            for (size_t w = 0; w < num_workers; ++w)
            {
                const size_t begin = w * base + std::min(w, rem);
                const size_t end = begin + base + (w < rem ? 1 : 0);
                threads.emplace_back([this, w, begin, end, &record_chunk]() {
                    record_chunk(worker_contexts[w].RawPtr(), w, begin, end);
                });
            }
            for (auto& t : threads)
            {
                t.join();
            }
        }
        // 主线程统一提交（无显式 Flush：ExecuteCommandLists 即提交；调用方后续 Present）。
        std::vector<ICommandList*> list_ptrs(num_workers);
        for (size_t w = 0; w < num_workers; ++w)
        {
            list_ptrs[w] = lists[w];
        }
        context->ExecuteCommandLists(static_cast<Uint32>(num_workers), list_ptrs.data());
    }
};

RecordTraversal::RecordTraversal(const DgContext& dg_context) : impl_(std::make_unique<Impl>())
{
    // 从 DgContext 取 DG 观察裸指针（生命周期归 RenderEngine，见 Impl 注释）。
    impl_->device = dg_context.device;
    impl_->context = dg_context.context;
    impl_->swap_chain = dg_context.swap_chain;
    impl_->sync_interval = dg_context.sync_interval;
    // [bench] PLS_BENCH 环境变量开启每帧渲染提交耗时统计（无则零开销）。
    impl_->bench = std::getenv("PLS_BENCH") != nullptr;
    impl_->bench_label = dg_context.backend_name != nullptr ? dg_context.backend_name : "";

    // E.1c：从 DgContext 数组 addref 复制 worker deferred contexts（持有强引用，
    // 录制线程生命周期内对象存活；本容器析构自动 Release，与 RenderEngine 侧的引用计数协作）。
    if (dg_context.worker_contexts != nullptr)
    {
        impl_->worker_contexts.reserve(dg_context.num_worker_contexts);
        for (Uint32 i = 0; i < dg_context.num_worker_contexts; ++i)
        {
            impl_->worker_contexts.emplace_back(dg_context.worker_contexts[i]);
        }
    }

    // E.1.5：三个 backend 组件（观察 device/swap_chain，生命周期仍归 RenderEngine）。
    // E3-s-a：ScenePipeline 的 SRB 数 = 每录制路径一个（单线程 1 + 每 worker 1）。
    const size_t srb_count = impl_->worker_contexts.empty() ? 1 : impl_->worker_contexts.size();
    impl_->texture_bank = std::make_unique<backend::TextureBank>(dg_context.device);
    impl_->geometry_cache = std::make_unique<backend::GeometryCache>(dg_context.device);
    impl_->pipeline = std::make_unique<backend::ScenePipeline>(dg_context.device,
                                                               dg_context.swap_chain,
                                                               srb_count);
}

RecordTraversal::~RecordTraversal()
{
    // [bench] 退出前补打未满阈值的均值：短跑（< 30 帧）关闭窗口也能留下基线。
    if (impl_)
    {
        impl_->report_bench();
    }
}

void RecordTraversal::resize(int width, int height)
{
    if (impl_->initialized && impl_->swap_chain)
    {
        impl_->swap_chain->Resize(static_cast<Uint32>(width), static_cast<Uint32>(height));
    }
}

void RecordTraversal::record(const ref_ptr<View>& view)
{
    if (!impl_->device || !impl_->context || !impl_->swap_chain)
    {
        return;
    }

    // 空 view（无场景）直接返回：不初始化资源、不清屏、不 Flush。
    // 修复（2026-09）：此前 Window 构造用「空首帧清屏 + 跳过 Present」规避 DG GL 交换链被
    // Clear-only 帧破坏的问题，但空帧内 create_pipeline_resources + SetPipelineState + Flush
    // 在 GL 后端仍会破坏状态，导致后续 Draw 命令提交但像素不上屏。改为：空 view 一律不做
    // 任何 GL 动作，惰性初始化推迟到首个带 view 的帧。
    if (!view)
    {
        return;
    }

    // 首帧惰性初始化 PSO/MVP（ScenePipeline；首个带 view 的帧执行）。
    if (!impl_->initialized)
    {
        impl_->initialized = impl_->pipeline->create();
        if (!impl_->initialized)
        {
            return;
        }
    }

    // Texture array 首帧构建；运行期出现新贴图（TextureBank::resolve_slice 置 dirty）时
    // 重建。重建成功后：ScenePipeline 重建单 SRB（绑新 array SRV），GeometryCache 失效
    // 顶点缓冲（打包内容含 slice 层号，层序变化须重打）。两阶段依赖：PSO/MVP 就绪 →
    // array 重建（ScenePipeline::bind_texture 需 pso/mvp 已存在）。
    if (impl_->texture_bank->requires_rebuild())
    {
        if (!impl_->texture_bank->rebuild(*view))
        {
            return;
        }
        if (!impl_->pipeline->bind_texture(impl_->texture_bank->srv()))
        {
            return;
        }
        impl_->geometry_cache->invalidate_vertex_buffers();
    }

    // 设置渲染目标并清屏。
    // 绑定 dsv 并清深度（反深度约定：清除深度用 0.0 即最远，片段深度 1.0 以 GREATER 覆盖）。
    auto* rtv = impl_->swap_chain->GetCurrentBackBufferRTV();
    auto* dsv = impl_->swap_chain->GetDepthBufferDSV();
    impl_->context->SetRenderTargets(1, &rtv, dsv, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    impl_->context->ClearRenderTarget(rtv, k_clear_color, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    if (dsv != nullptr)
    {
        impl_->context->ClearDepthStencil(dsv, CLEAR_DEPTH_FLAG, 0.0f, 0,
                                          RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }

    // 设置全屏视口与裁剪矩形（Diligent 统一 DirectX 左上角约定）。
    const auto& sc_desc = impl_->swap_chain->GetDesc();
    Viewport viewport;
    viewport.TopLeftX = 0;
    viewport.TopLeftY = 0;
    viewport.Width = static_cast<float>(sc_desc.Width);
    viewport.Height = static_cast<float>(sc_desc.Height);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    impl_->context->SetViewports(1, &viewport, sc_desc.Width, sc_desc.Height);

    Rect scissor;
    scissor.left = 0;
    scissor.top = 0;
    scissor.right = static_cast<Int32>(sc_desc.Width);
    scissor.bottom = static_cast<Int32>(sc_desc.Height);
    impl_->context->SetScissorRects(1, &scissor, sc_desc.Width, sc_desc.Height);

    // 从 Camera 提取 MVP（列主序）：projection × view。view 为空或缺少 camera 时
    // 使用单位矩阵（仅清屏）。列主序存储 + shader mul(g_mvp, pos)（列向量）匹配。
    mat4 view_proj = mat4{};
    if (view && view->camera())
    {
        const auto& camera = view->camera();
        view_proj = camera->projection_matrix() * camera->view_transform();
    }

    // 注：MVP 缓冲是 DYNAMIC，DG Vulkan/GL/D3D deferred context 录制 draw 时要求该
    // buffer **在录制 draw 的那个 context 上**已被 Map（否则 DvpVerifyDynamicAllocation
    // 报 "Dynamic buffer 'MVP' has not been mapped"）。故：
    //   - 并行（deferred）路径：每个 worker 自己在 worker_ctx 上 Map+写入；
    //   - 单线程（immediate）路径：在 context 上 Map+写入。

    // [bench] 渲染提交主体计时起点（SetRenderTargets/清除已完成；不含 vsync/Present）。
    const auto bench_t0 = impl_->bench ? std::chrono::steady_clock::now()
                                       : std::chrono::steady_clock::time_point{};

    // E.1c：配置了 worker deferred contexts（--threads N，非 OpenGL）→ 并行录制；
    // 否则走单线程 immediate（threads=0 默认或 OpenGL）。
    if (!impl_->worker_contexts.empty())
    {
        impl_->record_parallel(*view, rtv, dsv, viewport, scissor,
                               sc_desc.Width, sc_desc.Height, view_proj);
    }
    else
    {
        // 单线程 immediate 路径：MVP 在本 ctx 上 Map+写。
        {
            MapHelper<float> mvp(impl_->context, impl_->pipeline->mvp_buffer(), MAP_WRITE,
                                 MAP_FLAG_DISCARD);
            if (!mvp)
            {
                // Map 失败（GL/D3D12 等若 buffer 状态异常可能返回 null）不早退：本帧 MVP
                // 内容可能未更新但保留主循环，仅记录日志，避免一张坏帧直接退出流程。
                pls::error("[record] MVP Map failed, MVP not updated this frame");
            }
            else
            {
                std::memcpy(mvp, view_proj.data(), 16 * sizeof(float));
            }
        }
        // E.4 灯参：与 MVP 同机制，在 immediate ctx 上 Map DISCARD（帧粒度，GL 安全）。
        {
            float light_params[20] = {0.0f};
            impl_->compute_light_params(*view, light_params);
            MapHelper<float> light(impl_->context, impl_->pipeline->light_buffer(), MAP_WRITE,
                                   MAP_FLAG_DISCARD);
            if (!light)
            {
                pls::error("[record] LightParams Map failed, lights not updated this frame");
            }
            else
            {
                std::memcpy(light, light_params, 20 * sizeof(float));
            }
        }
        // 绑定管线。着色器资源（SRB[0]：array SRV + MVP + LightParams buffer）在
        // draw_geometry 内每 draw 重复 Commit 该 SRB；MVP/灯 buffer 指针已固定，内容本帧
        // 刚 Map 更新。
        impl_->context->SetPipelineState(impl_->pipeline->pso());

        // 单线程提交 pass：immediate context，用 SRB 索引 0。
        Impl::DrawPass draw_pass{impl_.get(), impl_->context, impl_->pipeline->srb()};
        backend::GeometryCollector collector;
        collector.handler = [](Geometry& geometry, void* user) {
            auto* pass = static_cast<Impl::DrawPass*>(user);
            pass->impl->draw_geometry(pass->ctx, pass->srb, geometry);
        };
        collector.user = &draw_pass;
        view->accept(collector);
    }

    impl_->context->Flush();

    // [bench] 累计渲染提交耗时；满 30 帧上报一次（多窗口主循环约 15~20 fps → 约 2 秒）。
    if (impl_->bench)
    {
        using ms_duration = std::chrono::duration<double, std::milli>;
        impl_->bench_ms += ms_duration(std::chrono::steady_clock::now() - bench_t0).count();
        ++impl_->bench_frames;
        if (impl_->bench_frames >= 30)
        {
            impl_->report_bench();
        }
    }

    // SyncInterval 由 vsync 决定（1 = 等垂直同步锁帧，0 = 立即呈现）。
    // Present 由 RenderEngine::render_frame 控制。
}

} // namespace pls
