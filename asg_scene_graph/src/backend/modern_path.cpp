// ModernPath 实现：per-draw uniform 槽 + 独立纹理 + per-material SRB（见 modern_path.h）。

#include "modern_path.h"

#include <asg/animation/animation.h> // v7 `V7.5`：Skeleton / SkeletonData
#include <asg/animation/skinning.h> // `skin_matrices` / `append_joint_rows`
#include <asg/app/view.h>
#include <asg/backend/shadow_math.h> // v7 阴影 `S2b-2`：`shadow_view_proj()`
#include <asg/io/logger.h>
#include <asg/maths/frustum.h> // 视锥提取（GPU 剔除与 CPU 剔除共用同一份）
#include <asg/nodes/geometry.h>
#include <asg/nodes/matrix_transform.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <set>
#include <thread>
#include <utility>

#include "instance_data.h" // v7 V7.2：实例数据 GPU 打包（`build_instance_gpu_data`）
#include "material_util.h"
#include "prep_pool.h"
#include "scene_collect.h"
#include "shader_contract.h" // v7 V7.5: k_joint_matrices // 灯/环境收集（v5 G3：环境图取自已收集的 AmbientLight）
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
    upload_budget_per_frame_(dg_context.upload_budget_per_frame),
    shadow_map_size_(dg_context.shadow_map_size),
    tone_map_(dg_context.tone_map),
    exposure_(dg_context.exposure),
    white_point_(dg_context.white_point),
    gpu_markers_(dg_context.gpu_markers)
{
    bench_ = dg_context.bench; // v7 `C20`：原 `ASG_BENCH` 环境变量 ⇒ `RenderSettings::bench`
    bench_label_ = dg_context.backend_name != nullptr ? dg_context.backend_name : "";
    // v7 `V7.2`：GPU 剔除开关（`RenderSettings::gpu_cull`，默认关 ⇒ 既有场景零扰动）。
    gpu_cull_enabled_ = dg_context.gpu_cull;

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

    // v7 阴影 `S2b`：按档位建**可采样深度靶 + depth-only PSO**（`ShadowMap`）。
    // `shadow_map_size_ == 0`（默认）⇒ 不建任何资源 ⇒ 既有场景零扰动（构造性）。
    // 这三件的可用性已由 `asg_verification/shadow_probe` 在三端实测（P1/P2/P3）。
    {
        // ⚠️ **关闭档也要建 8×8 占位图**：shader（PS）里声明了 `g_shadow_map` / `g_shadow_sampler` /
        // `ShadowFrame`，DG 在 `CommitShaderResources` 时要求这些变量**有绑定**（未绑直接断言）。
        // 占位图 + `enabled=0` ⇒ PS 里 `asg_shadow_factor()` 立即返回 1.0 ⇒ 画面**逐位不变**。
        const std::uint32_t map_size = shadow_map_size_ > 0 ? shadow_map_size_ : 8u;
        auto map = std::make_unique<ShadowMap>();
        if (map->initialize(device_, map_size))
        {
            shadow_map_ = std::move(map);
            // 把帧级资源交给管线：之后新建的材质 SRB 会自动绑上（必须在任何 SRB 之前）。
            // GL 传**普通点采样器**（shader 侧手写比较），其余后端传比较采样器
            //（GL 的 `SampleCmp` 路径实测"比较结果与 ref 无关"，见 record.hlsl 的 asg_shadow_cmp）。
            const bool is_gl = device_ != nullptr && device_->GetDeviceInfo().IsGLDevice();
            pipeline_->set_shadow_resources(
                shadow_map_->srv(),
                is_gl ? shadow_map_->point_sampler() : shadow_map_->comparison_sampler(),
                shadow_map_->matrix_params(), shadow_map_->frame_params());
            asg::info("[shadow][{}] map {} created", bench_label_, shadow_map_size_);
        }
        else
        {
            // 建不出来就**整档关闭** —— 不要带着半个阴影图继续跑（那会静默画错）。
            asg::warn("[shadow][{}] map {} create failed — shadows disabled", bench_label_,
                      shadow_map_size_);
            shadow_map_size_ = 0;
        }
    }

    // 注意：IBL 烘焙**不在这里**做 —— 环境图挂在 `AmbientLight` 上，只有 `render_frame` 拿得到
    // view（见那里的 `bake_if_changed` 调用）。
    return true;
}

namespace
{
// 调试用：把深度图写成 24 位 BMP（近 = 白、远 = 黑；背景 1.0 会是纯黑，便于一眼看出"有没有几何"）。
// 为什么是 BMP：无第三方依赖、Windows 双击可看；它只是**调试产物**，不进产物链。
bool dump_depth_bmp(const char* path, const std::vector<float>& depth, std::uint32_t size)
{
    std::FILE* file = std::fopen(path, "wb");
    if (file == nullptr)
    {
        return false;
    }
    const std::uint32_t row_bytes = size * 3u;
    const std::uint32_t padding = (4u - (row_bytes % 4u)) % 4u;
    const std::uint32_t pixel_bytes = (row_bytes + padding) * size;
    const std::uint32_t file_size = 54u + pixel_bytes;

    std::uint8_t header[54] = {};
    header[0] = 'B';
    header[1] = 'M';
    std::memcpy(header + 2, &file_size, 4);
    const std::uint32_t offset = 54u;
    std::memcpy(header + 10, &offset, 4);
    const std::uint32_t dib = 40u;
    std::memcpy(header + 14, &dib, 4);
    std::memcpy(header + 18, &size, 4);
    std::memcpy(header + 22, &size, 4);
    const std::uint16_t planes = 1;
    std::memcpy(header + 26, &planes, 2);
    const std::uint16_t bits = 24;
    std::memcpy(header + 28, &bits, 2);
    std::fwrite(header, 1, sizeof(header), file);

    std::vector<std::uint8_t> row(row_bytes + padding, 0u);
    for (std::uint32_t y = 0; y < size; ++y)
    {
        const std::uint32_t src_y = size - 1u - y; // BMP 行序自下而上
        for (std::uint32_t x = 0; x < size; ++x)
        {
            const float d = depth[static_cast<std::size_t>(src_y) * size + x];
            const float clamped = (d < 0.0f) ? 0.0f : (d > 1.0f ? 1.0f : d);
            const std::uint8_t gray = static_cast<std::uint8_t>((1.0f - clamped) * 255.0f);
            row[x * 3u + 0u] = gray;
            row[x * 3u + 1u] = gray;
            row[x * 3u + 2u] = gray;
        }
        std::fwrite(row.data(), 1, row.size(), file);
    }
    std::fclose(file);
    return true;
}
} // namespace

