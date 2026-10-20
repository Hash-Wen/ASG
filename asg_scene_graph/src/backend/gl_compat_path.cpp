// GlCompatPath 实现：attribute 折入 + 单 Texture2DArray + 单 SRB（见 gl_compat_path.h）。
//
// 本文件是把 RecordTraversal 原先的绘制实现（E3-s-b 回退路线）**整体搬入**的容器，
// 除「成员化」与「帧输入来自 FrameInput」外，行为与搬运前逐行等价（对拍为回归网）。

#include "gl_compat_path.h"

#include "scene_collect.h" // 灯/环境收集（v5 G3：环境图取自已收集的 AmbientLight）

#include <asg/app/view.h>
#include <asg/io/logger.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <utility>

#include "material_util.h"
#include "prep_pool.h"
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

// 清屏颜色（深蓝灰）。
constexpr float k_clear_color[] = {0.1f, 0.15f, 0.3f, 1.0f};

} // namespace

GlCompatPath::GlCompatPath(const DgContext& dg_context) :
    device_(dg_context.device),
    target_desc_(dg_context.target_desc),
    context_(dg_context.context),
    prep_pool_(dg_context.prep_pool)
{
    // v7 `M3`：GPU 剔除开关（`RenderSettings::gpu_cull`；默认关 ⇒ 恒等表 + `DrawIndexed`，零扰动）。
    gpu_cull_enabled_ = dg_context.gpu_cull;

    if (device_ != nullptr)
    {
        draw_item_slots_ = std::make_unique<DrawItemSlots>(device_);
    }

    // [bench] v7 `C20`：原 `ASG_BENCH` 环境变量 ⇒ `RenderSettings::bench`（无则零开销）。
    bench_ = dg_context.bench;
    bench_label_ = dg_context.backend_name != nullptr ? dg_context.backend_name : "";

    // v6 V6.3 M3b：分帧额度在 GL 路径上**不适用**（不是遗漏）—— 它的贴图走整张 `Texture2DArray`
    // 重建，而创建与搬运都在渲染线程（路线 A，`§9`）⇒ 剪细分批只会让"重建整张"发生更多次，
    // 是净负收益；GL 侧剩余的 GPU 侧成本归 `M5`。这里**显式**记一条，不静默忽略（否则
    // "设了 --budget 却没反应"会被当成 bug 排查）。
    if (dg_context.upload_budget_per_frame != 0)
    {
        asg::info("[gl_compat_path] upload budget {} ignored on the GL path (texture bank rebuilds as a "
                  "whole); see planning/mt_upload.md §16",
                  dg_context.upload_budget_per_frame);
    }

    // E.1c：从 DgContext 数组 addref 复制 worker deferred contexts（持有强引用，录制线程
    // 生命周期内对象存活；本容器析构自动 Release，与 RenderEngine 侧的引用计数协作）。
    if (dg_context.worker_contexts != nullptr)
    {
        worker_contexts_.reserve(dg_context.num_worker_contexts);
        for (Uint32 i = 0; i < dg_context.num_worker_contexts; ++i)
        {
            worker_contexts_.emplace_back(dg_context.worker_contexts[i]);
        }
    }

    // E3-s-a：ScenePipeline 的 SRB 数 = 每录制路径一个（单线程 1 + 每 worker 1）。
    const size_t srb_count = worker_contexts_.empty() ? 1 : worker_contexts_.size();
    // v6 V6.3 M3a：把并行派发件交给 TextureBank —— GL 端最贵的 CPU 准备就在它内部
    //（逐层 bilinear_resize + 逐层 mip 链），实测 `upload_stress --stream 20` 的重建峰值 600 ms+。
    texture_bank_ = std::make_unique<TextureBank>(dg_context.device, dg_context.prep_pool);
    geometry_cache_ = std::make_unique<GeometryCache>(dg_context.device);
    pipeline_ = std::make_unique<ScenePipeline>(dg_context.device, dg_context.target_desc, srb_count);
    ibl_cache_ = std::make_unique<IblCache>(device_, context_);
}

GlCompatPath::~GlCompatPath() = default;

void GlCompatPath::report_bench()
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

void GlCompatPath::resolve_material_psos(const FrameInput& input)
{
    if (input.draw_items == nullptr)
    {
        return;
    }
    for (const auto& item : *input.draw_items)
    {
        if (item.geometry == nullptr)
        {
            continue;
        }
        const std::string& name = shader_name(*item.geometry);
        if (name.empty())
        {
            t1_psos_.erase(item.geometry); // 内置材质
            continue;
        }
        const bool two_sided = double_sided(*item.geometry);
        const asg::AddressMode address = address_mode(*item.geometry);
        // v6 批次 1 步骤 2：BLEND ⇒ transparent PSO 变体（开混合 + 不写深度）。
        const bool transparent = uses_alpha_blend(*item.geometry);
        // 已解析且 shader 名与**剔除模式 / 寻址模式 / 透明档**都未变 → 直接复用（避免每帧重复加载/建 PSO）
        if (const auto it = t1_psos_.find(item.geometry);
            it != t1_psos_.end() && it->second.shader == name && it->second.pso != nullptr &&
            it->second.double_sided == two_sided && it->second.address_mode == address &&
            it->second.transparent == transparent)
        {
            continue;
        }
        Diligent::IPipelineState* pso =
            pipeline_->t1_pso_for(name, two_sided, address, transparent, Pass::Prewarm);
        if (pso != nullptr)
        {
            t1_psos_[item.geometry] = {name, two_sided, address, transparent, pso};
            continue;
        }
        t1_psos_.erase(item.geometry);
        // 非 T1（T2 a/b，或 T1 但契约被拒）→ **显式拒绝**并回退内置着色，按名各告警一次。
        if (warned_shaders_.insert(name).second)
        {
            asg::error("[gl] custom shader '{}' is NOT usable on the OpenGL backend "
                       "(T2 a/b covers VK/D3D11/D3D12 only; T1 requires `#include \"asg_abi.hlsli\"`) — "
                       "falling back to the built-in shader for this material",
                       name);
        }
    }
}

