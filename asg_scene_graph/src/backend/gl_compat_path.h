#pragma once

// GL 兼容路径（v4 F.2 分叉后的「第二实现」）：attribute 折入 + 单 Texture2DArray + 单 SRB。
//
// 本类是把 E3-s-b 回退路线（DG GL 不按 draw 重放任何 per-draw 变化，见
// docs/troubleshooting/gl_backend.md §8.3/§8.5）**整体搬入**的容器，行为与搬运前一致：
// 世界矩阵/材质主色/slice 全部折进顶点属性，纹理打包单 Texture2DArray，draw 间零绑定切换。
//
// 现代端走 ModernPath（per-draw uniform 槽 + 独立纹理）；两条路径共用共享层
// （collect_draw_items / fill_draw_item / pack_light_params），只在这里分道（roadmap_v4 MD1）。

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Common/interface/RefCntAutoPtr.hpp"
#include <asg/backend/compute_pass.h> // v7 M3：GPU 剔除的两趟 compute
#include "draw_item.h"
#include "draw_item_slots.h"
#include "dg_context.h"
#include "geometry_cache.h"
#include "ibl_cache.h"
#include "render_path.h"
#include "scene_pipeline.h"
#include "texture_array.h"

namespace asg
{
class Geometry;
} // namespace asg

namespace Diligent
{
struct IDeviceContext;
struct IPipelineState;
struct IRenderDevice;
struct IShaderResourceBinding;
struct Rect;
struct Viewport;
} // namespace Diligent

namespace asg
{
namespace backend
{

class GlCompatPath final : public RenderPath
{
public:
    // dg_context：构造期交接（device/worker contexts 观察指针；device 生命周期归 RenderEngine）。
    explicit GlCompatPath(const DgContext& dg_context);
    ~GlCompatPath() override;

    bool create() override;
    bool render_frame(View& view, const FrameInput& input) override;
    void report_bench() override;

    // 转发到本路径的管线（ScenePipeline 持 t1_psos_ / rejected_shaders_）。
    [[nodiscard]] UserShaderState user_shader_state(const std::string& shader_file) const override
    {
        return pipeline_ ? pipeline_->user_shader_state(shader_file) : UserShaderState::NotRequested;
    }

    // v6 `V6.5` **步 3**：GL 端实例化旁路已落地 ⇒ 收集层**不再展开**（`record_traversal.cpp` 按本值
    // 决定落法）。旁路形态 = 顶点缓冲**不折入任何世界矩阵**（`world = 单位`，与既有路径同一份打包
    // 代码的退化输入）+ 逐实例 `parent · T · R · S` 走**槽 1 的 4×3 矩阵整槽**（48 B/实例，
    // 用满 GL 的 3 个属性余量）+ **惰性**实例化 PSO + `DrawIndexed(NumInstances = N)`。
    // 为什么 GL 只能传"整槽矩阵"而现代端传 T/R/S：GL 没有 per-draw uniform 通道（不重放）⇒
    // 父级 `world` 无处可传。实测依据 = `verification/instancing.md` P7。
    [[nodiscard]] bool supports_instancing() const noexcept override { return true; }

private:
    // 单 draw：打包 interleaved 顶点缓冲（含世界矩阵烘焙）+ Commit SRB + DrawIndexed/Draw。
    bool draw_geometry(Diligent::IDeviceContext* ctx, Diligent::IShaderResourceBinding* srb,
                       const DrawGeometry& item, std::size_t slot_index);

    // 并行录制：各 worker 在 deferred context 上录制一个子集，主线程统一提交。
    void record_parallel(View& view, const FrameInput& input, const Diligent::Viewport& viewport,
                         const Diligent::Rect& scissor);

    // 材质着色程序解析（**主线程**，每帧录制前）：
    //   - `Material::shader` 为空 → 内置着色（走全局 PSO）；
    //   - 文件为 **T1 轨**（用户源 include 了 `asg_abi.hlsli`）→ 取/建独立 PSO（见 ScenePipeline::t1_pso_for）；
    //   - 其它（**T2 a/b**）→ GL **显式拒绝**：按 shader 名各告警一次并回退内置（T2 只覆盖 VK/D3D11/D3D12）。
    // 缓存记录 (shader 名, PSO)：材质运行期被换过时会重新解析。
    void resolve_material_psos(const FrameInput& input);

    // 该 draw 应使用的 T1 PSO；无（内置材质 / 被拒 / 名字已变）→ nullptr（调用方回退内置 PSO）。
    // worker 线程只读调用（缓存由主线程预热填充）。
    Diligent::IPipelineState* t1_pso_of(const DrawGeometry& item) const;

    Diligent::IRenderDevice* device_ = nullptr;
    // 渲染目标格式（PSO 的 RTV/DSV 格式来源，F.1 起与交换链解耦）。
    RenderTargetDesc target_desc_{};
    // IBL（v5 G3）：烘焙三张图用的**主上下文**（观察指针；一次性主线程操作）。
    Diligent::IDeviceContext* context_ = nullptr;

