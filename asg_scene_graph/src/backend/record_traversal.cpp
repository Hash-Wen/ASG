// RecordTraversal 实现（v4 F.2 起为薄编排器）：
//
//   解析渲染目标 + 收集绘制项 + 打包帧粒度 MVP/灯参 → 交给 RenderPath（提交策略）执行。
//
// 「每 draw 可变状态如何送达 shader」的分叉只在 create_render_path（工厂）判定一处；
// 本文件不含任何 if (backend == GL) 分支（roadmap_v4 §3 MD1）。

#include <asg/backend/record_traversal.h>

#include <cstdio>
#include <cstdlib>
#include <limits>

#include <asg/app/camera.h>
#include <asg/app/view.h>
#include <asg/maths/mat4.h>

#include "dg_context.h"
#include "light_array.h"
#include "light_params.h"
#include "material_util.h" // v6 批次 1 步骤 2：uses_alpha_blend（透明队列判定）
#include "render_path.h"
#include "scene_collect.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/SwapChain.h"

#include <algorithm> // v6 批次 1 步骤 2：stable_partition / stable_sort（透明队列）
#include <cmath>
#include <memory>
#include <vector>

namespace asg
{

namespace
{
using namespace Diligent;

// v6 批次 1 步骤 2（BLEND 档）：**透明队列**——把 `alphaMode = BLEND` 的 draw 移到列表末尾，
// 并在其中按「离相机由远到近」排序。
//
// 为什么必须排序：BLEND 走的是「目标混合」，混合**不可交换** —— 只有先画远的、再画近的，
// 才能得到正确的叠加结果（近处的片挡在远处的片之上）。顺序反了画面就错，且**不报错**。
//
// 为什么放在这里（共享编排层，而不是两条路径各写一份）：
//   - 排序的输入是「场景序 + 相机」，与后端无关；两条路径、单/多线程提交都吃同一份 `draw_items`；
//   - 放在路径里 ⇒ 两次实现 + 两侧漂移（与 `collect_draw_items` 同一条纪律）；
//   - 不透明项**保持原相对顺序**（`stable_partition`）⇒ 既有场景的 draw 序、槽位分配逐位不变。
//
// ⚠️ 排序键 = **视空间到相机的距离**（不是"世界 z"，也不是 ND C 深度）：反深度约定下 NDC 的
//    大小关系与直觉相反，用距离最不容易搞反，且与投影参数无关。
// v7 `V7.3` 顺序探针：`ASG_DUMP_DRAW_ORDER=1` 时打印**最终提交序**并自检三条不变量。
//
// 为什么用环境变量而不是 CLI：本函数在库内部，`scene_diff` 的选项到不了这里；
// 环境变量对 `scene_diff` / `model_viewer` / `ctest` 一律有效（与 `ASG_BENCH` 同风格）。
//
// 断言（顺序错时**四端会一致地错**，像素对拍永远发现不了 ⇒ 只能靠序列断言）：
//   ① 不透明项必须全部先于透明项；
//   ② 同一段内 `bin` 单调不减；
//   ③ 同一 (段, bin) 内：透明按距离**递减**（远→近）。
void dump_draw_order(const View& view, const std::vector<backend::DrawGeometry>& items)
{
    if (std::getenv("ASG_DUMP_DRAW_ORDER") == nullptr)
    {
        return;
    }

    const std::size_t total = items.size();
    int violations = 0;

    const Camera* camera = view.camera().get();
    const mat4 view_matrix = (camera != nullptr) ? camera->view_transform() : mat4{};
    const auto distance_of = [&](const backend::DrawGeometry& item) {
        const vec3 view_pos = view_matrix * backend::sort_origin(item);
        return std::sqrt(view_pos.x * view_pos.x + view_pos.y * view_pos.y + view_pos.z * view_pos.z);
    };

    bool seen_transparent = false;
    std::int32_t last_bin = std::numeric_limits<std::int32_t>::min();
    float last_distance = std::numeric_limits<float>::max();
    std::size_t opaque = 0;
    std::size_t transparent = 0;

    for (std::size_t i = 0; i < total; ++i)
    {
        const backend::DrawGeometry& item = items[i];
        const bool blend = item.geometry != nullptr && backend::uses_alpha_blend(*item.geometry);
        const float distance = blend ? distance_of(item) : 0.0f;

        if (blend)
        {
            ++transparent;
            seen_transparent = true;
        }
        else
        {
            ++opaque;
            if (seen_transparent)
            {
                ++violations; // ① 不透明项出现在透明之后
            }
        }

        if (item.bin < last_bin)
        {
            ++violations; // ② bin 回退
        }
        if (item.bin != last_bin)
        {
            last_distance = std::numeric_limits<float>::max(); // 换 bin ⇒ 距离链重置
        }
        if (blend && item.bin == last_bin && distance > last_distance + 1e-4f)
        {
            ++violations; // ③ 同 bin 内透明不是远→近
        }
        last_bin = item.bin;
        last_distance = distance;

        std::fprintf(stderr, "[draw-order] %zu bin=%d value=%.3f blend=%d dist=%.3f\n", i,
                     static_cast<int>(item.bin), static_cast<double>(item.bin_value), blend ? 1 : 0,
                     static_cast<double>(distance));
    }

    // v7 `V7.3` 批 2 的**收益指标**：不透明段相邻项的「材质切换次数」。
    // 排序把同材质的 draw 聚在一起 ⇒ 这个数应该接近「不同材质数」而不是「draw 数」。
    // 用材质指针而非 PSO/SRB：收集层拿不到 PSO（见不透明排序的比较器注释），
    // 但同材质 ⇒ 同 SRB，是同一意图的可用代理。
    std::size_t material_switches = 0;
    const void* previous_material = nullptr;
    bool first_opaque = true;
    for (std::size_t i = 0; i < total; ++i)
    {
        const backend::DrawGeometry& item = items[i];
        if (item.geometry == nullptr || backend::uses_alpha_blend(*item.geometry))
        {
            continue; // 只看不透明段（透明段的键是距离，与材质无关）
        }
        const void* material = item.geometry->material.get();
        if (!first_opaque && material != previous_material)
        {
            ++material_switches;
        }
        first_opaque = false;
        previous_material = material;
    }

    std::fprintf(stderr,
                 "[draw-order] total=%zu opaque=%zu transparent=%zu violations=%d material_switches=%zu\n",
                 total, opaque, transparent, violations, material_switches);
}

void sort_transparent_to_back(const View& view, std::vector<backend::DrawGeometry>& items)
{
    const auto is_blend = [](const backend::DrawGeometry& item)
    {
        return item.geometry != nullptr && backend::uses_alpha_blend(*item.geometry);
    };
    const auto first_transparent =
        std::stable_partition(items.begin(), items.end(),
                              [&](const backend::DrawGeometry& item) { return !is_blend(item); });
    // v7 `V7.3`：**不透明段**按 (bin, value) 稳定排序（bin/value 全 0 ⇒ 与既有顺序逐位一致）。
    // 注意必须在下面那个"透明项不足则早退"之前执行，否则只含 0/1 个透明项的场景会漏排。
    std::stable_sort(items.begin(), first_transparent,
                     [](const backend::DrawGeometry& a, const backend::DrawGeometry& b) {
                         if (a.bin != b.bin)
                         {
                             return a.bin < b.bin;
                         }
                         if (a.bin_value != b.bin_value)
                         {
                             return a.bin_value < b.bin_value;
                         }
                         // v7 `V7.3` 第 2 批：同 (bin, value) ⇒ 按**材质**聚簇（SRB/PSO 复用）。
                         // DG `HnRenderPass` 是 `pPSO → SRB → pMaterial → id`；本层拿不到 PSO 对象，
                         // 材质指针是同一意图的可用代理。`stable_sort` ⇒ 材质也同者保持**收集序**。
                         const void* ma = (a.geometry != nullptr) ? a.geometry->material.get() : nullptr;
                         const void* mb = (b.geometry != nullptr) ? b.geometry->material.get() : nullptr;
                         return ma < mb;
                     });

    const auto count = static_cast<std::size_t>(items.end() - first_transparent);
    if (count < 2)
    {
        return; // 0/1 个透明项 ⇒ 顺序无意义（也不必取相机）
    }
    const Camera* camera = view.camera().get();
    const mat4 view_matrix = (camera != nullptr) ? camera->view_transform() : mat4{};

    // (bin, 距离, 下标) → **先 bin 升、同 bin 内由远到近** → 按序重排透明段。
    // v7 `V7.3`：bin 只在**透明段内部**生效（不能跨 alpha 段，见 `nodes/group.h` 注释）。
    struct TransparentKey
    {
        std::int32_t bin = 0;
        float distance = 0.0f;
        std::size_t index = 0;
    };
    std::vector<TransparentKey> keys;
    keys.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        const backend::DrawGeometry& item = *(first_transparent + static_cast<std::ptrdiff_t>(i));
        // 原点取法见 `scene_collect.h::sort_origin`：非实例化 = 世界矩阵平移分量（现状，逐位不变）；
        // 实例化 = 逐实例平移的聚合中心（一个 draw 覆盖 N 个位置 ⇒ 给它一个原点）。
        const vec3 world_origin = backend::sort_origin(item);
        const vec3 view_pos = view_matrix * world_origin;
        keys.push_back(TransparentKey{item.bin,
                                      std::sqrt(view_pos.x * view_pos.x + view_pos.y * view_pos.y +
                                                view_pos.z * view_pos.z),
                                      i});
    }
    std::stable_sort(keys.begin(), keys.end(), [](const TransparentKey& a, const TransparentKey& b) {
        if (a.bin != b.bin)
        {
            return a.bin < b.bin; // bin 升
        }
        return a.distance > b.distance; // 同 bin 内：远 → 近
    });