Diligent::IPipelineState* GlCompatPath::t1_pso_of(const DrawGeometry& item) const
{
    if (item.geometry == nullptr)
    {
        return nullptr;
    }
    const auto it = t1_psos_.find(item.geometry);
    if (it == t1_psos_.end() || it->second.pso == nullptr)
    {
        return nullptr;
    }
    // 材质运行期被换过（shader 名 / **剔除模式** / **阵列寻址模式**不一致）→ 视为未命中，
    // 本帧由主线程预热重新解析。
    const MaterialPso& entry = it->second;
    if (entry.shader != shader_name(*item.geometry) || entry.double_sided != double_sided(*item.geometry) ||
        entry.address_mode != address_mode(*item.geometry))
    {
        return nullptr;
    }
    return entry.pso;
}

bool GlCompatPath::create()
{
    // 首帧惰性初始化 PSO/MVP（ScenePipeline；首个带 view 的帧执行）。
    if (initialized_)
    {
        return true;
    }
    initialized_ = pipeline_->create();
    if (!initialized_)
    {
        return false;
    }

    // 注意：IBL 烘焙**不在这里**做 —— 环境图挂在 `AmbientLight` 上，只有 `render_frame` 拿得到
    // view（见那里的 `bake_if_changed` 调用）。四端可跑已由 tools/ibl_probe 钉死
    //（verification/diligentfx_ibl.md：GL 6/6）。
    return true;
}

