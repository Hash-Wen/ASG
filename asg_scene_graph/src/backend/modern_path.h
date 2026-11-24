#pragma once

// 现代端渲染路径（v4 F.2b）：per-draw uniform 槽 + 独立纹理 + per-material SRB。
//
// 顶点只含 pos/uv/color/normal（stride 44）：世界矩阵 / 法线矩阵 / 材质主色 / 自发光系数 / slice
// 走 `StructuredBuffer` 槽——每帧先把本路径的槽一次性写好（`UpdateBuffer`），再用
// `SetBufferOffset` 让每 draw 指向自己的槽。贴图走 `TextureCache` 的**独立纹理**（含 CPU mip 链），由 per-material SRB
// 直接绑定（含 `Material.sampler`），GL 后端不走本路径（见 GlCompatPath）。
//
// 分叉判定只在 create_render_path 一处。

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <asg/backend/compute_pass.h>
#include <asg/maths/mat4.h>

// v7 `V7.5`：骨架（只用到指针 ⇒ 前向声明，避免把节点头链拉进本文件）。
namespace asg
{
struct SkeletonData;
}

#include "Common/interface/RefCntAutoPtr.hpp"
#include "dg_context.h"
#include "draw_item.h"
#include "geometry_cache_modern.h"
#include "ibl_cache.h"
#include "shadow_map.h"
#include "modern_pipeline.h"
#include "render_path.h"
#include "texture_cache.h"

namespace Diligent
{
struct IDeviceContext;
struct IPipelineState;
struct IRenderDevice;
struct IShaderResourceBinding;
struct ISampler;
struct Rect;
struct Viewport;
} // namespace Diligent

namespace asg
{
namespace backend
{

class ModernPath final : public RenderPath
{
public:
    // dg_context：构造期交接（device/worker contexts 观察指针；device 生命周期归 RenderEngine）。
    explicit ModernPath(const DgContext& dg_context);
    ~ModernPath() override;

    bool create() override;
    bool render_frame(View& view, const FrameInput& input) override;
    void report_bench() override;

    // 一次提交画 N 个实例（v6 `V6.5` 步 2，路线 A）：本路径有实例率顶点槽（槽 1）+ 单列实例化 PSO
    // （`record_instanced.hlsl` 的内置 VS 合成 `T·R·S`）⇒ 收集层对 `InstancingNode` 收**一个**
    // 绘制项带逐实例数据（而非展开成 N 项）。`GlCompatPath` 步 3 起**同样返回 `true`**（形态不同：
    // CPU 预乘矩阵整槽，见 `record_vs_gl_instanced.hlsl`；`planning/instancing.md` §14.4 `d`）。
    [[nodiscard]] bool supports_instancing() const noexcept override { return true; }

    // 转发到本路径的管线（ModernPipeline 持 user_psos_ / rejected_shaders_）。
    [[nodiscard]] UserShaderState user_shader_state(const std::string& shader_file) const override
    {
        return pipeline_ ? pipeline_->user_shader_state(shader_file) : UserShaderState::NotRequested;
    }

private:
    // 阶段 1：准备每 draw 的槽数据（共享填充 fill_draw_item；现代端用独立纹理，无需 slice）。
    void prepare_slot_data(const std::vector<DrawGeometry>& items, std::vector<DrawItemData>& out);

    // 阶段 2：单 draw 提交——取该材质的 SRB（独立纹理 + 采样器）→ 定位槽 (block, slot) →
    // Commit → 绑顶点/索引 → Draw。槽数据已由 write_slot_block 写好，本函数不再碰槽缓冲。
    // current_pso：调用方的「当前已绑定 PSO」（**每录制路径各自维护**）；仅当本 draw 所需
    // PSO 与它不同才下发 SetPipelineState——无自定义 shader 时全程只设一次，与改动前行为一致。
    bool draw_item(Diligent::IDeviceContext* ctx, size_t path_index, const DrawGeometry& item, size_t block,
                   size_t slot, Diligent::IPipelineState*& current_pso);

    // 并行录制：各 worker 在 deferred context 上先写自己的槽、再录制 [begin,end) 子集，
    // 主线程统一提交。
    void record_parallel(View& view, const FrameInput& input, const std::vector<DrawItemData>& slot_data,
                         const Diligent::Viewport& viewport, const Diligent::Rect& scissor);

    // ---------------------------------------------------------------------
    // v7 `V7.2`：**GPU 剔除**（形态 A —— cull / args / draw 都在**立即 context**，无跨 context 同步）。
    // 每帧录制之前：按 `InstancingNode*` 建/复用 GPU 资源，dispatch cull + args，填 `gpu_cull_cache_`。
    // 录制期 `draw_item` 只查缓存（`gpu_cull_of`）⇒ 命中则走 SSBO 驱动档 + `DrawIndexedIndirect`。
    // ⚠️ GL 不走本路径（`GlCompatPath` 无此结构）。
    // ---------------------------------------------------------------------
    struct GpuCullResources;
    void prepare_gpu_cull(const std::vector<DrawGeometry>& items, const asg::mat4& view_proj);
    [[nodiscard]] const GpuCullData* gpu_cull_of(const InstancingNode* node) const;

    // v7 阴影 `S2b-2`：算本帧的光视图投影并上传（帧级，一次）。
    void prepare_shadow_params(const std::vector<DrawGeometry>& items, const FrameInput& input);
    // 第二趟：把所有 draw item 画进阴影图（depth-only）。复用主路径的槽偏移 ⇒ 世界矩阵同源。
    void record_shadow_pass(Diligent::IDeviceContext* ctx, const std::vector<DrawGeometry>& items);