void ModernPath::prepare_shadow_params(const std::vector<DrawGeometry>& items,
                                       const FrameInput& input)
{
    if (!shadow_map_ || !shadow_map_->valid() || input.context == nullptr)
    {
        return;
    }

    // 光**传播方向** = -(表面→光源)。`light_params[8..11]` = 表面→光源（见 light_params.h）。
    asg::vec3 to_light{input.light_params[8], input.light_params[9], input.light_params[10]};
    if (asg::length(to_light) < 1e-6f)
    {
        return; // 本帧没有有向光 ⇒ 不做阴影（留空，主 pass 也不会采样）
    }
    const asg::vec3 direction = asg::normalize(to_light) * -1.0f;

    // 场景中心/半径：用各 draw item 的世界平移做近似（单级阴影图要覆盖整个可见场景）。
    asg::vec3 center{0.0f, 0.0f, 0.0f};
    std::size_t counted = 0;
    for (const DrawGeometry& item : items)
    {
        center = center + asg::vec3{item.world.value[3][0], item.world.value[3][1], item.world.value[3][2]};
        ++counted;
    }
    if (counted == 0)
    {
        return;
    }
    center = center * (1.0f / static_cast<float>(counted));

    // 半径**不能**钳到 1.0：小模型（如 ToyCar，整体半径 ~0.05）会被缩成一个点，
    // 阴影图看着"空白"（实测非背景像素仅 0.09%）。这里按"到中心的最大距离 × 1.5"取，
    // 再留一个极小的下限防止单物体场景退化成 0。
    float radius = 0.01f;
    for (const DrawGeometry& item : items)
    {
        if (item.geometry == nullptr)
        {
            continue;
        }
        // ① 几何自身半径（局部空间 AABB 到原点最远距离，按 Geometry* 缓存一次）
        float local_radius = 0.0f;
        if (const auto found = shadow_geometry_radius_.find(item.geometry);
            found != shadow_geometry_radius_.end())
        {
            local_radius = found->second;
        }
        else
        {
            if (const auto positions = item.geometry->vertex_array.cast<asg::Vec3Array>();
                positions != nullptr)
            {
                for (std::size_t v = 0; v < positions->size(); ++v)
                {
                    const asg::vec3 p = (*positions)[v];
                    local_radius = std::max(local_radius, asg::length(p));
                }
            }
            shadow_geometry_radius_.emplace(item.geometry, local_radius);
        }
        // ② 世界缩放：取三个基向量长度的最大值
        const float sx = asg::length(asg::vec3{item.world.value[0][0], item.world.value[0][1], item.world.value[0][2]});
        const float sy = asg::length(asg::vec3{item.world.value[1][0], item.world.value[1][1], item.world.value[1][2]});
        const float sz = asg::length(asg::vec3{item.world.value[2][0], item.world.value[2][1], item.world.value[2][2]});
        const float world_radius = local_radius * std::max(sx, std::max(sy, sz));
        // ③ 到中心的世界距离 + 自身半径
        const asg::vec3 offset{item.world.value[3][0] - center.x, item.world.value[3][1] - center.y,
                               item.world.value[3][2] - center.z};
        radius = std::max(radius, asg::length(offset) + world_radius);
    }
    radius *= 1.05f; // 一点余量，避免贴边裁剪

    ShadowExtent extent;
    extent.radius = radius;
    const asg::mat4 vp = shadow_view_proj(direction, center, extent);
    shadow_view_proj_ = vp;

    // 诊断（`ASG_SHADOW_DEBUG=1`）：打出正交范围与矩阵关键元素 —— 用来判断
    // "ref 恒 ≥ 1" 到底是矩阵算错，还是 shader 侧读到的不是这一份。
    if (std::getenv("ASG_SHADOW_DEBUG") != nullptr)
    {
        static int logged = 0;
        if (logged < 3)
        {
            ++logged;
            asg::info("[shadow][dbg] dir=({:.3f},{:.3f},{:.3f}) center=({:.3f},{:.3f},{:.3f}) r={:.3f}",
                      direction.x, direction.y, direction.z, center.x, center.y, center.z, radius);
            asg::info("[shadow][dbg] vp[0][0]={:.5f} vp[1][1]={:.5f} vp[2][2]={:.5f} vp[3][2]={:.5f}",
                      vp.value[0][0], vp.value[1][1], vp.value[2][2], vp.value[3][2]);
            const DrawGeometry& first = items.front();
            asg::info("[shadow][dbg] item0 world t=({:.3f},{:.3f},{:.3f})",
                      first.world.value[3][0], first.world.value[3][1], first.world.value[3][2]);
        }
    }
    // 上传前**转置**：我们数学库的 `A * B` 语义与 HLSL `mul(M, v)` 的期望相反
    //（单个 `world` 矩阵没事 —— 主路径 `mul(g_world, p)` 是对的；但 `proj * view`
    //  与 `vp * world` 这类**乘积**内存布局是转置的）。不转置的表现见下方 MVP 注释。
    // ⚠️ **不转置**：实测转置后阴影图变空（mul(M, v) 配我们的列主序布局是对的）。
    // 踩过的弯路：曾以为是乘积矩阵方向问题，把 vp / mvp 转置上传 ⇒ 阴影图整个空掉。
    shadow_map_->update_frame_params(input.context, reinterpret_cast<const float*>(&vp),
                                     radius * 2.0f);

    std::vector<float> mvps;
    mvps.reserve(items.size() * 16u);
    // ⚠️ 上传前**转置** `vp * world`：实测我们数学库的 `operator*` 得到的是**乘积的转置**
    //（地板 world 是单位矩阵，`vp * I` 竟然不等于 `vp`）⇒ 阴影趟写进去的深度平面与主 pass
    // 采样用的 `vp` 不是同一个平面，表现为"地板在自己视锥内整片假阴影"（半空间状分界）。
    for (const DrawGeometry& item : items)
    {
        const asg::mat4 mvp = vp * item.world;
        const auto* values = reinterpret_cast<const float*>(&mvp);
        mvps.insert(mvps.end(), values, values + 16);
    }
    shadow_map_->update_object_mvp(input.context, mvps.data(),
                                   static_cast<std::uint32_t>(items.size()));
}