bool GlCompatPath::render_frame(View& view, const FrameInput& input)
{
    if (!create())
    {
        return false;
    }

    // IBL 环境来源（v5 G3）：环境图挂在 `AmbientLight` 上 ⇒ 只能在**有 view 时**取。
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
                asg::info("[ibl][gl] baked from {} ({} mips) in {:.1f} ms",
                          env != nullptr ? "HDR environment image" : "procedural sky",
                          ibl_cache_->prefiltered_mip_count(), ibl_ms);
                break;
            }
            case IblCache::BakeResult::Failed:
                asg::warn("[ibl][gl] bake failed: {} — environment term is black",
                          ibl_cache_->last_error());
                break;
            case IblCache::BakeResult::Unchanged:
                break;
        }
    }

    // 材质着色程序解析（主线程）：T1 轨取/建独立 PSO；T2 a/b 显式拒绝并回退内置（按名告警一次）。
    resolve_material_psos(input);

    // Texture array 首帧构建；运行期出现新贴图（TextureBank::resolve_slice 置 dirty）时
    // 重建。重建成功后：ScenePipeline 重建单 SRB（绑新 array SRV），GeometryCache 失效
    // 顶点缓冲（打包内容含 slice 层号，层序变化须重打）。两阶段依赖：PSO/MVP 就绪 →
    // array 重建（ScenePipeline::bind_texture 需 pso/mvp 已存在）。
    if (texture_bank_->requires_rebuild())
    {
        if (!texture_bank_->rebuild(view))
        {
            return false;
        }
        if (!pipeline_->bind_texture(texture_bank_->srv(), texture_bank_->emissive_srv(),
                                     texture_bank_->mr_srv(), texture_bank_->occlusion_srv(),
                                     texture_bank_->normal_srv(),
                                     ibl_cache_->irradiance_srv(), ibl_cache_->prefiltered_srv(),
                                     ibl_cache_->brdf_lut_srv()))
        {
            return false;
        }
        geometry_cache_->invalidate_vertex_buffers();
    }

    // 设置渲染目标并清屏（目标由编排器解析：窗口 = 交换链 back buffer；离屏 = 离屏纹理）。
    // 绑定 dsv 并清深度（反深度约定：清除深度用 0.0 即最远，片段深度 1.0 以 GREATER 覆盖）。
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

    // 设置全屏视口与裁剪矩形（Diligent 统一 DirectX 左上角约定）。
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

    Rect scissor;
    scissor.left = 0;
    scissor.top = 0;
    scissor.right = static_cast<Int32>(rt_width);
    scissor.bottom = static_cast<Int32>(rt_height);
    input.context->SetScissorRects(1, &scissor, rt_width, rt_height);

    // v5 G3：**天空盒背景** —— 清屏之后、任何物体之前（该 PSO **关深度测试**，不做深度比较）。
    // GL 端同样是"整帧一遍 + 自带完整状态集"，不触碰「不按 draw 重放」那条约束（§8.3/§8.5）。
    // ⚠️ 必须在 SetViewports / SetScissorRects 之后（全屏三角形由 NDC 经视口/裁剪映射到屏幕）。
    pipeline_->draw_sky(input.context, input.view_proj, ibl_cache_->environment_srv());

    // [bench] 渲染提交主体计时起点（SetRenderTargets/清除已完成；不含 vsync/Present）。
    const auto bench_t0 = bench_ ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};

    // 帧粒度 MVP 缓冲是 DYNAMIC：DG 在 deferred context 录制 draw 时要求该 buffer
    // **在录制 draw 的那个 context 上**已被 Map（否则 Vulkan 报 DvpVerifyDynamicAllocation），
    // 故并行路径由各 worker 自行 Map、单线程路径在此 Map。
    if (!worker_contexts_.empty())
    {
        record_parallel(view, input, viewport, scissor);
    }
    else
    {
        // 单线程 immediate 路径：MVP 在本 ctx 上 Map+写。
        {
            MapHelper<float> mvp(input.context, pipeline_->mvp_buffer(), MAP_WRITE, MAP_FLAG_DISCARD);
            if (!mvp)
            {
                // Map 失败（GL/D3D12 等若 buffer 状态异常可能返回 null）不早退：本帧 MVP
                // 内容可能未更新但保留主循环，仅记录日志，避免一张坏帧直接退出流程。
                asg::error("[record] MVP Map failed, MVP not updated this frame");
            }
            else
            {
                std::memcpy(mvp, input.view_proj.data(), 16 * sizeof(float));
            }
        }
        // E.4 灯参：与 MVP 同机制，在 immediate ctx 上 Map DISCARD（帧粒度，GL 安全）。
        {
            MapHelper<float> light(input.context, pipeline_->light_buffer(), MAP_WRITE, MAP_FLAG_DISCARD);
            if (!light)
            {
                asg::error("[record] LightParams Map failed, lights not updated this frame");
            }
            else
            {
                std::memcpy(light, input.light_params, sizeof(input.light_params));
            }
        }
        // 多光源数组（v5 G2 收尾）：同机制（帧粒度 → GL 安全）。
        {
            MapHelper<float> lights(input.context, pipeline_->light_array_buffer(), MAP_WRITE,
                                    MAP_FLAG_DISCARD);
            if (!lights)
            {
                asg::error("[record] LightArray Map failed, multi-light not updated this frame");
            }
            else
            {
                std::memcpy(lights, input.light_array, sizeof(input.light_array));
            }
        }
        // 绑定管线。着色器资源（SRB[0]：array SRV + MVP + LightParams buffer）在
        // draw_geometry 内每 draw 重复 Commit 该 SRB；MVP/灯 buffer 指针已固定，内容本帧
        // 刚 Map 更新。
        // 占位（首个 draw 之前；循环内按各材质立即改）——取值只为确定性。
        input.context->SetPipelineState(
            pipeline_->pso(/*double_sided=*/true, asg::AddressMode::ClampToEdge));
        Diligent::IPipelineState* current_pso =
            pipeline_->pso(/*double_sided=*/true, asg::AddressMode::ClampToEdge);

        // v7 `M3`：**GPU 剔除的每帧准备**（必须在录制之前：视锥 → cull dispatch → args dispatch
        // → `CopyBuffer`）。开关关闭时 `prepare_gpu_cull` 直接返回 ⇒ 零开销、零扰动。
        if (draw_item_slots_ != nullptr && texture_bank_ != nullptr)
        {
            const auto& slot_items = *input.draw_items;
            slot_data_.resize(slot_items.size());
            for (std::size_t i = 0; i < slot_items.size(); ++i)
            {
                fill_draw_item(slot_items[i], slot_data_[i]);
                if (slot_items[i].geometry != nullptr)
                {
                    // v7 `M6-b` 收尾：两个 slice 也进 cbuffer（PS 仍从 `AsgPSInput` 读）。
                    slot_data_[i].base_slice = texture_bank_->resolve_base_slice(*slot_items[i].geometry);
                    slot_data_[i].emissive_slice = texture_bank_->resolve_emissive_slice(*slot_items[i].geometry);
                    slot_data_[i].mr_slice = texture_bank_->resolve_mr_slice(*slot_items[i].geometry);
                    slot_data_[i].occlusion_slice = texture_bank_->resolve_occlusion_slice(*slot_items[i].geometry);
                    slot_data_[i].normal_slice = texture_bank_->resolve_normal_slice(*slot_items[i].geometry);
                }
            }
            const std::size_t blocks = (slot_items.size() + k_draw_item_slots_per_block - 1) / k_draw_item_slots_per_block;
            draw_item_slots_->begin_frame();
            draw_item_slots_->ensure_blocks(1, blocks);
            for (std::size_t b = 0; b < blocks; ++b)
            {
                const std::size_t first = b * k_draw_item_slots_per_block;
                const std::size_t n = std::min<std::size_t>(k_draw_item_slots_per_block, slot_items.size() - first);
                draw_item_slots_->write_block(context_, 0, b, slot_data_.data() + first, n);
            }
        }

        prepare_gpu_cull(*input.draw_items, input.view_proj);

        // 单线程提交：immediate context，用路径 0 的 SRB，遍历 draw_items（含世界矩阵）。
        // 材质为 T1 轨时切到其独立 PSO（**同寻址变体**的 SRB 可共用：签名一致），内置材质切回。
        for (const auto& draw_item : *input.draw_items)
        {
            // 材质级 PSO 状态：剔除 × 阵列寻址（两者都随材质走，见 material_util.h）。
            const bool two_sided = draw_item.geometry ? double_sided(*draw_item.geometry) : true;
            const asg::AddressMode address = draw_item.geometry ? address_mode(*draw_item.geometry)
                                                               : asg::AddressMode::ClampToEdge;
            // v6 批次 1 步骤 2：BLEND ⇒ transparent PSO 变体（透明项已由排序排到末尾）。
            const bool transparent =
                draw_item.geometry ? uses_alpha_blend(*draw_item.geometry) : false;
            // 实例化档（v6 `V6.5` 步 3）：走**实例化 PSO 变体**（多三个逐实例元素 + 另一支 VS）。
            const bool instanced = draw_item.instancing != nullptr;
            Diligent::IPipelineState* want = t1_pso_of(draw_item);
            if (instanced)
            {
                // ⚠️ fail-closed（`I3`：逐实例属性**只喂内置 VS**）：带自定义 shader 的几何即使挂了
                // `InstancingNode` 也**不**走实例化 —— 它的 VS 没有逐实例输入，画出来必错 ⇒ 跳过该
                // draw（与 `ModernPath::draw_item` 同口径）。
                if (want != nullptr)
                {
                    continue;
                }
                want = pipeline_->pso_instanced(two_sided, address, transparent);
                if (want == nullptr)
                {
                    continue; // 惰性创建失败（已报错）⇒ 跳过该 draw（fail-closed）
                }
            }
            else if (want == nullptr)
            {
                // 内置材质（或无 T1）：按**剔除模式 × 阵列寻址模式 × 透明档**取内置 PSO 变体。
                want = pipeline_->pso(two_sided, address, transparent);
            }
            if (want != current_pso)
            {
                input.context->SetPipelineState(want);
                current_pso = want;
            }
            // SRB 必须与 PSO **同寻址变体**：immutable sampler 参与 DG 资源签名，跨变体用会断言。
            // 并须与 PSO **同签名**：`want` 可能是 T1 的 PSO ⇒ 取它自己的 SRB（见 `srb()` 说明）。
            // v6 `V6.5` 步 3（§7-1）：成功提交才计数 —— 实例化档**一次提交**画 N 个实例（步 3 起 GL
            // 也走实例化旁路，见 `RenderPath::supports_instancing`）；该数字与展开档的 N 次对照即
            // "实例化的收益真的拿到了"的直接证据（`gpu_instancing_diff --expect-draws 1`）。
            if (draw_geometry(input.context, pipeline_->srb(0, address, want), draw_item,
                        static_cast<std::size_t>(&draw_item - input.draw_items->data())))
            {
                ++submitted_draws;
            }
        }
    }

    input.context->Flush();

    // [bench] 累计渲染提交耗时；满 30 帧上报一次（多窗口主循环约 15~20 fps → 约 2 秒）。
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