    // v7 `V7.5` 蒙皮：每帧**帧首**（立即 context）算好关节矩阵并上传 SSBO。
    // 关节世界矩阵用**独立一趟**遍历收集（递归里的掩码剪枝会跳过"不可见但仍是关节"的节点）。
    void prepare_skinning(const View& view, const std::vector<DrawGeometry>& items);
    // 录制期只查（worker 线程安全：帧首已建好，之后只读）。
    [[nodiscard]] Diligent::IBufferView* joint_srv_of(const SkeletonData* skeleton) const;

    // 每骨架一份关节矩阵缓冲（矩阵自由布局：每关节 4 个 float4 = 4 行）。
    struct JointBuffer
    {
        Diligent::RefCntAutoPtr<Diligent::IBuffer> buffer;
        Diligent::RefCntAutoPtr<Diligent::IBufferView> srv;
        std::size_t joints = 0;
    };
    std::map<const SkeletonData*, JointBuffer> joint_buffers_;
    std::vector<float> joint_scratch_;

    Diligent::IRenderDevice* device_ = nullptr;
    RenderTargetDesc target_desc_{};
    // IBL（v5 G3）：烘焙三张图用的**主上下文**（观察指针；烘焙是一次性主线程操作，
    // 不参与每帧录制，故与 worker_contexts_ 分开）。
    Diligent::IDeviceContext* context_ = nullptr;

    // v6 V6.3 M3a：CPU 准备的并行派发件（观察指针，生命周期归 RenderEngine；可为 nullptr ⇒
    // 退化为串行）。用于**主线程预热段**把顶点打包摊到 worker（同帧汇合）。
    PrepPool* prep_pool_ = nullptr;

    // v6 V6.3 M3b：分帧额度（每帧最多新建几个未命中资源；`0` = 不限 = 现状）。构造期从
    // `DgContext` 抄一份（同 `prep_pool_` 的做法 —— 它在引擎初始化时定死，不需要每帧入口）。
    // 语义与兜底呈现见 `RenderSettings::upload_budget_per_frame` / `planning/mt_upload.md` §16。
    std::uint32_t upload_budget_per_frame_ = 0;

    // worker 并行录制用的 deferred contexts（构造期 addref 保存）。
    std::vector<Diligent::RefCntAutoPtr<Diligent::IDeviceContext>> worker_contexts_;

    // F.2b：独立纹理（含 CPU mip 链）+ per-material SRB（绑定纹理/采样器/MVP/灯参/槽缓冲）。
    std::unique_ptr<TextureCache> texture_cache_;
    std::unique_ptr<GeometryCacheModern> geometry_cache_;
    std::unique_ptr<ModernPipeline> pipeline_;

    // IBL（v5 G3）：三张全局预计算图（irradiance / prefiltered / BRDF LUT）。**帧级一次绑定**
    // ——它们不随材质/draw 变化，故与现代端 per-material SRB 只是"每个 SRB 多绑同样的指针"。
    std::unique_ptr<IblCache> ibl_cache_;

    // v7 阴影（`S2b`）：`shadow_map_size_ > 0` 时才建（默认 0 = 关闭 ⇒ 零扰动构造性成立）。
    // 生命周期归本路径；设备指针来自 `DgContext`（同其它缓存）。
    std::unique_ptr<ShadowMap> shadow_map_;
    // 本帧的光视图投影（prepare_shadow_params 写入，调试对账用）。
    asg::mat4 shadow_view_proj_{};
    std::uint32_t shadow_map_size_ = 0;

    // v7 `V7.10` 色调映射（0 = 关闭；默认关闭 ⇒ PS 里逐位原样返回 ⇒ 零扰动）。
    std::uint32_t tone_map_ = 0;
    float exposure_ = 1.0f;
    float white_point_ = 3.0f;

    // v7 `V7.8`：GPU 调试标记（`RenderSettings::gpu_markers`；默认 false = 一次调用都不发）。
    bool gpu_markers_ = false;
    // 逐几何的**局部包围半径**（首次按顶点数组算 AABB，之后复用）。
    // 只用世界平移估半径会让"所有物体都堆在原点"的小模型退化成 0 ⇒ 阴影图全白。
    std::map<const Geometry*, float> shadow_geometry_radius_;
    // IBL 专用采样器（linear + clamp + 三线性 mip，= 管线的默认采样器）。**主线程 create() 里取**
    // 并存指针：录制期直接复用，避免在 worker 上触发采样器缓存的首次写入（见 sampler() 缓存语义）。
    // 不能复用材质采样器：材质可能是 repeat，而 cube/LUT 必须 clamp（否则环境边缘出现接缝）。
    // 生命周期归 pipeline_ 的采样器缓存。
    Diligent::ISampler* ibl_sampler_ = nullptr;

    bool initialized_ = false;
    bool slot_overflow_reported_ = false;

    // v7 `V7.2`：GPU 剔除 —— 开关（`ASG_GPU_CULL=1` 时开；默认关 ⇒ 零扰动）+ 每实例组资源缓存。
    bool gpu_cull_enabled_ = false;
    std::map<const InstancingNode*, std::unique_ptr<GpuCullResources>> gpu_cull_cache_;

    // [bench] ASG_BENCH=1 时统计每帧「渲染提交主体」CPU 耗时（不含 vsync/Present）。
    bool bench_ = false;
    std::string bench_label_;
    double bench_ms_ = 0.0;
    std::uint32_t bench_frames_ = 0;
};

} // namespace backend
} // namespace asg
