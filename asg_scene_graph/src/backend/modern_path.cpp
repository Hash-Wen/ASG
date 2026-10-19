// ModernPath 实现：per-draw uniform 槽 + 独立纹理 + per-material SRB（见 modern_path.h）。

#include "modern_path.h"

#include <asg/app/view.h>
#include <asg/io/logger.h>
#include <asg/nodes/geometry.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <set>
#include <thread>
#include <utility>

#include "material_util.h"
#include "prep_pool.h"
#include "scene_collect.h" // 灯/环境收集（v5 G3：环境图取自已收集的 AmbientLight）
#include "upload_stats.h"
#include "Graphics/GraphicsEngine/interface/CommandList.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/ShaderResourceBinding.h"
#include "Graphics/GraphicsTools/interface/MapHelper.hpp"

namespace asg
{
namespace backend
{

namespace
{
using namespace Diligent;

// 清屏颜色（深蓝灰）——与 GlCompatPath 保持一致（跨端对拍的可比前提）。
constexpr float k_clear_color[] = {0.1f, 0.15f, 0.3f, 1.0f};

// 分帧额度 `0` 的哨兵 = 不限（见 `RenderSettings::upload_budget_per_frame`）。
// 用哨兵而不在循环里判 `budget == 0`：让预热段只有一条路径（"还剩几个"），`0`（默认）时
// 永远走不满 ⇒ 与改动前**构造性**逐位相同，而不是靠测。
constexpr std::size_t k_unlimited_upload_budget = static_cast<std::size_t>(-1);

} // namespace

ModernPath::ModernPath(const DgContext& dg_context) :
    device_(dg_context.device),
    target_desc_(dg_context.target_desc),
    context_(dg_context.context),
    prep_pool_(dg_context.prep_pool),
    upload_budget_per_frame_(dg_context.upload_budget_per_frame)
{
    bench_ = std::getenv("ASG_BENCH") != nullptr;
    bench_label_ = dg_context.backend_name != nullptr ? dg_context.backend_name : "";

    if (dg_context.worker_contexts != nullptr)
    {
        worker_contexts_.reserve(dg_context.num_worker_contexts);
        for (Uint32 i = 0; i < dg_context.num_worker_contexts; ++i)
        {
            worker_contexts_.emplace_back(dg_context.worker_contexts[i]);
        }
    }

    const size_t srb_count = worker_contexts_.empty() ? 1 : worker_contexts_.size();
    texture_cache_ = std::make_unique<TextureCache>(dg_context.device);
    geometry_cache_ = std::make_unique<GeometryCacheModern>(dg_context.device);
    pipeline_ = std::make_unique<ModernPipeline>(dg_context.device, dg_context.target_desc, srb_count);
    ibl_cache_ = std::make_unique<IblCache>(device_, context_);
}

ModernPath::~ModernPath() = default;

void ModernPath::report_bench()
{
    if (!bench_ || bench_frames_ == 0)
    {
        return;
    }
    const double avg_ms = bench_ms_ / static_cast<double>(bench_frames_);
    asg::info("[record-bench][{}] cpu_submit avg = {:.3f} ms/frame over {} frames", bench_label_, avg_ms,
              bench_frames_);
    bench_ms_ = 0.0;
    bench_frames_ = 0;
}

bool ModernPath::create()
{
    if (initialized_)
    {
        return true;
    }
    initialized_ = pipeline_->create();
    if (!initialized_)
    {
        return false;
    }

    // IBL 采样器：管线默认采样器即 linear + clamp + 三线性 mip（sampler_util.h），正是 cube/LUT
    // 所需。**在主线程这里取一次**并存指针：录制期（含 worker）直接复用，不碰采样器缓存。
    ibl_sampler_ = pipeline_->sampler(nullptr);

    // 注意：IBL 烘焙**不在这里**做 —— 环境图挂在 `AmbientLight` 上，只有 `render_frame` 拿得到
    // view（见那里的 `bake_if_changed` 调用）。
    return true;
}

void ModernPath::prepare_slot_data(const std::vector<DrawGeometry>& items, std::vector<DrawItemData>& out)
{
    out.resize(items.size());
    for (size_t i = 0; i < items.size(); ++i)
    {
        // 共享填充（双轨唯一实现，见 draw_item.h）：world / 法线逆转置 / 主色 / 自发光系数。
        // 现代端用独立纹理，不需要 slice（TextureCache 直接按材质绑纹理）——slice 字段保持 0。
        fill_draw_item(items[i], out[i]);
        out[i].base_slice = 0.0f;
        out[i].emissive_slice = 0.0f;
    }
}

bool ModernPath::render_frame(View& view, const FrameInput& input)
{
    if (!create())
    {
        return false;
    }

    // IBL 环境来源（v5 G3）：环境图挂在 `AmbientLight` 上（`state/light.h`）⇒ 只能在**有 view 时**取。
    // `bake_if_changed` 内建变更检测：同一张图只做一次指针比较（每帧调用零成本），**只有换图才重烘**。
    {
        std::vector<LightInstance> ibl_lights;
        collect_lights(view, ibl_lights);
        const asg::Image* env = environment_image(ibl_lights);
        const auto ibl_t0 = std::chrono::steady_clock::now();
        switch (ibl_cache_->bake_if_changed(env))
        {
            case IblCache::BakeResult::Baked:
            {
                const double ibl_ms =
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - ibl_t0)
                        .count();
                asg::info("[ibl][{}] baked from {} ({} mips) in {:.1f} ms", bench_label_,
                          env != nullptr ? "HDR environment image" : "procedural sky",
                          ibl_cache_->prefiltered_mip_count(), ibl_ms);
                break;
            }
            case IblCache::BakeResult::Failed:
                // 失败不阻断渲染：三张图退化为 1×1 黑 ⇒ 环境项贡献 0、只剩直接光（画面可见地变暗）。
                asg::warn("[ibl][{}] bake failed: {} — environment term is black", bench_label_,
                          ibl_cache_->last_error());
                break;
            case IblCache::BakeResult::Unchanged:
                break;
        }
    }