    // v6 V6.3 M3a：CPU 准备的并行派发件（观察指针，生命周期归 RenderEngine；可为 nullptr ⇒
    // 退化为串行）。只用于**预热段**把纯数据打包摊到 worker（同帧汇合）。
    PrepPool* prep_pool_ = nullptr;

    // worker 并行录制用的 deferred contexts（构造期 addref 保存，生命周期归本类）。
    std::vector<Diligent::RefCntAutoPtr<Diligent::IDeviceContext>> worker_contexts_;

    // backend 私有组件（生命周期随本类）。
    std::unique_ptr<TextureBank> texture_bank_;
    std::unique_ptr<GeometryCache> geometry_cache_;

    // v7 `M3`：**可见实例索引表**（`g_visible`）。
    // 现阶段 = 恒等表（0..N-1，CPU 写一次）；接入 compute 剔除后改由 cull CS 写。
    // 键 = `InstancingNode*`；`count` 变了就重建（实例数可变）。
    struct VisibleTable
    {
        Diligent::RefCntAutoPtr<Diligent::IBuffer> buffer;
        unsigned count = 0u;
    };
    std::unique_ptr<DrawItemSlots> draw_item_slots_;
    std::vector<DrawItemData> slot_data_;

    std::map<const asg::InstancingNode*, VisibleTable> visible_tables_;
    [[nodiscard]] Diligent::IBuffer* visible_table_for(const asg::InstancingNode& node);

    // ---------------------------------------------------------------------
    // v7 `M3`：**GPU 剔除**（GL 侧）。与 `ModernPath` 同构：
    //   每帧录制前 dispatch cull（`asg_cull_cs_gl.hlsl`）→ dispatch args（`asg_indirect_args_cs.hlsl`，
    //   **直接复用现代版**）→ `CopyBuffer`（args 的 UAV 缓冲 → INDIRECT 缓冲，**必须两块**）。
    //   录制期 `DrawIndexedIndirect`，实例数由 args（GPU 写）决定。
    // 开关 = `RenderSettings::gpu_cull`；关 ⇒ 走恒等表 + `DrawIndexed`（零扰动）。
    // ---------------------------------------------------------------------
    struct CullResources
    {
        Diligent::RefCntAutoPtr<Diligent::IBuffer> args_uav_buffer;   // 5×uint（CS 写）
        Diligent::RefCntAutoPtr<Diligent::IBufferView> args_uav;
        Diligent::RefCntAutoPtr<Diligent::IBuffer> args_buffer;       // 5×uint（INDIRECT_DRAW_ARGS）
        asg::ref_ptr<asg::ComputePass> cull_pass;
        asg::ref_ptr<asg::ComputePass> args_pass;
        unsigned count = 0u;
        unsigned index_count = 0u;
        bool ready = false;
    };
    std::map<const asg::InstancingNode*, CullResources> cull_;
    bool gpu_cull_enabled_ = false;
    void prepare_gpu_cull(const std::vector<DrawGeometry>& items, const asg::mat4& view_proj);
    [[nodiscard]] const CullResources* cull_of(const asg::InstancingNode* node) const;
    std::unique_ptr<ScenePipeline> pipeline_;

    // IBL（v5 G3）：三张全局预计算图。GL 端**不需要折进顶点**——它们全局唯一、不随 draw 变化，
    // 直接挂在帧级 SRB 上（与三个 Texture2DArray 同一条 `ScenePipeline::bind_texture` 路径），
    // 从而避开「DG GL 后端不按 draw 重放状态」这条约束（gl_backend.md §8.3/§8.5）。
    // 注意 cube **不能**进 Texture2DArray：GL 端它们以独立 `TextureCube` 绑定。
    std::unique_ptr<IblCache> ibl_cache_;

    bool initialized_ = false;

    // 已告警过的自定义 shader 名（避免每帧刷屏）。
    std::set<std::string> warned_shaders_;

    // per-geometry 的材质 PSO 条目（T1 用户 shader 或内置变体）。
    struct MaterialPso
    {
        std::string shader;             // 该几何当时的 `Material::shader`（空 = 内置）
        bool double_sided = true;       // 该几何当时的剔除模式（PSO 状态，见 material_util.h）
        asg::AddressMode address_mode = // 该几何当时的阵列寻址模式（同为 PSO 状态）
            asg::AddressMode::ClampToEdge;
        bool transparent = false;       // 该几何当时是否 BLEND（v6 批次 1 步骤 2；同为 PSO 状态）
        Diligent::IPipelineState* pso = nullptr;
    };
    // per-geometry 的材质 PSO：key = 几何（主线程预热填充，worker 只读）。
    // 存 shader 名 / double_sided / address_mode / transparent 是为了在材质运行期被改过时
    // **正确失效**（四者都是 PSO 状态维度，任一变化都必须换 PSO）。
    std::map<const asg::Geometry*, MaterialPso> t1_psos_;

    // [bench] ASG_BENCH=1 时统计每帧「渲染提交主体」CPU 耗时（不含 vsync/Present）。
    bool bench_ = false;
    std::string bench_label_;
    double bench_ms_ = 0.0;
    std::uint32_t bench_frames_ = 0;
};

} // namespace backend
} // namespace asg