void ModernPath::record_shadow_pass(Diligent::IDeviceContext* ctx,
                                    const std::vector<DrawGeometry>& items)
{
    if (!shadow_map_ || !shadow_map_->valid() || ctx == nullptr)
    {
        return;
    }
    Diligent::IShaderResourceBinding* srb = shadow_map_->srb();
    Diligent::ITextureView* dsv = shadow_map_->dsv();
    if (srb == nullptr || dsv == nullptr)
    {
        return;
    }

    // `ObjectMvp` 改为**逐 draw 换缓冲指针**（见 `ShadowMap::update_object_mvp`）：
    // 不再需要在帧首做一次 range 绑定。
    ctx->SetRenderTargets(0, nullptr, dsv, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->ClearDepthStencil(dsv, Diligent::CLEAR_DEPTH_FLAG, 1.0f, 0,
                           Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->SetPipelineState(shadow_map_->pso());

    const float size = static_cast<float>(shadow_map_->size());
    Diligent::Viewport viewport{0.0f, 0.0f, size, size, 0.0f, 1.0f};
    ctx->SetViewports(1, &viewport, 0, 0);
    // ⚠️ 视口之外**还必须设 scissor**：第二趟现在跑在主 pass 之前，没有可继承的裁剪矩形，
    // DG 会在 `PrepareForDraw()` 断言（实测）。主 pass 之后跑的旧版本恰好继承到了，故没暴露。
    Diligent::Rect shadow_scissor{0, 0, static_cast<Diligent::Int32>(shadow_map_->size()),
                                  static_cast<Diligent::Int32>(shadow_map_->size())};
    ctx->SetScissorRects(1, &shadow_scissor, 0, 0);
    // 不设 scissor：本 DG 版本的 `IDeviceContext` 没有 `SetScissors`（主路径同样只设视口），
    // 默认裁减矩形即整个靶。

    // 诊断：`ASG_SHADOW_SKIP=i` 把第 i 个 draw item **排除在阴影趟之外**（不写进深度图）。
    // 用途：判定"地板自阴影"是否来自它自己 —— 跳过地板后若 acne 消失，就说明问题在
    // "同一表面的 ref 与 tex 不相等"，而不是投影/矩阵。
    static const int skip_index = [] {
        const char* value = std::getenv("ASG_SHADOW_SKIP");
        return value != nullptr ? std::atoi(value) : -1;
    }();

    for (std::size_t i = 0; i < items.size(); ++i)
    {
        const DrawGeometry& item = items[i];
        if (static_cast<int>(i) == skip_index)
        {
            continue;
        }
        if (item.geometry == nullptr || item.geometry->vertex_array == nullptr)
        {
            continue;
        }
        Diligent::IBuffer* vb = geometry_cache_->find_interleaved(*item.geometry);
        if (vb == nullptr)
        {
            continue; // 本帧未准备（分帧额度挡住）⇒ 与主 pass 一致地跳过
        }
        const Diligent::Uint64 vb_offset = 0;
        ctx->SetVertexBuffers(0, 1, &vb, &vb_offset,
                              Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                              Diligent::SET_VERTEX_BUFFERS_FLAG_NONE);

        // **每项一个 SRB**（`ObjectMvp` 在建 SRB 时就绑到该项缓冲）⇒ 逐 draw 只切 SRB，
        // 不再对同一个变量做逐 draw 改写（实测那条路第一个 draw 会残留上一帧的绑定）。
        Diligent::IShaderResourceBinding* item_srb = shadow_map_->srb_at(i);
        if (item_srb == nullptr)
        {
            continue;
        }
        ctx->CommitShaderResources(item_srb, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

        if (item.geometry->indices != nullptr && item.geometry->indices->data_available())
        {
            Diligent::IBuffer* index_buffer = geometry_cache_->ensure_index(item.geometry->indices.get());
            if (index_buffer == nullptr)
            {
                continue;
            }
            ctx->SetIndexBuffer(index_buffer, 0, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            Diligent::DrawIndexedAttribs attribs;
            attribs.IndexType = item.geometry->indices->value_size() == sizeof(std::uint16_t)
                                    ? Diligent::VT_UINT16
                                    : Diligent::VT_UINT32;
            attribs.NumIndices = static_cast<Diligent::Uint32>(item.geometry->indices->value_count());
            ctx->DrawIndexed(attribs);
        }
        else
        {
            Diligent::DrawAttribs attribs;
            attribs.NumVertices =
                static_cast<Diligent::Uint32>(item.geometry->vertex_array->value_count());
            ctx->Draw(attribs);
        }
    }

    // 交还给主 pass：下一帧主 pass 自己会 SetRenderTargets，这里只需解绑深度靶。
    ctx->SetRenderTargets(0, nullptr, nullptr, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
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

    // v7 `V7.8` **GPU 调试标记**（profiler markers）：在帧内关键段插 `InsertDebugLabel`，
    // RenderDoc / Nsight 抓帧时这些名字会出现在事件流里（定位"这一帧的阴影趟到底跑没跑"）。
    // 默认关闭 ⇒ 一次调用都不发（零开销）。DG 这版只提供**点标记**，没有 begin/end 作用域，
    // 故用"段名前缀"表达归属（`asg/prep`、`asg/shadow` …）。
    const auto marker = [this, ctx = input.context](const char* label) {
        if (!gpu_markers_ || ctx == nullptr)
        {
            return;
        }
        ctx->InsertDebugLabel(label);
        // 一次性证据（本机没有 RenderDoc 时的**可自动化**替代）：证明这条路径真的执行到了。
        // 门禁用它做 `PASS_REGULAR_EXPRESSION`，否则"开了 markers 但一个标签都没发"会被静默放过。
        static bool announced = false;
        if (!announced)
        {
            announced = true;
            asg::info("[markers][{}] GPU debug labels enabled (asg/prep, asg/shadow, asg/sky)",
                      bench_label_);
        }
    };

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
    marker("asg/sky");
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
                                    texture_cache_->find_srv_linear(clearcoat_image(geometry)),
                                    texture_cache_->find_srv_linear(clearcoat_roughness_image(geometry)),
                                    texture_cache_->find_srv_linear(specular_image(geometry)),
                                    texture_cache_->find_srv(specular_color_image(geometry)),
                                    texture_cache_->find_srv_linear(clearcoat_normal_image(geometry)),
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
                // v7 `V7.5`：蒙皮档也是**独立 PSO** ⇒ 它的 SRB 必须预热，
                // 否则录制期 `material_srb(Pass::Record)` 未命中 ⇒ 该 draw 被**静默跳过**（网格消失）。
                if (item.skeleton != nullptr && item.instancing == nullptr && shader_name(geometry).empty())
                {
                    if (auto* skinned_pso = pipeline_->pso_skinned(two_sided, transparent))
                    {
                        prewarm_material_srb(path, skinned_pso, geometry);
                    }
                }
                if (item.instancing != nullptr && shader_name(geometry).empty())
                {
                    prewarm_material_srb(path, pipeline_->pso_instanced(two_sided, transparent), geometry);
                    // v7 `V7.2`：GPU 剔除档是**又一份 PSO**（SSBO 驱动 VS）⇒ 其 SRB 也要预热，
                    // 否则录制期 `material_srb(Pass::Record)` 未命中 ⇒ 该 draw 被跳过。
                    if (gpu_cull_enabled_)
                    {
                        if (auto* ssbo_pso = pipeline_->pso_instanced_ssbo(two_sided, transparent))
                        {
                            prewarm_material_srb(path, ssbo_pso, geometry);
                        }
                    }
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

    // 阶段 1e（v7 `V7.2`）：**GPU 剔除** —— 建/复用实例 SSBO + 可见缓冲 + args，并在**立即 context**
    // 上 dispatch cull + args（形态 A：cull 与 draw 同 context ⇒ 无需跨 context 同步/无 fence 停顿）。
    prepare_gpu_cull(items, input.view_proj);

    // v7 `V7.5` 阶段 1f：蒙皮 —— 收集关节世界矩阵 → 算蒙皮矩阵 → 上传 SSBO（立即 context）。
    marker("asg/prep");
    prepare_skinning(view, items);

    // v7 `V7.10` 色调映射参数（帧级 16B；`tone_map_ == 0` 时 PS 逐位原样返回 ⇒ 零扰动）。
    // 放在录制之前、立即 context 上：所有录制路径共享同一份参数。
    pipeline_->update_tonemap(input.context, tone_map_, exposure_, white_point_);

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
        // v7 阴影 S3：`ShadowFrame` 必须在**主 pass 录制之前**上传（DYNAMIC 缓冲未 Map 就引用
        // 会触发 `DvpVerifyDynamicAllocation` 断言）。
        // 第二趟总开关（保留成常量便于临时关闭排查；默认开启，只在 `shadow_map_size_ > 0` 时跑）。
        constexpr bool k_shadow_pass_enabled = true;
        if (shadow_map_ && input.draw_items != nullptr)
        {
            prepare_shadow_params(*input.draw_items, input);

            // v7 阴影 `S3`：**第二趟必须在本帧主 pass 之前**。
            // 之前放在主 pass 之后 ⇒ 主 pass 采样的是**上一帧**的阴影图，而 `light_view_proj`
            // 用的是**本帧**的 —— 只要场景有任何变化（相机/模型转动），两者就对不上，
            // 表现为"整片落在阴影里"，只能靠把 bias 调到 ~10 个纹素才勉强不黑（实测）。
            if (k_shadow_pass_enabled && shadow_map_size_ > 0 && shadow_map_->valid())
            {
                marker("asg/shadow");
                record_shadow_pass(input.context, *input.draw_items);
                // 阴影趟内部切到 depth-only 靶并解绑，这里**必须切回主靶**：
                // 否则后续主 pass 的 draw 会落在"没有 render pass"的状态（Vulkan 断言）。
                input.context->SetRenderTargets(1, &rtv, dsv,
                                                Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            }

            // 采样前**显式**把阴影图转到 SHADER_RESOURCE（DSV/SRV 双用，不能只依赖自动转换）。
            shadow_map_->transition_to_readable(input.context);

            // ---- CPU 侧对账（`ASG_SHADOW_DEBUG=1`）----
            // 直接算"世界原点"在光空间的 uv/深度，再去阴影图里读该位置的深度：
            //   · 两者一致 ⇒ 写图与矩阵自洽，问题在 shader 侧的 ref 计算；
            //   · 两者不一致 ⇒ 写图用的变换与 `vp` 不是同一个（MVP 路径有问题）。
            if (std::getenv("ASG_SHADOW_DEBUG") != nullptr && shadow_map_size_ > 0)
            {
                static int traced = 0;
                if (traced < 2)
                {
                    ++traced;
                    std::vector<float> depth;
                    if (shadow_map_->read_depth(input.context, depth))
                    {
                        const auto size = shadow_map_->size();
                        const asg::vec3 probes[3] = {asg::vec3{0.0f, 0.0f, 0.0f},
                                                     asg::vec3{1.5f, 0.0f, 0.0f},
                                                     asg::vec3{0.0f, 0.0f, 1.5f}};
                        for (const asg::vec3& p : probes)
                        {
                            const asg::vec4 clip =
                                shadow_view_proj_ * asg::vec4{p.x, p.y, p.z, 1.0f};
                            const float ndc_z = clip.z / clip.w;
                            const float u = (clip.x / clip.w) * 0.5f + 0.5f;
                            const float v = (clip.y / clip.w) * 0.5f + 0.5f;
                            const auto px = static_cast<std::uint32_t>(
                                std::min(std::max(u, 0.0f), 1.0f) * static_cast<float>(size - 1u));
                            const auto py = static_cast<std::uint32_t>(
                                std::min(std::max(v, 0.0f), 1.0f) * static_cast<float>(size - 1u));
                            const float d_direct = depth[static_cast<std::size_t>(py) * size + px];
                            const float d_flip =
                                depth[static_cast<std::size_t>(size - 1u - py) * size + px];
                            asg::info("[shadow][dbg] p=({:.1f},{:.1f},{:.1f}) ndc_z={:.4f} uv=({:.3f},{:.3f}) "
                                      "map={:.4f} map_flip={:.4f}",
                                      p.x, p.y, p.z, ndc_z, u, v, d_direct, d_flip);
                        }
                    }
                }
            }
        }

        input.context->SetPipelineState(pipeline_->pso(/*double_sided=*/true));
        Diligent::IPipelineState* current_pso = pipeline_->pso(/*double_sided=*/true);
        // 逐块：**先写该块**（必须早于引用它的任何 Commit），再录该块的 draw。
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

    // v7 阴影：导出阴影图（`ASG_SHADOW_DUMP=<path.bmp>`，近=白）。**读取会 WaitForIdle**，
    // 故只在调试时调用；此时本帧第二趟已在主 pass 之前完成，内容是本帧的。
    if (shadow_map_size_ > 0 && shadow_map_ && shadow_map_->valid())
    {
        {
            {
                if (const char* dump = std::getenv("ASG_SHADOW_DUMP"); dump != nullptr && *dump != '\0')
                {
                    std::vector<float> depth;
                    if (shadow_map_->read_depth(input.context, depth))
                    {
                        dump_depth_bmp(dump, depth, shadow_map_->size());
                        asg::info("[shadow][{}] dumped to {}", bench_label_, dump);
                    }
                }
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

// v7 `V7.2`：GPU 剔除的每实例组资源（键 = `InstancingNode*`；数据静态时只建一次）。
struct ModernPath::GpuCullResources
{
    Diligent::RefCntAutoPtr<Diligent::IBuffer> instance_buffer;   // 每实例 3×vec4
    Diligent::RefCntAutoPtr<Diligent::IBufferView> instance_srv;  // `g_instances`
    Diligent::RefCntAutoPtr<Diligent::IBuffer> visible_buffer;    // [0..N-1] 索引 + [N] 计数
    Diligent::RefCntAutoPtr<Diligent::IBufferView> visible_uav;   // cull 的 `g_out`
    Diligent::RefCntAutoPtr<Diligent::IBufferView> visible_srv;   // args 的 `g_count`
    // ⚠️ args 必须**两块缓冲**：args CS 要写 UAV，而绘制要 `BIND_INDIRECT_DRAW_ARGS`——两者
    // **不能同时挂在同一块**（D3D12 实测 "Failed to create Buffer"）⇒ 写完 `CopyBuffer`。
    Diligent::RefCntAutoPtr<Diligent::IBuffer> args_uav_buffer;  // 5×uint（UAV，CS 写）
    Diligent::RefCntAutoPtr<Diligent::IBufferView> args_uav;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> args_buffer;      // 5×uint（INDIRECT_DRAW_ARGS，GPU 读）
    asg::ref_ptr<ComputePass> cull_pass;
    asg::ref_ptr<ComputePass> args_pass;
    GpuCullData data{};
    std::uint32_t instance_count = 0u;
    std::uint32_t index_count = 0u;
};

const GpuCullData* ModernPath::gpu_cull_of(const InstancingNode* node) const
{
    if (node == nullptr)
    {
        return nullptr;
    }
    const auto it = gpu_cull_cache_.find(node);
    // ⚠️ 必须判 `it->second`：创建失败的条目会以 null 留在表里（下一次循环重建），直接解引用就是段错误。
    return (it != gpu_cull_cache_.end() && it->second != nullptr) ? &it->second->data : nullptr;
}

void ModernPath::prepare_gpu_cull(const std::vector<DrawGeometry>& items, const asg::mat4& view_proj)
{
    if (!gpu_cull_enabled_ || device_ == nullptr || context_ == nullptr)
    {
        return;
    }

    // 视锥平面：与 CPU 剔除**共用同一份提取**（`maths/frustum.h`）。
    // 约定写死 Reverse-Z + ZeroToOne（近平面 = r2、远平面 = r3 - r2）——
    // 别再在这里另写一份，否则 GPU 与 CPU 的视锥会分叉。
    const std::array<asg::vec4, 6> planes = asg::dfrustum::from_view_proj(view_proj).to_vec4();

    for (const DrawGeometry& item : items)
    {
        if (item.instancing == nullptr || item.geometry == nullptr || item.geometry->indices == nullptr)
        {
            continue; // 只支持**索引**几何（`DrawIndexedIndirect`）
        }
        const std::uint32_t count = item.instancing->instance_count();
        if (count == 0u)
        {
            continue;
        }

        auto& slot = gpu_cull_cache_[item.instancing];
        if (slot == nullptr)
        {
            auto res = std::make_unique<GpuCullResources>();
            res->instance_count = count;
            res->index_count = static_cast<std::uint32_t>(item.geometry->indices->value_count());

            // ① 实例数据（每实例 3×vec4）→ SRV
            const auto instance_data = build_instance_gpu_data(*item.instancing);
            if (instance_data == nullptr)
            {
                continue;
            }
            Diligent::BufferDesc ib;
            ib.Name = "asg.gpu_cull.instances";
            ib.Size = instance_data->data_size();
            ib.Usage = Diligent::USAGE_IMMUTABLE;
            ib.BindFlags = Diligent::BIND_SHADER_RESOURCE;
            ib.Mode = Diligent::BUFFER_MODE_STRUCTURED;
            ib.ElementByteStride = static_cast<Diligent::Uint32>(instance_data->stride());
            Diligent::BufferData ib_init;
            ib_init.pData = instance_data->data_pointer();
            ib_init.DataSize = instance_data->data_size();
            device_->CreateBuffer(ib, &ib_init, &res->instance_buffer);
            if (!res->instance_buffer)
            {
                continue;
            }
            Diligent::BufferViewDesc iv;
            iv.Name = "asg.gpu_cull.instances.srv";
            iv.ViewType = Diligent::BUFFER_VIEW_SHADER_RESOURCE;
            res->instance_buffer->CreateView(iv, &res->instance_srv);
            if (!res->instance_srv)
            {
                continue;
            }

            // ② 可见列表 + 计数（N + 8 个 uint）
            Diligent::BufferDesc vb;
            vb.Name = "asg.gpu_cull.visible";
            vb.Size = (static_cast<Diligent::Uint64>(count) + 8u) * sizeof(std::uint32_t);
            vb.Usage = Diligent::USAGE_DEFAULT;
            vb.BindFlags = Diligent::BIND_UNORDERED_ACCESS | Diligent::BIND_SHADER_RESOURCE;
            vb.Mode = Diligent::BUFFER_MODE_STRUCTURED;
            vb.ElementByteStride = sizeof(std::uint32_t);
            device_->CreateBuffer(vb, nullptr, &res->visible_buffer);
            if (!res->visible_buffer)
            {
                continue;
            }
            Diligent::BufferViewDesc uv;
            uv.Name = "asg.gpu_cull.visible.uav";
            uv.ViewType = Diligent::BUFFER_VIEW_UNORDERED_ACCESS;
            res->visible_buffer->CreateView(uv, &res->visible_uav);
            Diligent::BufferViewDesc sv;
            sv.Name = "asg.gpu_cull.visible.srv";
            sv.ViewType = Diligent::BUFFER_VIEW_SHADER_RESOURCE;
            res->visible_buffer->CreateView(sv, &res->visible_srv);
            if (!res->visible_uav || !res->visible_srv)
            {
                continue;
            }

            // ③ indirect args —— **两块**：UAV 一份（CS 写）+ INDIRECT_DRAW_ARGS 一份（绘制读），
            // 每帧 `CopyBuffer` 搬 20 字节。单块同时挂两个标志在 D3D12 上建不出来（实测）。
            Diligent::BufferDesc ab;
            ab.Name = "asg.gpu_cull.args_uav";
            ab.Size = 5u * sizeof(std::uint32_t);
            ab.Usage = Diligent::USAGE_DEFAULT;
            ab.BindFlags = Diligent::BIND_UNORDERED_ACCESS;
            ab.Mode = Diligent::BUFFER_MODE_STRUCTURED;
            ab.ElementByteStride = sizeof(std::uint32_t);
            device_->CreateBuffer(ab, nullptr, &res->args_uav_buffer);
            if (!res->args_uav_buffer)
            {
                continue;
            }
            Diligent::BufferViewDesc av;
            av.Name = "asg.gpu_cull.args.uav";
            av.ViewType = Diligent::BUFFER_VIEW_UNORDERED_ACCESS;
            res->args_uav_buffer->CreateView(av, &res->args_uav);
            if (!res->args_uav)
            {
                continue;
            }
            Diligent::BufferDesc db;
            db.Name = "asg.gpu_cull.args";
            db.Size = 5u * sizeof(std::uint32_t);
            db.Usage = Diligent::USAGE_DEFAULT;
            db.BindFlags = Diligent::BIND_INDIRECT_DRAW_ARGS;
            device_->CreateBuffer(db, nullptr, &res->args_buffer);
            if (!res->args_buffer)
            {
                continue;
            }

            // ④ 两趟 compute
            res->cull_pass = ComputePass::create_internal(device_, context_, "asg_cull_cs.hlsl", false);
            res->args_pass = ComputePass::create_internal(device_, context_, "asg_indirect_args_cs.hlsl", false);
            if (!res->cull_pass || !res->args_pass)
            {
                asg::error("[gpu_cull] compute pass 创建失败 ⇒ 本实例组退回逐实例属性档");
                continue;
            }

            res->data.instance_data_srv = res->instance_srv;
            res->data.visible_srv = res->visible_srv;
            res->data.args_buffer = res->args_buffer;
            res->data.instance_count = count;
            slot = std::move(res);
        }

        GpuCullResources& res = *slot;

        // 每帧：计数清零（`[N]`）→ cull → args
        const std::uint32_t zero = 0u;
        context_->UpdateBuffer(res.visible_buffer,
                               static_cast<Diligent::Uint64>(res.instance_count) * sizeof(std::uint32_t),
                               sizeof(std::uint32_t), &zero, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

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
        cull_params.instance_count = res.instance_count;
        if (!res.cull_pass->bind_uav_view(res.visible_uav, "g_out")
            || !res.cull_pass->bind_srv_view(res.instance_srv, "g_in")
            || !res.cull_pass->bind_uniform(&cull_params, sizeof(cull_params), "CullParams")
            || !res.cull_pass->dispatch((res.instance_count + 63u) / 64u, 1, 1))
        {
            asg::error("[gpu_cull] cull dispatch 失败 ⇒ 本组退回属性档");
            gpu_cull_cache_.erase(item.instancing);
            continue;
        }

        struct ArgsParams
        {
            std::uint32_t count_index;
            std::uint32_t index_count;
            std::uint32_t start_index;
            std::uint32_t base_vertex;
        };
        const ArgsParams args_params{res.instance_count, res.index_count, 0u, 0u};
        const bool args_ok = res.args_pass->bind_uav_view(res.args_uav, "g_out")
                             && res.args_pass->bind_srv_view(res.visible_srv, "g_count")
                             && res.args_pass->bind_uniform(&args_params, sizeof(args_params), "IndirectParams")
                             && res.args_pass->dispatch(1, 1, 1);
        if (!args_ok)
        {
            asg::error("[gpu_cull] args dispatch 失败 ⇒ 本组退回属性档");
            gpu_cull_cache_.erase(item.instancing);
        }
        else
        {
            // UAV 缓冲 → INDIRECT_DRAW_ARGS 缓冲（同 context，命令流有序 ⇒ 无需 fence）。
            context_->CopyBuffer(res.args_uav_buffer, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                                 res.args_buffer, 0, 5u * sizeof(std::uint32_t),
                                 RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        }
    }
}

// ===== v7 `V7.5`：蒙皮（关节矩阵上传 + 查询）=====
//
// 为什么在**帧首**做（而不是 `draw_item` 里）：`draw_item` 跑在 worker/deferred context 上，
// 在那里 `UpdateBuffer` 是数据竞争。评审明确要求上传落在"帧首 + 立即 context"。
namespace
{
// v7 `V7.5` 诊断开关：`ASG_NO_SKIN=1` 完全关掉蒙皮（与 `video` 无关，只用于判据）。
// 用途 = **绑定姿态恒等门**：绑定姿态下 `M_j = inv(mesh)·joint·IBM = I` ⇒ 开/关蒙皮必须逐像素相同；
// 而动画时刻下必须不同（否则说明蒙皮根本没作用到顶点上）。
[[nodiscard]] bool skin_disabled() noexcept
{
    return std::getenv("ASG_NO_SKIN") != nullptr;
}
} // namespace

void ModernPath::prepare_skinning(const View& view, const std::vector<DrawGeometry>& items)
{
    if (skin_disabled())
    {
        return;
    }
    bool any_skinned = false;
    for (const DrawGeometry& item : items)
    {
        if (item.skeleton != nullptr)
        {
            any_skinned = true;
            break;
        }
    }
    if (!any_skinned)
    {
        return;
    }

    // 关节世界矩阵：**独立一趟**收集（递归里的掩码剪枝会跳过"不可见但仍是关节"的节点，
    // 实例化展开档也会把实例 TRS 折进 world，二者都不适合给关节用）。
    std::unordered_map<const MatrixTransform*, asg::mat4> joint_worlds;
    collect_transform_worlds(view, joint_worlds);

    for (const DrawGeometry& item : items)
    {
        if (item.skeleton == nullptr || item.geometry == nullptr)
        {
            continue;
        }
        const Skeleton& skeleton = item.skeleton->skeleton;
        if (skeleton.joint_count() == 0u)
        {
            continue;
        }

        std::vector<asg::mat4> joint_world;
        joint_world.reserve(skeleton.joint_count());
        for (const MatrixTransform* joint : skeleton.joints)
        {
            const auto found = joint_worlds.find(joint);
            joint_world.push_back(found != joint_worlds.end() ? found->second : asg::mat4{});
        }

        // `M_j = inverse(mesh_world) · joint_world_j · IBM_j`（顶点留在网格局部空间 ⇒ shader 契约不变）。
        const std::vector<asg::mat4> matrices = skin_matrices(skeleton, joint_world, item.world);
        joint_scratch_.clear();
        append_joint_rows(matrices, joint_scratch_);
        const std::size_t bytes = joint_scratch_.size() * sizeof(float);
        if (bytes == 0u)
        {
            continue;
        }

        JointBuffer& entry = joint_buffers_[item.skeleton];
        if (entry.buffer == nullptr || entry.joints < matrices.size())
        {
            Diligent::BufferDesc desc;
            desc.Name = "asg.skin.joints";
            desc.Size = bytes;
            // 每帧都变 ⇒ 必须 `USAGE_DEFAULT`（不能用实例缓冲那种 IMMUTABLE）。
            desc.Usage = Diligent::USAGE_DEFAULT;
            desc.BindFlags = Diligent::BIND_SHADER_RESOURCE;
            desc.Mode = Diligent::BUFFER_MODE_STRUCTURED;
            desc.ElementByteStride = static_cast<Diligent::Uint32>(sizeof(float) * 4u);
            device_->CreateBuffer(desc, nullptr, &entry.buffer);
            entry.srv.Release();
            if (entry.buffer != nullptr)
            {
                Diligent::BufferViewDesc srv_desc;
                srv_desc.ViewType = Diligent::BUFFER_VIEW_SHADER_RESOURCE;
                srv_desc.ByteWidth = static_cast<Diligent::Uint32>(bytes);
                entry.buffer->CreateView(srv_desc, &entry.srv);
            }
            entry.joints = matrices.size();
        }
        if (entry.buffer != nullptr)
        {
            context_->UpdateBuffer(entry.buffer, 0, bytes, joint_scratch_.data(),
                                   Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        }
    }
}

Diligent::IBufferView* ModernPath::joint_srv_of(const SkeletonData* skeleton) const
{
    if (skeleton == nullptr)
    {
        return nullptr;
    }
    const auto found = joint_buffers_.find(skeleton);
    return (found != joint_buffers_.end()) ? found->second.srv.RawPtr() : nullptr;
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
    // v7 `V7.2`：GPU 剔除载荷优先取本路径的每帧缓存（`prepare_gpu_cull` 产出）。
    const GpuCullData* gpu_cull = item.gpu_cull;
    if (gpu_cull == nullptr && item.instancing != nullptr)
    {
        gpu_cull = gpu_cull_of(item.instancing);
    }
    Diligent::IBuffer* instance_buffer = nullptr;
    Diligent::IPipelineState* pso = nullptr;
    if (instanced)
    {
        if (!shader_name(geometry).empty())
        {
            return false;
        }
        if (gpu_cull != nullptr)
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
    else if (item.skeleton != nullptr && !skin_disabled() && shader_name(geometry).empty())
    {
        // v7 `V7.5`：蒙皮档（`record_vs_skinned.hlsl`）。建失败 ⇒ 回退非蒙皮档：
        // 表现为"停在绑定姿态"，而不是整块消失。
        pso = pipeline_->pso_skinned(two_sided, transparent);
        if (pso == nullptr)
        {
            pso = pipeline_->pso(two_sided, transparent);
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
                                texture_cache_->find_srv_linear(clearcoat_image(geometry)),
                                texture_cache_->find_srv_linear(clearcoat_roughness_image(geometry)),
                                texture_cache_->find_srv_linear(specular_image(geometry)),
                                texture_cache_->find_srv(specular_color_image(geometry)),
                                texture_cache_->find_srv_linear(clearcoat_normal_image(geometry)),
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
    if (gpu_cull != nullptr)
    {
        if (auto* var = srb->GetVariableByName(Diligent::SHADER_TYPE_VERTEX, "g_instances"))
        {
            var->Set(gpu_cull->instance_data_srv);
        }
        if (auto* var = srb->GetVariableByName(Diligent::SHADER_TYPE_VERTEX, "g_visible"))
        {
            var->Set(gpu_cull->visible_srv);
        }
    }

    // v7 `V7.5`：蒙皮档的关节矩阵（DYNAMIC 变量，必须在 `CommitShaderResources` **之前**设）。
    if (item.skeleton != nullptr && !skin_disabled())
    {
        if (Diligent::IBufferView* joints = joint_srv_of(item.skeleton))
        {
            if (auto* var = srb->GetVariableByName(Diligent::SHADER_TYPE_VERTEX,
                                                   shader_contract::k_joint_matrices))
            {
                var->Set(joints);
            }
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
        if (gpu_cull != nullptr && gpu_cull->args_buffer != nullptr)
        {
            Diligent::DrawIndexedIndirectAttribs indirect;
            indirect.pAttribsBuffer = gpu_cull->args_buffer;
            indirect.AttribsBufferStateTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
            indirect.DrawCount = 1;
            indirect.DrawArgsOffset = 0;
            // ⚠️ `IndexType` **必须**设（DG 的 `VerifyDrawIndexedIndirectAttribs` 只接受 VT_UINT16/VT_UINT32）。
            indirect.IndexType = geometry.indices->value_size() == sizeof(std::uint16_t) ? VT_UINT16 : VT_UINT32;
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

        // 逐块：**先写该块**再录该块的 draw。本 worker 的块序列独立，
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