    ITextureView* rtv = input.target.rtv;
    if (rtv == nullptr || input.context == nullptr)
    {
        return false;
    }
    auto* dsv = input.target.dsv;
    input.context->SetRenderTargets(1, &rtv, dsv, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    input.context->ClearRenderTarget(rtv, k_clear_color, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    if (dsv != nullptr)
    {
        input.context->ClearDepthStencil(dsv, CLEAR_DEPTH_FLAG, 0.0f, 0,
                                         RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }

    const Uint32 rt_width = input.target.width;
    const Uint32 rt_height = input.target.height;
    Viewport viewport;
    viewport.TopLeftX = 0;
    viewport.TopLeftY = 0;
    viewport.Width = static_cast<float>(rt_width);
    viewport.Height = static_cast<float>(rt_height);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    input.context->SetViewports(1, &viewport, rt_width, rt_height);

    // v5 G3：**天空盒背景** —— 清屏之后、任何物体之前（该 PSO **关深度测试**，不做深度比较）。
    // 它替换掉"一块纯色背景"：无 `--env` 时同样有（那片程序生成的渐变天空）。
    // ⚠️ 必须在 SetViewports 之后（全屏三角形由 NDC 经视口映射到屏幕）。
    // ⚠️ `view_proj` 是**帧粒度**的 projection × view（`FrameInput` 已算好）——内部求逆写 SkyParams，
    //    背景因此跟随相机。
    pipeline_->draw_sky(input.context, input.view_proj, ibl_cache_->environment_srv());

    Rect scissor;
    scissor.left = 0;
    scissor.top = 0;
    scissor.right = static_cast<Int32>(rt_width);
    scissor.bottom = static_cast<Int32>(rt_height);
    input.context->SetScissorRects(1, &scissor, rt_width, rt_height);

    const std::vector<DrawGeometry>& items = *input.draw_items;

    // 阶段 1：准备 per-draw 数据（CPU 侧，不碰 GPU 资源）。
    std::vector<DrawItemData> slot_data;
    prepare_slot_data(items, slot_data);

    // 阶段 1a：槽位通道容量保护 + **主线程**按需补齐块（worker 线程不允许创建 GPU 资源）。
    // 容量 = 每块槽数 × 最大块数（见 draw_item.h 槽位通道说明）；超出即截断并报错一次。
    const size_t slot_capacity = ModernPipeline::slot_capacity();
    size_t draw_count = slot_data.size();
    if (draw_count > slot_capacity)
    {
        if (!slot_overflow_reported_)
        {
            asg::error("[modern] per-draw slot capacity exceeded ({} > {}): extra draws skipped "
                       "(raise k_draw_item_max_blocks to lift the capacity)",
                       slot_data.size(), slot_capacity);
            slot_overflow_reported_ = true;
        }
        draw_count = slot_capacity;
    }
    const size_t blocks_needed = (draw_count + k_draw_item_slots_per_block - 1) / k_draw_item_slots_per_block;
    if (!pipeline_->ensure_slot_blocks(blocks_needed))
    {
        return false;
    }
    // 槽块每帧都会被重新 Map（换新动态分配）→ 绑定刷新备忘按帧清空（主线程，早于任何 worker）。
    pipeline_->begin_frame_slot_binding();

    // 分帧额度（v6 V6.3 M3b，`U4`）：本帧最多新建几个**未命中**资源（贴图 + 顶点缓冲，合计）。
    // 为什么只需"还剩几个"这一个变量、**不需要任何待办队列**：额度只决定"这一帧收不收这个 job"，
    // 没被收的未命中资源下一帧仍会被重新收集到（未命中 = 还没进缓存表）—— 分帧因此是**无状态**的。
    // 口径与兜底呈现见 `RenderSettings::upload_budget_per_frame` / `planning/mt_upload.md` §16。
    std::size_t budget_left = upload_budget_per_frame_ == 0
                                  ? k_unlimited_upload_budget
                                  : static_cast<std::size_t>(upload_budget_per_frame_);

    // 阶段 1a'（v6 V6.3 M3a）：**贴图 CPU 准备** —— 与阶段 1c 同款三段式，且必须**早于**阶段 1b
    // 的 SRB 预热：否则 1b 里的贴图查询会把 mip 链同步算掉（`M3b` 起 1b 已是只查不建），等于白拆。
    // 为什么先做这一步：mip 链 box filter 是 CPU 准备的**主体**（`verification/upload_probe.md`
    // 实测 CPU 准备占串行成本 40~91%），而顶点打包只是零头（24 顶点盒 = KB 级）。
    {
        std::vector<TextureCache::TextureJob> tex_jobs;
        // 一张图可能被多个 draw 引用 ⇒ 未命中的 job **还没进**缓存表，必须在本段自行去重，
        // 否则同一张图会被重复打包（`begin_texture` 的注释也是这条）。
        std::set<std::pair<const void*, bool>> seen;
        auto collect = [&](const asg::Image* image, bool linear)
        {
            if (image == nullptr || !seen.emplace(image, linear).second)
            {
                return;
            }
            tex_jobs.emplace_back();
            if (texture_cache_->begin_texture(image, linear, tex_jobs.back()) !=
                TextureCache::TextureStage::NeedPrep)
            {
                tex_jobs.pop_back(); // 命中 / 不可用 ⇒ 不需要 B/C
                return;
            }
            // 真未命中：先问额度。`begin_texture` 不插缓存表 ⇒ 本帧不收，下一帧仍会被收到。
            if (budget_left == 0)
            {
                tex_jobs.pop_back();
                ++deferred_uploads;
                return;
            }
            --budget_left;
        };
        for (const auto& item : items)
        {
            if (item.geometry == nullptr)
            {
                continue;
            }
            const Geometry& geometry = *item.geometry;
            collect(base_color_image(geometry), /*linear=*/false);
            collect(emissive_image(geometry), /*linear=*/false);
            collect(metallic_roughness_image(geometry), /*linear=*/true);
            collect(occlusion_image(geometry), /*linear=*/true);
            collect(normal_image(geometry), /*linear=*/true);
        }
        if (!tex_jobs.empty())
        {
            std::size_t tex_bytes = 0;
            for (const auto& job : tex_jobs)
            {
                tex_bytes += static_cast<std::size_t>(job.width) * job.height * 4;
            }
            if (prep_pool_ != nullptr)
            {
                // v6 V6.3 M1：上行耗时口径 = 墙钟（CPU 准备 + GPU 创建）。阶段 B 不记账
                //（worker 上写进程级累加器即数据竞争）⇒ 在 `parallel_for` 外面记这一段。
                const UploadScope upload_scope;
                prep_pool_->parallel_for(tex_jobs.size(), tex_bytes,
                                         [this, &tex_jobs](std::size_t index)
                                         {
                                             texture_cache_->prepare_texture(tex_jobs[index]);
                                         });
            }
            else
            {
                const UploadScope upload_scope;
                for (auto& job : tex_jobs)
                {
                    texture_cache_->prepare_texture(job);
                }
            }
            for (auto& job : tex_jobs)
            {
                texture_cache_->commit_texture(job);
            }
        }
    }

    // 阶段 1b：**主线程预热**材质资源——per-material SRB 要写缓存，必须在任何 worker 线程启动前
    // 建齐（worker 录制期只查缓存，见 ModernPipeline::material_srb）。
    // v6 V6.3 M3b：贴图查询改用 **`find_srv`（只查不建）** —— 阶段 1a' 是本路径唯一的贴图创建点。
    // 被分帧额度挡住的贴图这里拿白纹理兜底（**逐帧"长出来"**，下一帧 1a' 会把它建出来 ⇒ SRB 键
    // 含 5 个 SRV，届时自然换到真纹理的那份 SRB，不会被占位 SRB 锁死）。
    // `0 = 不限`（默认）时 1a' 已建齐 ⇒ 这里必命中 ⇒ 与改动前逐位相同。
    {
        const size_t path_count = worker_contexts_.empty() ? 1 : worker_contexts_.size();
        // per-material SRB 预热的**单点实现**：普通档与实例化档只有 PSO 一项不同（SRB 缓存键含 PSO）。
        const auto prewarm_material_srb = [this](size_t path, Diligent::IPipelineState* pso,
                                                 const Geometry& geometry)
        {
            const asg::Sampler* sampler_desc =
                geometry.material ? geometry.material->sampler.get() : nullptr;
            pipeline_->material_srb(path, pso, texture_cache_->find_srv(base_color_image(geometry)),
                                    texture_cache_->find_srv(emissive_image(geometry)),
                                    texture_cache_->find_srv_linear(metallic_roughness_image(geometry)),
                                    texture_cache_->find_srv_linear(occlusion_image(geometry)),
                                    texture_cache_->find_srv_linear(normal_image(geometry)),
                                    ibl_cache_->irradiance_srv(), ibl_cache_->prefiltered_srv(),
                                    ibl_cache_->brdf_lut_srv(), pipeline_->sampler(sampler_desc),
                                    ibl_sampler_, Pass::Prewarm);
        };
        for (size_t path = 0; path < path_count; ++path)
        {
            for (const auto& item : items)
            {
                if (item.geometry == nullptr)
                {
                    continue;
                }
                const Geometry& geometry = *item.geometry;
                // 自定义 PS（T2a）：先确保其 PSO 已建（VS 复用内置 VS）；失败回退内置 PSO。
                // 剔除模式（material.double_sided）同为 PSO 状态 → 两种变体都要预热。
                const bool two_sided = double_sided(geometry);
                // v6 批次 1 步骤 2：透明（BLEND）同为 PSO 状态 ⇒ 变体也要预热。
                const bool transparent = uses_alpha_blend(geometry);
                Diligent::IPipelineState* pso =
                    pipeline_->pso_for(shader_name(geometry), two_sided, transparent, Pass::Prewarm);
                if (pso == nullptr)
                {
                    pso = pipeline_->pso(two_sided, transparent);
                }
                prewarm_material_srb(path, pso, geometry);
                // 实例化项（v6 V6.5 步 2）：实例化 PSO 是**另一份 PSO** ⇒ 它的 SRB 也要单独预热
                // （否则录制期 `material_srb(Pass::Record)` 未命中即拒绝该 draw）。逐实例属性只喂
                // 内置 VS（`I3`）⇒ 带自定义 shader 的几何不在此列（`draw_item` 里同样 fail-closed）。
                if (item.instancing != nullptr && shader_name(geometry).empty())
                {
                    prewarm_material_srb(path, pipeline_->pso_instanced(two_sided, transparent), geometry);
                }
            }
        }
    }

    // 阶段 1c（v6 V6.3 M3a）：**顶点/索引缓冲预热** —— 三段式（查键 → 并行打包 → 本线程创建）。
    // 为什么必须在预热段补上：`draw_item` 在 **worker 线程**上跑，它内部只查缓存（`find_interleaved`），
    // 未命中 ⇒ 跳过该 draw。预热后录制期只命中缓存（`M3a` 之前那条"worker 上顺手建"的路径连同
    // 它在非渲染线程建资源 + `++upload_ms` 的**数据竞争**（N 个 worker 同写同一 double）一并消失）。
    // ⚠️ 上限取 `draw_count`（已按槽容量截断）⇒ 不为被跳过的 draw 白建缓冲。
    // v6 V6.3 M3b：本条循环受 `budget_left` 约束 —— 额度用尽的未命中几何**本帧不建**，其 draw
    // 由 `find_interleaved` 返回 nullptr 而**跳过**（几何没有兜底：没有顶点缓冲就没有什么可画）。
    std::vector<GeometryCacheModern::VertexJob> prep_jobs;
    prep_jobs.reserve(draw_count);
    for (size_t i = 0; i < draw_count; ++i)
    {
        Geometry* geometry = items[i].geometry;
        if (geometry == nullptr)
        {
            continue;
        }
        prep_jobs.emplace_back();
        const GeometryCacheModern::VertexStage stage =
            geometry_cache_->begin_interleaved(*geometry, prep_jobs.back());
        if (stage != GeometryCacheModern::VertexStage::NeedPrep)
        {
            prep_jobs.pop_back(); // 命中 / 无顶点数据 ⇒ 不需要 B/C
            continue;
        }
        // 真未命中：先问额度（`begin_interleaved` 未命中只在表里留空条目，不建缓冲 ⇒ 本帧不收，
        // 下一帧仍会被收到）。索引缓冲**不进额度计数**：它的 CPU 侧只是取指针、没有打包工作，
        // 且被挡住的几何本帧不画 ⇒ 连着不建索引也不会少画什么。
        if (budget_left == 0)
        {
            prep_jobs.pop_back();
            ++deferred_uploads;
            continue;
        }
        --budget_left;
        // 索引缓冲的 CPU 侧只是取指针（无打包工作），无并行价值 ⇒ 仍在阶段 A 同步建。
        if (geometry->indices && geometry->indices->data_available())
        {
            geometry_cache_->ensure_index(geometry->indices.get());
        }
    }
    if (!prep_jobs.empty() && prep_pool_ != nullptr)
    {
        // v6 V6.3 M1：上行耗时口径 = 墙钟（CPU 准备 + GPU 创建）。阶段 B 自身不记账
        //（worker 上写全局累加器就是上面那条竞争）⇒ 由本线程在 `parallel_for` 外面记。
        // 工作量口径（只服务成本线）：顶点数 × **读入的源字节数**（四路分离数组的 stride 之和）。
        std::size_t vertex_bytes = 0;
        for (const auto& job : prep_jobs)
        {
            const auto& prep = job.prep;
            vertex_bytes += prep.vertex_count *
                            (prep.position_stride + (prep.tex_coord != nullptr ? prep.tex_coord_stride : 0) +
                             (prep.color != nullptr ? prep.color_stride : 0) +
                             (prep.normal != nullptr ? prep.normal_stride : 0));
        }
        const UploadScope upload_scope;
        prep_pool_->parallel_for(prep_jobs.size(), vertex_bytes,
                                 [this, &prep_jobs](std::size_t index)
                                 {
                                     geometry_cache_->prepare_interleaved(prep_jobs[index]);
                                 });
        for (auto& job : prep_jobs)
        {
            geometry_cache_->commit_interleaved(job);
        }
    }

    // 阶段 1d（v6 V6.5 步 2）：**实例缓冲预热** —— 同 1c 的纪律：本路径唯一的实例缓冲创建点，
    // 录制期（含 worker）一律只查（`find_instances`），未命中即跳过该 draw。
    // ⚠️ 与顶点缓冲的关键差异：逐实例数据是**可动数据**（逐帧改 T/R/S 就是动画）⇒ 数据一变这里
    // 就重建（本路线画 N 实例一次提交之外的固有成本）。**故意不进分帧额度**（`budget_left`）：
    // 它每帧都可能重建，纳入额度只会让动画"逐帧长出来"，省不下任何东西。
    for (size_t i = 0; i < draw_count; ++i)
    {
        const DrawGeometry& item = items[i];
        if (item.instancing != nullptr && item.geometry != nullptr)
        {
            geometry_cache_->ensure_instances(*item.instancing);
        }
    }

    const auto bench_t0 = bench_ ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};

    // 阶段 2：写槽（每路径一次 Map）+ 逐 draw 提交。
    if (!worker_contexts_.empty())
    {
        record_parallel(view, input, slot_data, viewport, scissor);
    }
    else
    {
        // MVP 与灯参：DYNAMIC 缓冲需在录制 draw 的 ctx 上 Map（同 GlCompatPath 说明）。
        {
            MapHelper<float> mvp(input.context, pipeline_->mvp_buffer(), MAP_WRITE, MAP_FLAG_DISCARD);
            if (!mvp)
            {
                asg::error("[modern] MVP Map failed, MVP not updated this frame");
            }
            else
            {
                std::memcpy(mvp, input.view_proj.data(), 16 * sizeof(float));
            }
        }
        {
            MapHelper<float> light(input.context, pipeline_->light_buffer(), MAP_WRITE, MAP_FLAG_DISCARD);
            if (!light)
            {
                asg::error("[modern] LightParams Map failed, lights not updated this frame");
            }
            else
            {
                std::memcpy(light, input.light_params, sizeof(input.light_params));
            }
        }
        {
            // 多光源数组（v5 G2 收尾）：与 LightParams 同机制（DYNAMIC + 每帧每录制 ctx Map）。
            MapHelper<float> lights(input.context, pipeline_->light_array_buffer(), MAP_WRITE,
                                    MAP_FLAG_DISCARD);
            if (!lights)
            {
                asg::error("[modern] LightArray Map failed, multi-light not updated this frame");
            }
            else
            {
                std::memcpy(lights, input.light_array, sizeof(input.light_array));
            }
        }

        // 外层先设一次内置 PSO：保证**每个录制单元**都有有效 PSO 状态。
        // （实测：并行路径下 written==0 的 worker 若完全不设 PSO，其空 command list 提交会崩。）
        input.context->SetPipelineState(pipeline_->pso(/*double_sided=*/true));
        Diligent::IPipelineState* current_pso = pipeline_->pso(/*double_sided=*/true);
        // 逐块：**先写该块**（必须早于引用它的任何 Commit，D3D11 deferred 约束 ③），再录该块的 draw。
        for (size_t block = 0; block * k_draw_item_slots_per_block < draw_count; ++block)
        {
            const size_t first = block * k_draw_item_slots_per_block;
            const size_t last = std::min(first + k_draw_item_slots_per_block, draw_count);
            const std::vector<DrawItemData> block_items(
                slot_data.begin() + static_cast<std::ptrdiff_t>(first),
                slot_data.begin() + static_cast<std::ptrdiff_t>(last));
            const size_t written = pipeline_->write_slot_block(input.context, 0, block, block_items);
            for (size_t k = 0; k < written; ++k)
            {
                // v6 V6.3 M3b：`false` = 该 draw 被跳过（资源未就绪 / 无顶点数据）—— 单线程路径
                // 就在渲染线程上，可直接累加进程级计数（并行路径见 record_parallel 的按 worker 汇总）。
                // v6 V6.5 步 2：`true` = 已提交（一次 `DrawIndexed`/`Draw`；实例化档的 N 个实例算**一次**）
                // —— §7-1 的"提交次数"结构判据就靠这个数字（对拍证明不了结构）。
                if (draw_item(input.context, 0, items[first + k], block, k, current_pso))
                {
                    ++submitted_draws;
                }
                else
                {
                    ++skipped_draws;
                }
            }
            if (written < block_items.size())
            {
                break; // 写块失败（已报错）：停止后续块，避免引用未写入的槽
            }
        }
    }

    input.context->Flush();

    if (bench_)
    {
        using ms_duration = std::chrono::duration<double, std::milli>;
        bench_ms_ += ms_duration(std::chrono::steady_clock::now() - bench_t0).count();
        ++bench_frames_;
        if (bench_frames_ >= 30)
        {
            report_bench();
        }
    }
    return true;
}

bool ModernPath::draw_item(IDeviceContext* ctx, size_t path_index, const DrawGeometry& item, size_t block,
                           size_t slot, Diligent::IPipelineState*& current_pso)
{
    if (ctx == nullptr || item.geometry == nullptr)
    {
        return false;
    }
    Geometry& geometry = *item.geometry;
    if (!geometry.vertex_array || !geometry.vertex_array->data_available())
    {
        // 无顶点 ⇒ 本项**没有任何提交** ⇒ 返回 false（"本帧没画这一项"）—— 调用方据此累加
        // `skipped_draws` 而**不**累加 `submitted_draws`（v6 `V6.5` 步 2 的 §7-1 口径要求
        // "返回值 true ⇔ 恰好一次 `Draw`/`DrawIndexed`"，否则提交次数统计会被无顶点几何虚增）。
        return false;
    }
    const auto vertex_count = geometry.vertex_array->value_count();

    // 该材质的 SRB（独立纹理 + per-material 采样器 + MVP/灯参/本路径槽缓冲）。
    // 无贴图几何用共享白纹理兜底；无 material 时用默认采样器。
    // v6 V6.3 M3b：贴图走 **`find_srv`（只查不建）** —— 与阶段 1b 用同一组 SRV，故 SRB 键一致、
    // 必命中；被额度挡住的贴图这里也是白兜底（与 1b 一致）。worker 线程**不建资源、不写缓存**。
    // 自定义 PS（T2a）：PSO 已在主线程预热阶段建好；录制期只查缓存，未命中回退内置 PSO。
    const bool two_sided = double_sided(geometry);
    // v6 批次 1 步骤 2：BLEND 档走 transparent PSO 变体（开混合 + 不写深度）。
    const bool transparent = uses_alpha_blend(geometry);
    // 实例化档（v6 V6.5 步 2，路线 A）：逐实例属性**只喂内置 VS**（`I3`）⇒ 带自定义 shader 的几何
    // **fail-closed 跳过**（用户 PS/VS 没有逐实例输入，画出来必错）。实例缓冲由**主线程预热段**
    // （阶段 1d）建齐，这里只查（worker 不建资源、不写缓存）—— 未命中（未预热到 / 逐实例数据已变）
    // 即跳过该 draw，与顶点缓冲的 `M3b` 口径一致。
    const bool instanced = item.instancing != nullptr;
    Diligent::IBuffer* instance_buffer = nullptr;
    Diligent::IPipelineState* pso = nullptr;
    if (instanced)
    {
        if (!shader_name(geometry).empty())
        {
            return false;
        }
        if (item.gpu_cull != nullptr)
        {
            // v7 `V7.2`：SSBO 驱动档 —— 逐实例数据走 `g_instances`、索引走 `g_visible`，
            // **不需要槽 1 的实例顶点缓冲**（可见实例数由 GPU 的 indirect args 决定）。
            pso = pipeline_->pso_instanced_ssbo(two_sided, transparent);
        }
        else
        {
            instance_buffer = geometry_cache_->find_instances(*item.instancing);
            if (instance_buffer == nullptr)
            {
                return false;
            }
            // 实例化 PSO 是**单列**的另一份（输入布局多槽 1 的三个逐实例率元素）。建失败（create 曾失败）
            // 不能退回普通档 —— 那样槽 1 无人读、`NumInstances > 1` 会把同一顶点位置重复画 N 遍。
            pso = pipeline_->pso_instanced(two_sided, transparent);
        }
        if (pso == nullptr)
        {
            return false;
        }
    }
    else
    {
        pso = pipeline_->pso_for(shader_name(geometry), two_sided, transparent, Pass::Record);
        if (pso == nullptr)
        {
            pso = pipeline_->pso(two_sided, transparent);
        }
    }
    const asg::Sampler* sampler_desc = geometry.material ? geometry.material->sampler.get() : nullptr;
    Diligent::IShaderResourceBinding* srb =
        pipeline_->material_srb(path_index, pso, texture_cache_->find_srv(base_color_image(geometry)),
                                texture_cache_->find_srv(emissive_image(geometry)),
                                texture_cache_->find_srv_linear(metallic_roughness_image(geometry)),
                                texture_cache_->find_srv_linear(occlusion_image(geometry)),
                                texture_cache_->find_srv_linear(normal_image(geometry)),
                                ibl_cache_->irradiance_srv(), ibl_cache_->prefiltered_srv(),
                                ibl_cache_->brdf_lut_srv(), pipeline_->sampler(sampler_desc), ibl_sampler_,
                                Pass::Record);
    if (srb == nullptr)
    {
        return false;
    }

    // 切换 PSO：材质级 shader 变体。**仅在变化时**下发——无自定义 shader 时全程只设一次
    // （与改动前行为一致），也避免在 deferred context 上每 draw 重复压入同一条命令。
    if (pso != current_pso)
    {
        ctx->SetPipelineState(pso);
        current_pso = pso;
    }

    // 指向本 draw 的槽（数据已由 write_slot_block 写好；跨块时会重绑槽缓冲）。
    pipeline_->set_draw_item_offset(srb, path_index, block, slot);

    // v7 `V7.2`：SSBO 驱动档的两个 DYNAMIC 变量（必须在 `CommitShaderResources` **之前**设）。
    if (item.gpu_cull != nullptr)
    {
        if (auto* var = srb->GetVariableByName(Diligent::SHADER_TYPE_VERTEX, "g_instances"))
        {
            var->Set(item.gpu_cull->instance_data_srv);
        }
        if (auto* var = srb->GetVariableByName(Diligent::SHADER_TYPE_VERTEX, "g_visible"))
        {
            var->Set(item.gpu_cull->visible_srv);
        }
    }

    // raw interleaved 顶点缓冲（pos/uv/color/normal，stride 44；同一几何的多个实例共享）。
    // v6 V6.3 M3b：**只查不建** —— 预热段（阶段 1c）是本路径唯一的顶点缓冲创建点；未命中
    //（本帧被分帧额度挡住）⇒ **跳过该 draw**。几何没有兜底：顶点缓冲缺失就没有顶点可画。
    IBuffer* vertex_buffer = geometry_cache_->find_interleaved(geometry);
    if (vertex_buffer == nullptr)
    {
        return false;
    }

    ctx->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

    IBuffer* vb = vertex_buffer;
    const Uint64 vb_offset = 0;
    ctx->SetVertexBuffers(0, 1, &vb, &vb_offset, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                          SET_VERTEX_BUFFERS_FLAG_NONE);
    if (instanced && instance_buffer != nullptr)
    {
        // 槽 1 = 逐实例率缓冲（stride 40；元素偏移 0/12/28 与 `InstanceDataStepRate = 1` 见
        // `modern_pipeline.cpp` 的 `instance_elements` —— 与 CPU 侧 `pack_instances` 一一对应）。
        // 只绑槽 1（`NONE` 不清其他槽）：非实例化档不读槽 1，残留绑定无害。
        const Uint64 instance_offset = 0;
        ctx->SetVertexBuffers(1, 1, &instance_buffer, &instance_offset,
                              RESOURCE_STATE_TRANSITION_MODE_TRANSITION, SET_VERTEX_BUFFERS_FLAG_NONE);
    }

    if (geometry.indices && geometry.indices->data_available())
    {
        IBuffer* idx_buffer = geometry_cache_->ensure_index(geometry.indices.get());
        if (idx_buffer == nullptr)
        {
            return false;
        }
        ctx->SetIndexBuffer(idx_buffer, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        // v7 `V7.2`：GPU 剔除档 —— 一次 `DrawIndexedIndirect`，可见实例数由 args 缓冲（GPU 写）决定。
        if (item.gpu_cull != nullptr && item.gpu_cull->args_buffer != nullptr)
        {
            Diligent::DrawIndexedIndirectAttribs indirect;
            indirect.pAttribsBuffer = item.gpu_cull->args_buffer;
            indirect.AttribsBufferStateTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
            indirect.DrawCount = 1;
            ctx->DrawIndexedIndirect(indirect);
            return true;
        }
        DrawIndexedAttribs attribs;
        attribs.IndexType = geometry.indices->value_size() == sizeof(std::uint16_t) ? VT_UINT16 : VT_UINT32;
        attribs.NumIndices = static_cast<Uint32>(geometry.indices->value_count());
        if (instanced)
        {
            attribs.NumInstances = item.instancing->instance_count();
        }
        ctx->DrawIndexed(attribs);
    }
    else
    {
        DrawAttribs attribs;
        attribs.NumVertices = static_cast<Uint32>(vertex_count);
        if (instanced)
        {
            attribs.NumInstances = item.instancing->instance_count();
        }
        ctx->Draw(attribs);
    }
    return true;
}

void ModernPath::record_parallel(View& view, const FrameInput& input,
                                 const std::vector<DrawItemData>& slot_data, const Viewport& viewport,
                                 const Rect& scissor)
{
    (void)view;
    const std::vector<DrawGeometry>& draw_items = *input.draw_items;
    const size_t num_workers = worker_contexts_.size();
    if (num_workers == 0 || draw_items.empty())
    {
        return;
    }
    // 与 render_frame 的容量保护一致：只录制装得进槽位通道的那部分（超出已在 render_frame 报错）。
    const size_t count = std::min(draw_items.size(), ModernPipeline::slot_capacity());

    ITextureView* rtv = input.target.rtv;
    ITextureView* dsv = input.target.dsv;
    const Uint32 rt_width = input.target.width;
    const Uint32 rt_height = input.target.height;

    // 均分：前 rem 个 worker 各多领 1 个。
    const size_t base = count / num_workers;
    const size_t rem = count % num_workers;

    std::vector<RefCntAutoPtr<ICommandList>> lists(num_workers);
    // v6 V6.3 M3b：被跳过的 draw 数**按 worker 分槽**汇总，join 后由渲染线程一次性并入进程级计数
    //（`skipped_draws` 是非原子全局 ⇒ worker 直接 `+=` 就是数据竞争，同 `upload_ms` 的教训）。
    std::vector<std::size_t> skipped(num_workers, 0);
    // v6 V6.5 步 2：已**提交**的 draw 数 —— 同"按 worker 分槽"的理由与手法（`submitted_draws`
    // 同样是进程级非原子全局；§7-1 的"一次提交"判据就靠它）。
    std::vector<std::size_t> submitted(num_workers, 0);
    std::vector<std::thread> threads;
    threads.reserve(num_workers);

    // worker 序列：Begin → MVP/灯参 Map → **本路径槽一次性写入**（必须先于 Commit）→
    // SetRenderTargets(VERIFY) → 视口/裁剪/PSO → 逐 draw（材质 SRB + SetBufferOffset + Draw）→
    // FinishCommandList。槽号取 worker 区间内相对序号（每路径一块槽缓冲）。
    auto record_chunk = [this, rtv, dsv, &viewport, &scissor, rt_width, rt_height, &draw_items, &slot_data,
                         &lists, &skipped, &submitted, &input](IDeviceContext* worker_ctx, size_t w,
                                                               size_t begin, size_t end) {
        ITextureView* rt_view = rtv;
        std::size_t local_skipped = 0;   // 只本线程可写（M3b：见 skipped 的说明）
        std::size_t local_submitted = 0; // 同上（见 submitted 的说明）
        worker_ctx->Begin(0);
        {
            MapHelper<float> mvp(worker_ctx, pipeline_->mvp_buffer(), MAP_WRITE, MAP_FLAG_DISCARD);
            if (!mvp)
            {
                asg::error("[modern] worker {} MVP Map on deferred ctx failed", w);
            }
            else
            {
                std::memcpy(mvp, input.view_proj.data(), 16 * sizeof(float));
            }
        }
        {
            MapHelper<float> light(worker_ctx, pipeline_->light_buffer(), MAP_WRITE, MAP_FLAG_DISCARD);
            if (!light)
            {
                asg::error("[modern] worker {} LightParams Map on deferred ctx failed", w);
            }
            else
            {
                std::memcpy(light, input.light_params, sizeof(input.light_params));
            }
        }
        {
            // 多光源数组：每个 worker 的 deferred ctx 各自上传一份（同 LightParams 的理由）。
            MapHelper<float> lights(worker_ctx, pipeline_->light_array_buffer(), MAP_WRITE,
                                    MAP_FLAG_DISCARD);
            if (!lights)
            {
                asg::error("[modern] worker {} LightArray Map on deferred ctx failed", w);
            }
            else
            {
                std::memcpy(lights, input.light_array, sizeof(input.light_array));
            }
        }

        // 写本 worker 的槽（子区间；槽号从 0 起），必须在 Commit 之前完成。
        worker_ctx->SetRenderTargets(1, &rt_view, dsv, RESOURCE_STATE_TRANSITION_MODE_VERIFY);
        worker_ctx->SetViewports(1, &viewport, rt_width, rt_height);
        worker_ctx->SetScissorRects(1, &scissor, rt_width, rt_height);
        // 外层先设一次内置 PSO（理由同单线程路径：每个 command list 都需有效 PSO 状态）。
        worker_ctx->SetPipelineState(pipeline_->pso(/*double_sided=*/true));
        Diligent::IPipelineState* current_pso = pipeline_->pso(/*double_sided=*/true);

        // 逐块：**先写该块**再录该块的 draw（D3D11 deferred 约束 ③）。本 worker 的块序列独立，
        // 槽号取「本 worker 区间内的局部序号」（每录制路径持有自己的块）。
        const size_t local_count = end - begin;
        for (size_t block = 0; block * k_draw_item_slots_per_block < local_count; ++block)
        {
            const size_t local_first = block * k_draw_item_slots_per_block;
            const size_t local_last = std::min(local_first + k_draw_item_slots_per_block, local_count);
            const size_t first = begin + local_first;
            const size_t last = begin + local_last;
            const std::vector<DrawItemData> block_items(
                slot_data.begin() + static_cast<std::ptrdiff_t>(first),
                slot_data.begin() + static_cast<std::ptrdiff_t>(last));
            const size_t written = pipeline_->write_slot_block(worker_ctx, w, block, block_items);
            for (size_t k = 0; k < written; ++k)
            {
                if (draw_item(worker_ctx, w, draw_items[first + k], block, k, current_pso))
                {
                    ++local_submitted; // v6 V6.5 步 2：见 record_parallel 顶部 submitted 的说明
                }
                else
                {
                    ++local_skipped; // v6 V6.3 M3b：见 record_parallel 顶部 skipped 的说明
                }
            }
            if (written < block_items.size())
            {
                break; // 写块失败（已报错）：停止后续块
            }
        }
        skipped[w] = local_skipped;
        submitted[w] = local_submitted;
        worker_ctx->FinishCommandList(&lists[w]);
    };

    if (num_workers == 1)
    {
        record_chunk(worker_contexts_[0].RawPtr(), 0, 0, count);
    }
    else
    {
        for (size_t w = 0; w < num_workers; ++w)
        {
            const size_t begin = w * base + std::min(w, rem);
            const size_t end = begin + base + (w < rem ? 1 : 0);
            threads.emplace_back([this, w, begin, end, &record_chunk]() {
                record_chunk(worker_contexts_[w].RawPtr(), w, begin, end);
            });
        }
        for (auto& t : threads)
        {
            t.join();
        }
    }

    // v6 V6.3 M3b：worker 已全部 join ⇒ 由**渲染线程**把各槽的跳过数并入进程级计数（见 skipped 说明）。
    for (std::size_t one : skipped)
    {
        skipped_draws += one;
    }
    // v6 V6.5 步 2：已提交数同口径并入（见 submitted 说明）。
    for (std::size_t one : submitted)
    {
        submitted_draws += one;
    }

    std::vector<ICommandList*> list_ptrs(num_workers);
    for (size_t w = 0; w < num_workers; ++w)
    {
        list_ptrs[w] = lists[w];
    }
    input.context->ExecuteCommandLists(static_cast<Uint32>(num_workers), list_ptrs.data());

    // 各 deferred context 也要 FinishFrame：它们各自 Map 了动态资源（MVP / 灯参 / 槽块），而这些
    // 动态分配由**该 context 自己的帧计数**管理——只对 immediate context 调 FinishFrame 不会回收
    // 它们的页，Vulkan 下实测多 worker 时逐帧把动态堆吃光（"Space in dynamic heap is exhausted"）。
    // 时机：本 worker 的 command list 已被 immediate context 执行完毕（DG 对 deferred context 的要求）。
    for (auto& worker_ctx : worker_contexts_)
    {
        worker_ctx->FinishFrame();
    }
}

} // namespace backend
} // namespace asg