    std::vector<backend::DrawGeometry> sorted;
    sorted.reserve(count);
    for (const auto& key : keys)
    {
        sorted.push_back(*(first_transparent + static_cast<std::ptrdiff_t>(key.index)));
    }
    std::move(sorted.begin(), sorted.end(), first_transparent);
}
} // namespace

struct RecordTraversal::Impl
{
    // DG 设备/上下文/交换链：生命周期归 RenderEngine（经 DgContext 传入，观察不持有），
    // 用裸指针避免与 RenderEngine 的 RefCntAutoPtr double-free。
    IRenderDevice* device = nullptr;
    IDeviceContext* context = nullptr;
    ISwapChain* swap_chain = nullptr;

    // 固定渲染靶（观察指针，不持有）：非空 ⇒ 本帧渲染到它（F.1 离屏 / v6 `V6.4` 窗口 MSAA），
    // 否则每帧从交换链现取后备缓冲。见 DgContext::fixed_target 注释（含"不决定是否 Present"）。
    const backend::RenderTarget* fixed_target = nullptr;

    // 渲染路径（提交策略；构造期创建对象，资源在首个带 view 的帧惰性创建）。
    std::unique_ptr<backend::RenderPath> path;

    // 解析本帧渲染目标：有固定靶就用它（离屏 / 窗口 MSAA）；否则每帧现取交换链 back buffer
    //（resize 后自动跟随尺寸）。
    backend::RenderTarget resolve_target() const
    {
        if (fixed_target != nullptr)
        {
            return *fixed_target;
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
    impl_->fixed_target = dg_context.fixed_target;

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
    // 交换链尺寸：窗口 MSAA 档**也有固定靶**（自建多采样靶），但它仍要 Present 到交换链 ⇒
    // 不能因为"有固定靶"就跳过这里的 Resize。离屏档的交换链只有 GL 后端存在（DG 无「无窗口
    // 创建设备」API，见 create_opengl 注释），它不参与呈现，resize 它无害。
    // 固定靶本身由 RenderEngine 负责按新尺寸重建（就地改写，无需通知本类）。
    if (impl_->swap_chain != nullptr)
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
    // 两种目标来源至少要有一个：固定靶（F.1 离屏 / v6 V6.4 窗口 MSAA）或交换链（窗口模式）。
    if (impl_->fixed_target == nullptr && impl_->swap_chain == nullptr)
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
    // 多光源数组：与上面的单灯参**并列**，供 asg_pbr 的多灯循环。
    backend::pack_light_array(lights, input.light_array);

    // Scene Transform（ST1）：主线程收集「几何 + 世界矩阵」绘制项，一次遍历决定全帧 draw 序
    //（单线程与并行共用同一列表；MatrixTransform 局部矩阵在收集期累乘成世界矩阵）。
    // 实例化（v6 `V6.5` 步 2/3）：`InstancingNode` 的落法由**路径能力**决定 —— 不支持一次提交画
    // N 实例的路径在这里就**展开**成 N 个绘制项（步 3 起四端均支持 ⇒ 展开档只留给对拍基线）。
    // v8 B.3：LOD 选级上下文（有 camera + LookAt 才启用；否则收集器退化遍历，与接入前逐位不变）。
    backend::LodContext lod_context{};
    const backend::LodContext* lod_ptr = nullptr;
    // 视锥必须在本作用域内存活到 `collect_draw_items` 返回（`lod_context` 只存指针）。
    asg::dfrustum frustum{};
    if (const auto& camera = view->camera(); camera && camera->view_matrix())
    {
        if (const auto* look_at = camera->view_matrix()->cast<asg::LookAt>())
        {
            lod_context.eye = asg::dvec3{static_cast<double>(look_at->eye.x), static_cast<double>(look_at->eye.y),
                                         static_cast<double>(look_at->eye.z)};
            lod_context.screen_height =
                static_cast<double>(camera->viewport().height > 0 ? camera->viewport().height : 1080);
            lod_context.fov_y = static_cast<double>(camera->fovy());
            // CPU 视锥剔除：与 GPU 剔除共用同一份提取（Reverse-Z + ZeroToOne）。
            // ⚠️ 只给主 pass 传。阴影趟复用本帧 `draw_items` ⇒ 开阴影（`shadow_map_size > 0`）
            //    前必须改成独立采集，否则视野外的投射者会丢。
            frustum = asg::dfrustum::from_view_proj(input.view_proj);
            lod_context.frustum = &frustum;
            lod_ptr = &lod_context;
        }
    }
    std::vector<backend::DrawGeometry> draw_items;
    backend::collect_draw_items(*view, draw_items, mask_all, !impl_->path->supports_instancing(), lod_ptr);
    // v6 批次 1 步骤 2：透明项排到末尾并按远→近排序（不透明项保持原序 ⇒ 既有场景逐位不变）。
    sort_transparent_to_back(*view, draw_items);
    dump_draw_order(*view, draw_items); // v7 `V7.3` 顺序探针（`ASG_DUMP_DRAW_ORDER=1` 时生效）
    // v8 视锥剔除探针（`ASG_DUMP_CULL=1`）：剔除是否真的生效，只看这一个数字。
    // ⚠️ 每 60 帧打印一次 —— 每帧 `printf` 是同步 I/O，单这一项就能把帧率打到 10（有过先例）。
    if (std::getenv("ASG_DUMP_CULL") != nullptr)
    {
        static std::uint64_t cull_frame = 0;
        if (++cull_frame % 60 == 0)
        {
            std::printf("[cull] frame=%llu items=%zu culled_lod=%zu\n",
                        static_cast<unsigned long long>(cull_frame), draw_items.size(), lod_context.culled_lod);
        }
    }
    input.draw_items = &draw_items;

    return impl_->path->render_frame(*view, input);
}

} // namespace asg
