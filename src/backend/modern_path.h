#pragma once

// 现代端渲染路径（v4 F.2b）：per-draw uniform 槽 + 独立纹理 + per-material SRB。
//
// 顶点只含 pos/uv/color/normal（stride 44）：世界矩阵 / 法线矩阵 / 材质主色 / 自发光系数 / slice
// 走 cbuffer DrawItem 槽——每帧先把本路径的槽一次性写好（Map），再用 SetBufferOffset 让每 draw
// 指向自己的槽。贴图走 `TextureCache` 的**独立纹理**（含 CPU mip 链），由 per-material SRB
// 直接绑定（含 `Material.sampler`），GL 后端不走本路径（见 GlCompatPath）。
//
// 分叉判定只在 create_render_path 一处。

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "Common/interface/RefCntAutoPtr.hpp"
#include "dg_context.h"
#include "draw_item.h"
#include "geometry_cache_modern.h"
#include "modern_pipeline.h"
#include "render_path.h"
#include "texture_cache.h"

namespace Diligent
{
struct IDeviceContext;
struct IPipelineState;
struct IRenderDevice;
struct IShaderResourceBinding;
struct Rect;
struct Viewport;
} // namespace Diligent

namespace pls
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

    Diligent::IRenderDevice* device_ = nullptr;
    RenderTargetDesc target_desc_{};

    // worker 并行录制用的 deferred contexts（构造期 addref 保存）。
    std::vector<Diligent::RefCntAutoPtr<Diligent::IDeviceContext>> worker_contexts_;

    // F.2b：独立纹理（含 CPU mip 链）+ per-material SRB（绑定纹理/采样器/MVP/灯参/槽缓冲）。
    std::unique_ptr<TextureCache> texture_cache_;
    std::unique_ptr<GeometryCacheModern> geometry_cache_;
    std::unique_ptr<ModernPipeline> pipeline_;

    bool initialized_ = false;
    bool slot_overflow_reported_ = false;

    // [bench] PLS_BENCH=1 时统计每帧「渲染提交主体」CPU 耗时（不含 vsync/Present）。
    bool bench_ = false;
    std::string bench_label_;
    double bench_ms_ = 0.0;
    std::uint32_t bench_frames_ = 0;
};

} // namespace backend
} // namespace pls