const GlCompatPath::CullResources* GlCompatPath::cull_of(const asg::InstancingNode* node) const
{
    if (node == nullptr)
    {
        return nullptr;
    }
    const auto it = cull_.find(node);
    return (it != cull_.end() && it->second.ready) ? &it->second : nullptr;
}

void GlCompatPath::prepare_gpu_cull(const std::vector<DrawGeometry>& items, const asg::mat4& view_proj)
{
    if (!gpu_cull_enabled_ || device_ == nullptr || context_ == nullptr)
    {
        return;
    }

    // 视锥平面（Reverse-Z + ZeroToOne：`-w≤x≤w` / `-w≤y≤w` / `0≤z≤w`），行向量组合（Gribb-Hartmann）。
    const asg::mat4& m = view_proj;
    const auto row = [&m](int r) {
        return asg::vec4{m.value[0][r], m.value[1][r], m.value[2][r], m.value[3][r]};
    };
    const asg::vec4 r0 = row(0);
    const asg::vec4 r1 = row(1);
    const asg::vec4 r2 = row(2);
    const asg::vec4 r3 = row(3);
    asg::vec4 planes[6] = {r3 + r0, r3 - r0, r3 + r1, r3 - r1, r3 - r2, r2};
    for (asg::vec4& p : planes)
    {
        const float len = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
        if (len > 1e-8f)
        {
            p.x /= len;
            p.y /= len;
            p.z /= len;
            p.w /= len;
        }
    }

    for (const DrawGeometry& item : items)
    {
        if (item.instancing == nullptr || item.geometry == nullptr || item.geometry->indices == nullptr)
        {
            continue; // 只支持**索引**几何（`DrawIndexedIndirect`）
        }
        const unsigned count = static_cast<unsigned>(item.instancing->instance_count());
        if (count == 0u)
        {
            continue;
        }

        CullResources& res = cull_[item.instancing];
        if (!res.ready)
        {
            res.count = count;
            res.index_count = static_cast<unsigned>(item.geometry->indices->value_count());

            // args：**两块**（UAV 写 + INDIRECT 读）。单块同挂两个标志在 D3D11 建不出来（`V7.2` 实测）。
            Diligent::BufferDesc ab;
            ab.Name = "GlGpuCullArgsUav";
            ab.Size = 5u * sizeof(std::uint32_t);
            ab.Usage = Diligent::USAGE_DEFAULT;
            ab.BindFlags = Diligent::BIND_UNORDERED_ACCESS;
            ab.Mode = Diligent::BUFFER_MODE_STRUCTURED;
            ab.ElementByteStride = sizeof(std::uint32_t);
            device_->CreateBuffer(ab, nullptr, &res.args_uav_buffer);
            Diligent::BufferViewDesc av;
            av.ViewType = Diligent::BUFFER_VIEW_UNORDERED_ACCESS;
            if (res.args_uav_buffer)
            {
                res.args_uav_buffer->CreateView(av, &res.args_uav);
            }
            Diligent::BufferDesc ib;
            ib.Name = "GlGpuCullArgs";
            ib.Size = 5u * sizeof(std::uint32_t);
            ib.Usage = Diligent::USAGE_DEFAULT;
            ib.BindFlags = Diligent::BIND_INDIRECT_DRAW_ARGS;
            device_->CreateBuffer(ib, nullptr, &res.args_buffer);
            if (!res.args_uav || !res.args_buffer)
            {
                cull_.erase(item.instancing);
                continue;
            }

            // 两趟 compute：cull 用 **GL 变体**（取 center/radius 的方式不同），args 复用现代版。
            res.cull_pass = ComputePass::create_internal(device_, context_, "asg_cull_cs_gl.hlsl", true);
            res.args_pass = ComputePass::create_internal(device_, context_, "asg_indirect_args_cs.hlsl", true);
            if (!res.cull_pass || !res.args_pass)
            {
                error("[gl][gpu_cull] compute pass 创建失败 ⇒ 本组退回属性档");
                cull_.erase(item.instancing);
                continue;
            }
            res.ready = true;
        }

        CullResources& active = cull_[item.instancing];
        IBuffer* visible = visible_table_for(*item.instancing);
        IBuffer* instances = geometry_cache_->ensure_instance_matrices(*item.instancing, item.world);
        if (visible == nullptr || instances == nullptr)
        {
            continue;
        }
        auto* visible_uav = visible->GetDefaultView(Diligent::BUFFER_VIEW_UNORDERED_ACCESS);
        auto* visible_srv = visible->GetDefaultView(Diligent::BUFFER_VIEW_SHADER_RESOURCE);
        auto* instances_srv = instances->GetDefaultView(Diligent::BUFFER_VIEW_SHADER_RESOURCE);

        // 计数槽清零（`[N]`）—— 每帧重来。
        const std::uint32_t zero = 0u;
        context_->UpdateBuffer(visible, static_cast<Diligent::Uint64>(active.count) * sizeof(std::uint32_t),
                               sizeof(std::uint32_t), &zero,
                               Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

        struct CullParams
        {
            asg::vec4 planes[6];
            std::uint32_t instance_count;
            std::uint32_t pad[3];
        };
        CullParams cull_params{};
        for (int p = 0; p < 6; ++p)
        {
            cull_params.planes[p] = planes[p];
        }
        cull_params.instance_count = active.count;
        if (!active.cull_pass->bind_uav_view(visible_uav, "g_out")
            || !active.cull_pass->bind_srv_view(instances_srv, "g_in")
            || !active.cull_pass->bind_uniform(&cull_params, sizeof(cull_params), "CullParams")
            || !active.cull_pass->dispatch((active.count + 63u) / 64u, 1, 1))
        {
            error("[gl][gpu_cull] cull dispatch 失败 ⇒ 本组退回属性档");
            cull_.erase(item.instancing);
            continue;
        }

        struct ArgsParams
        {
            std::uint32_t count_index;
            std::uint32_t index_count;
            std::uint32_t start_index;
            std::uint32_t base_vertex;
        };
        const ArgsParams args_params{active.count, active.index_count, 0u, 0u};
        if (!active.args_pass->bind_uav_view(active.args_uav, "g_out")
            || !active.args_pass->bind_srv_view(visible_srv, "g_count")
            || !active.args_pass->bind_uniform(&args_params, sizeof(args_params), "IndirectParams")
            || !active.args_pass->dispatch(1, 1, 1))
        {
            error("[gl][gpu_cull] args dispatch 失败 ⇒ 本组退回属性档");
            cull_.erase(item.instancing);
            continue;
        }
        // 同 context、命令流有序 ⇒ 无需 fence。
        context_->CopyBuffer(active.args_uav_buffer, 0, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                             active.args_buffer, 0, 5u * sizeof(std::uint32_t),
                             Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }
}

// v7 `M3`：可见索引表（现阶段**恒等表** 0..N-1）。
// 现在就要有的原因：接 compute 剔除时，`g_visible` 的绑定位置/生命周期/重建时机必须先定下来；
// 恒等表让"间接索引"这条链路先跑通且**画面零变化**（`gpu_instancing` 逐像素对拍即判据）。
Diligent::IBuffer* GlCompatPath::visible_table_for(const asg::InstancingNode& node)
{
    const unsigned count = static_cast<unsigned>(node.instance_count());
    if (count == 0u || device_ == nullptr)
    {
        return nullptr;
    }
    VisibleTable& entry = visible_tables_[&node];
    if (entry.buffer != nullptr && entry.count == count)
    {
        return entry.buffer.RawPtr();
    }
    // ⚠️ 容量 = N + 8：`[0..N-1]` 存索引，末尾留给"计数 / indirect args"（cull CS 会写这里）。
    // **UAV + SRV 双绑**：SRV 给 VS 读，UAV 给将来的 cull CS 写。
    Diligent::BufferDesc desc;
    desc.Name = "GlVisibleTable";
    desc.Size = static_cast<Diligent::Uint64>(count + 8u) * sizeof(std::uint32_t);
    desc.Usage = Diligent::USAGE_DEFAULT;
    desc.BindFlags = Diligent::BIND_SHADER_RESOURCE | Diligent::BIND_UNORDERED_ACCESS;
    desc.Mode = Diligent::BUFFER_MODE_STRUCTURED;
    desc.ElementByteStride = sizeof(std::uint32_t);
    Diligent::RefCntAutoPtr<Diligent::IBuffer> created;
    device_->CreateBuffer(desc, nullptr, &created);
    if (!created)
    {
        return nullptr;
    }
    // 现阶段内容 = **恒等表**（CPU 每帧写；接 cull CS 后由 GPU 写）。
    std::vector<std::uint32_t> identity(static_cast<std::size_t>(count) + 8u, 0u);
    for (unsigned i = 0; i < count; ++i)
    {
        identity[i] = i;
    }
    context_->UpdateBuffer(created, 0, identity.size() * sizeof(std::uint32_t), identity.data(),
                           Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    entry.buffer = std::move(created);
    entry.count = count;
    return entry.buffer.RawPtr();
}

bool GlCompatPath::draw_geometry(IDeviceContext* ctx, Diligent::IShaderResourceBinding* srb,
                                 const DrawGeometry& draw_item, std::size_t slot_index)
{
    if (ctx == nullptr || srb == nullptr || draw_item.geometry == nullptr)
    {
        return false;
    }
    Geometry& geometry = *draw_item.geometry;
    if (!geometry.vertex_array || !geometry.vertex_array->data_available())
    {
        return true; // 无顶点则跳过
    }
    const auto vertex_count = geometry.vertex_array->value_count();

    // slice 层号来自 TextureBank（无贴图走白层，新贴图置 dirty 下帧重建）；v4 F.2b 起
    // 主色与自发光各一个 array、各一个 slice；v5 G2 收尾再加 MR array 的 slice；
    // v6 批次 3 步 1 再加遮蔽 array 的 slice；步 2 再加法线 array 的 slice——均折进顶点。
    const float base_slice = texture_bank_->resolve_base_slice(geometry);
    const float emissive_slice = texture_bank_->resolve_emissive_slice(geometry);
    const float mr_slice = texture_bank_->resolve_mr_slice(geometry);
    const float occlusion_slice = texture_bank_->resolve_occlusion_slice(geometry);
    const float normal_slice = texture_bank_->resolve_normal_slice(geometry);

    // 实例化档判定（v6 `V6.5` 步 3）
    const asg::InstancingNode* instancing = draw_item.instancing;
    // interleaved 顶点缓冲（pos+uv+color+normal+五个 slice+emissive+params+pbr+alpha+遮蔽+法线 单
    // buffer）：世界矩阵（MatrixTransform 累乘）在打包阶段烘焙进位置/法线（attribute 路线）。
    // ⚠️ **实例化档不折入任何世界矩阵**：顶点必须与实例无关，N 个实例才能共享**同一份**缓冲。
    //    传单位矩阵 ⇒ 打包退化为恒等（= 同一份打包代码的退化输入，不是另一条并行路径）；
    //    逐实例变换改走**槽 1 的矩阵整槽**（见 `record_vs_gl_instanced.hlsl` 与
    //    `GeometryCache::ensure_instance_matrices`）。
    const asg::mat4 vertex_world = instancing != nullptr ? asg::mat4{} : draw_item.world;
    IBuffer* vertex_buffer = geometry_cache_->ensure_interleaved(
        geometry, base_slice, emissive_slice, mr_slice, occlusion_slice, normal_slice, vertex_world);
    if (vertex_buffer == nullptr)
    {
        return false;
    }

    // 实例化档：逐实例 `W_i = parent · T_i · R_i · S_i` 的 4×3 整槽（48 B/实例）。
    // 实例数为 0 / 建失败 ⇒ 跳过该 draw（fail-closed：宁可少画，不画错）。
    IBuffer* instance_buffer = nullptr;
    Uint32 num_instances = 1;
    if (instancing != nullptr)
    {
        instance_buffer = geometry_cache_->ensure_instance_matrices(*instancing, draw_item.world);
        if (instance_buffer == nullptr)
        {
            return false;
        }
        num_instances = instancing->instance_count();
    }

    // 本录制路径的 SRB（ScenePipeline：array SRV + MVP）。实例化 PSO 的**资源签名与主 PSO 相同**
    //（顶点属性不进 SRB 签名）⇒ 同一套 `srbs_` 直接用，无需另建。
    //
    // v7 `M2`：逐实例矩阵改为 **SSBO**（`g_instances`）—— 必须在 `CommitShaderResources` **之前**绑；
    // 它是 DYNAMIC 变量 ⇒ 每组重设一次（GL 已证逐 draw 重绑可重放）。实例化档用的是
    // `ScenePipeline` 为该 PSO **单独建的 SRB**（签名多 `g_instances`）。
    if (instancing != nullptr && instance_buffer != nullptr)
    {
        if (auto* instances_var = srb->GetVariableByName(Diligent::SHADER_TYPE_VERTEX, "g_instances"))
        {
            instances_var->Set(instance_buffer->GetDefaultView(Diligent::BUFFER_VIEW_SHADER_RESOURCE));
        }
        // v7 `M3`：可见索引表（现阶段恒等；接 cull 后由 compute 写）。
        if (auto* visible_var = srb->GetVariableByName(Diligent::SHADER_TYPE_VERTEX, "g_visible"))
        {
            if (IBuffer* visible = visible_table_for(*instancing))
            {
                visible_var->Set(visible->GetDefaultView(Diligent::BUFFER_VIEW_SHADER_RESOURCE));
            }
        }
    }
    if (draw_item_slots_ != nullptr)
    {
        draw_item_slots_->bind(srb, 0, slot_index / k_draw_item_slots_per_block,
                               slot_index % k_draw_item_slots_per_block);
    }
    ctx->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

    // 提交后绑定顶点缓冲：非实例化 = 槽 0 一份（**与既有路径逐字节一致**）；
    // 实例化 = 槽 0（逐顶点）+ 槽 1（逐实例率）。都用 `FLAG_NONE`（不清其余槽）：既有行为不动，
    // 而"实例化 → 非实例化"切换时槽 1 的旧绑定无害（非实例化 VS 不声明槽 1 的任何属性）。
    {
        // v7 `M2`：**只有槽 0**（逐顶点）—— 逐实例数据已改走 SSBO，槽 1 不再存在。
        IBuffer* vb = vertex_buffer;
        const Uint64 vb_offset = 0;
        ctx->SetVertexBuffers(0, 1, &vb, &vb_offset, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                              SET_VERTEX_BUFFERS_FLAG_NONE);
    }

    // 索引缓冲：有索引走 DrawIndexed，否则 Draw。
    if (geometry.indices && geometry.indices->data_available())
    {
        IBuffer* idx_buffer = geometry_cache_->ensure_index(geometry.indices.get());
        if (idx_buffer == nullptr)
        {
            return false;
        }
        ctx->SetIndexBuffer(idx_buffer, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        // v7 `M3`：GPU 剔除命中 ⇒ 一次 `DrawIndexedIndirect`（实例数由 args 决定，GPU 写）。
        if (const CullResources* cull = cull_of(instancing); cull != nullptr && cull->args_buffer)
        {
            Diligent::DrawIndexedIndirectAttribs indirect;
            indirect.pAttribsBuffer = cull->args_buffer;
            indirect.AttribsBufferStateTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
            indirect.DrawCount = 1;
            indirect.DrawArgsOffset = 0;
            // ⚠️ `IndexType` **必须**设（DG 的 `VerifyDrawIndexedIndirectAttribs` 只接受 VT_UINT16/32）。
            indirect.IndexType =
                geometry.indices->value_size() == sizeof(std::uint16_t) ? VT_UINT16 : VT_UINT32;
            ctx->DrawIndexedIndirect(indirect);
            return true;
        }
        DrawIndexedAttribs attribs;
        // 索引类型按实际索引元素宽度设置：UShortArray（uint16）→ VT_UINT16，
        // UIntArray（uint32）→ VT_UINT32（assimp 加载的索引是 uint32）。
        attribs.IndexType = geometry.indices->value_size() == sizeof(std::uint16_t) ? VT_UINT16 : VT_UINT32;
        attribs.NumIndices = static_cast<Uint32>(geometry.indices->value_count());
        attribs.NumInstances = num_instances; // 实例化档 > 1 ⇒ **一次提交**画 N 个
        ctx->DrawIndexed(attribs);
    }
    else
    {
        DrawAttribs attribs;
        attribs.NumVertices = static_cast<Uint32>(vertex_count);
        attribs.NumInstances = num_instances;
        ctx->Draw(attribs);
    }
    return true;
}

void GlCompatPath::record_parallel(View& view, const FrameInput& input, const Viewport& viewport,
                                   const Rect& scissor)
{
    const std::vector<DrawGeometry>& draw_items = *input.draw_items;
    const size_t num_workers = worker_contexts_.size();
    if (num_workers == 0 || draw_items.empty())
    {
        return;
    }
    const size_t count = draw_items.size();

    ITextureView* rtv = input.target.rtv;
    ITextureView* dsv = input.target.dsv;
    const Uint32 rt_width = input.target.width;
    const Uint32 rt_height = input.target.height;

    // 主线程预热顶点/索引 IMMUTABLE 缓存（并行段 worker 仅只读缓存；dynamic 数据变动会触发
    // 重建，多线程路径暂不处理）。世界矩阵一并传入烘焙。
    //
    // v6 V6.3 M3a：拆成**三段式** —— 阶段 A（此处）算键 + 查缓存 + 收集未命中；阶段 B（worker）
    // 纯数据打包；阶段 C（回到本线程）`CreateBuffer`。额度恒 `0 = 不限` ⇒ 同帧汇合，画面可见性
    // 与拆分前逐位相同（`--stream 0` 无未命中 ⇒ 一个任务都不派发）。
    std::vector<GeometryCache::VertexJob> prep_jobs;
    for (size_t i = 0; i < count; ++i)
    {
        Geometry* geometry = draw_items[i].geometry;
        prep_jobs.emplace_back();
        const GeometryCache::VertexStage stage = geometry_cache_->begin_interleaved(
            *geometry, texture_bank_->resolve_base_slice(*geometry),
            texture_bank_->resolve_emissive_slice(*geometry), texture_bank_->resolve_mr_slice(*geometry),
            texture_bank_->resolve_occlusion_slice(*geometry), texture_bank_->resolve_normal_slice(*geometry),
            draw_items[i].world, prep_jobs.back());
        if (stage != GeometryCache::VertexStage::NeedPrep)
        {
            prep_jobs.pop_back(); // 命中 / 无顶点数据 ⇒ 不需要 B/C
        }
        // 索引缓冲的 CPU 侧只是取指针（无打包工作），无并行价值 ⇒ 仍在阶段 A 同步建。
        if (geometry->indices && geometry->indices->data_available())
        {
            geometry_cache_->ensure_index(geometry->indices.get());
        }
    }
    if (!prep_jobs.empty() && prep_pool_ != nullptr)
    {
        // v6 V6.3 M1：上行耗时口径 = **墙钟**（CPU 准备 + GPU 创建）。阶段 B 自身不记账
        //（`upload_ms` 是进程级非原子累加器，worker 上写即数据竞争）⇒ 由本线程在
        // `parallel_for` 外面记这一段，与同步路径逐值可比。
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
    // 均分：前 rem 个 worker 各多领 1 个。
    const size_t base = count / num_workers;
    const size_t rem = count % num_workers;

    std::vector<RefCntAutoPtr<ICommandList>> lists(num_workers);
    std::vector<std::thread> threads;
    threads.reserve(num_workers);

    // worker 录制的单一实现：在给定 deferred context 上录制 [begin,end) 几何子集。
    // 序列：Begin → MVP Map（必须在录制 draw 的 context 上 Map）→ LightParams Map →
    // SetRenderTargets(VERIFY) → 视口/裁剪/PSO → 逐几何 draw → FinishCommandList。
    auto record_chunk = [this, rtv, dsv, &viewport, &scissor, rt_width, rt_height, &draw_items, &lists,
                         &input](IDeviceContext* worker_ctx, size_t w, size_t begin, size_t end) {
        // SetRenderTargets 第 2 参按 DG 声明是 ITextureView*[]，需非 const 局部指针。
        ITextureView* rt_view = rtv;
        worker_ctx->Begin(0);
        {
            MapHelper<float> mvp(worker_ctx, pipeline_->mvp_buffer(), MAP_WRITE, MAP_FLAG_DISCARD);
            if (!mvp)
            {
                asg::error("[record] worker {} MVP Map on deferred ctx failed", w);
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
                asg::error("[record] worker {} LightParams Map on deferred ctx failed", w);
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
                asg::error("[record] worker {} LightArray Map on deferred ctx failed", w);
            }
            else
            {
                std::memcpy(lights, input.light_array, sizeof(input.light_array));
            }
        }
        worker_ctx->SetRenderTargets(1, &rt_view, dsv, RESOURCE_STATE_TRANSITION_MODE_VERIFY);
        worker_ctx->SetViewports(1, &viewport, rt_width, rt_height);
        worker_ctx->SetScissorRects(1, &scissor, rt_width, rt_height);
        worker_ctx->SetPipelineState(pipeline_->pso(/*double_sided=*/true, asg::AddressMode::ClampToEdge));
        Diligent::IPipelineState* current_pso =
            pipeline_->pso(/*double_sided=*/true, asg::AddressMode::ClampToEdge);
        // E3-s-a：worker w 用第 w 条路径的 SRB（变量状态不与其他录制路径共享）。
        for (size_t i = begin; i < end; ++i)
        {
            // 材质级 PSO 状态：剔除 × 阵列寻址（都随材质走；见 material_util.h）。
            const bool two_sided =
                draw_items[i].geometry ? double_sided(*draw_items[i].geometry) : true;
            const asg::AddressMode address = draw_items[i].geometry
                ? address_mode(*draw_items[i].geometry)
                : asg::AddressMode::ClampToEdge;
            const bool transparent =
                draw_items[i].geometry ? uses_alpha_blend(*draw_items[i].geometry) : false;
            // T1 材质切其独立 PSO（缓存由主线程预热填充，worker 只读）。
            Diligent::IPipelineState* want = t1_pso_of(draw_items[i]);
            if (want == nullptr)
            {
                want = pipeline_->pso(two_sided, address, transparent);
            }
            if (want != current_pso)
            {
                worker_ctx->SetPipelineState(want);
                current_pso = want;
            }
            // SRB 与 PSO **同寻址变体**（immutable sampler 参与 DG 资源签名）+ **同签名**
            //（`want` 可能是 T1 的 PSO ⇒ 取它自己的 SRB）。
            // ⚠️ v6 `V6.5` 步 2：本分支在 GL 端**不可达**（DG 的 OpenGL 后端无 deferred context ⇒
            // `num_deferred_contexts` 恒 0 ⇒ `worker_contexts_` 为空）。若将来可达，提交计数
            //（`submitted_draws`）必须照 `ModernPath::record_parallel` 的做法**按 worker 汇总**
            // 后再并入进程级全局（非原子全局，worker 直写即数据竞争）。
            draw_geometry(worker_ctx, pipeline_->srb(w, address, want), draw_items[i], i);
        }
        worker_ctx->FinishCommandList(&lists[w]);
    };

    if (num_workers == 1)
    {
        // 单 worker：主线内联执行同一 deferred 序列（免去 spawn/join 开销）。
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
    // 主线程统一提交（无显式 Flush：ExecuteCommandLists 即提交；调用方后续 Flush/Present）。
    std::vector<ICommandList*> list_ptrs(num_workers);
    for (size_t w = 0; w < num_workers; ++w)
    {
        list_ptrs[w] = lists[w];
    }
    input.context->ExecuteCommandLists(static_cast<Uint32>(num_workers), list_ptrs.data());
}

} // namespace backend
} // namespace asg
