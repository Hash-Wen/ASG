// backend 域内部私有头：强类型声明 Diligent 渲染资源交接。
//
// 仅供 src/backend/ 内的实现文件 include，不对外暴露（不进 include/asg/）。
// 用途：RenderEngine（持有 DG 设备/上下文/交换链）与 RecordTraversal（持有
// PSO/缓冲/纹理）之间传递强类型 DG 指针，避免公共头泄漏 Diligent 类型，同时
// 杜绝此前用裸 void* 强转的类型不安全问题。
//
// 本头只 include Diligent 的接口头（header-only 前向类型），不引入实现。

#pragma once

#include <cstdint>

#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/PipelineState.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/SwapChain.h"
#include "Graphics/GraphicsEngine/interface/TextureView.h"

namespace asg
{

namespace backend
{

// CPU 准备的并行派发件（定义见 prep_pool.h）。此处只前向声明 —— dg_context 是纯句柄传递结构。
class PrepPool;

// 渲染目标格式（PSO 的 RTVFormats/DSVFormat 来源）：窗口模式取交换链 desc，
// 离屏模式取离屏纹理格式。F.1（对拍基建）起 PSO 不再直接依赖 ISwapChain，
// 见 docs/planning/roadmap_v4.md §3 MD7。
struct RenderTargetDesc
{
    Diligent::TEXTURE_FORMAT color_format = Diligent::TEX_FORMAT_UNKNOWN;
    Diligent::TEXTURE_FORMAT depth_format = Diligent::TEX_FORMAT_UNKNOWN;
    // v6 V6.4（MSAA）：渲染目标采样数，PSO 的 `SmplDesc.Count` 与之**必须一致**（DG 会按
    // 错误处理不一致，不静默）。1 = 关闭（默认，零扰动）。由 RenderEngine 能力协商后写入。
    Diligent::Uint32 sample_count = 1;
};

// 一帧的渲染目标（视图 + 尺寸）：窗口 = 交换链当前 back buffer；离屏 = 离屏纹理。
// 由本结构传递、不持有所有权（生命周期归 RenderEngine / 交换链）。
struct RenderTarget
{
    Diligent::ITextureView* rtv = nullptr;
    Diligent::ITextureView* dsv = nullptr;
    Diligent::Uint32 width = 0;
    Diligent::Uint32 height = 0;
};

// v6 V6.3 M2（`docs/planning/mt_upload.md` §15 α）：渲染**阶段**的两态具名类型。
//
// 取代此前跨 TU 手工传递的 `bool create_if_missing`（`true` = 预热 / `false` = 录制）：
// 布尔字面量在调用点自证不了含义 —— 同一次 `render_frame` 里相隔十几行的"预热段 / 录制段"
// 可以互传错，而编译器帮不上忙（前车之鉴 = `modern_pipeline.cpp` 那句运行期
// `error("material SRB not prewarmed … draw skipped")`：漂移只能到运行期才被发现）。
//
// 具名类型带来两件事：① "传错阶段"在编译期就难以表达；② 管线在建资源的分支里可以
// `assert(pass == Pass::Prewarm)` —— 把"**录制期不得创建 GPU 资源**"这条硬约束
//（GL 上 worker 建资源必崩，见 §9）从注释变成可执行断言。
enum class Pass
{
    Prewarm, // 主线程预热：允许创建 GPU 资源（PSO / 纹理 / SRB），必须早于任何 worker 录制
    Record,  // 录制：只许命中缓存，**不得创建**（未命中 → 回退内置 PSO / 跳过该 draw）
};

} // namespace backend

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

    // 后端显示名（"D3D12"/"Vulkan"/"OpenGL"/"WebGPU"）：供 bench/日志等输出区分来源
    //（多窗口同进程共享 stdout 时，[record-bench] 需按后端标识归属）。
    const char* backend_name = "unknown";

    // E.1c：worker 并行录制用的 deferred contexts（仅 VK / D3D12，由 RenderEngine
    // 持有并传入观察指针数组；生命周期归 RenderEngine）。OpenGL / WebGPU 为 null/0。
    Diligent::IDeviceContext* const* worker_contexts = nullptr;
    Diligent::Uint32 num_worker_contexts = 0;

    // 渲染目标格式（PSO 创建用）：窗口 / 离屏两模式都由 RenderEngine 计算后传入。
    backend::RenderTargetDesc target_desc;

    // **固定渲染靶**（两处在用：F.1 离屏 / v6 `V6.4` 窗口 MSAA）：
    // 非空 ⇒ RecordTraversal 渲染到该靶，而不是每帧从交换链现取后备缓冲。
    // - **观察指针、不做值拷贝**：指向 `RenderEngine::Impl::fixed_target_`，其生存期覆盖
    //   RecordTraversal。窗口 resize 时 RenderEngine **就地改写**所指结构（不换地址）⇒
    //   RecordTraversal 不需要任何"更新靶"的入口。
    // - ⚠️ 本字段只决定"**画到哪**"，**不**决定"是否 Present"：Present 由 RenderEngine 自己记账
    //   （离屏不 Present；窗口 MSAA **仍要** Present 到交换链 —— 帧内先把多采样靶 resolve 过去）。
    const backend::RenderTarget* fixed_target = nullptr;

    // （v7 `M7` 起已**没有**路径分叉：GL 与其余三端共用 `ModernPath`。
    //   原来的 `legacy_gl` 字段恒为 false 且无人读 ⇒ 2026-10-23 清理删除；
    //   旧 `GlCompatPath`（attribute 折入式布局，stride 120）随之作废。）

    // v6 V6.3 M3a：CPU 准备的并行派发件（**观察指针**，生命周期归 RenderEngine 的 Impl；
    // 构造期由 `create_traversal` 装配，此时该对象已存在且析构时先于 device 停线程）。
    // 用途：路径的预热段把"纯数据的打包"摊到 worker 上（`parallel_for` = 同帧汇合，不做跨帧
    // 摊开 —— 那是 `M3b` 的分帧额度）。nullptr = 不可用（退化为串行，绝不丢工作）。
    // 四端通用：准备阶段不碰设备，与 GL 的"worker 不得建资源"（§9 ②）不冲突。
    backend::PrepPool* prep_pool = nullptr;

    // v6 V6.3 M3b：分帧额度（`RenderSettings::upload_budget_per_frame`；`0` = 不限 = 现状）。
    // **值类型**（同 `sync_interval`）—— 它在引擎初始化时定死，各路径构造时抄一份自己的成员即可。
    // 消费方 = 现代路径的预热段；**GL 路径显式忽略**（理由见 `render_settings.h` 的语义说明）。
    std::uint32_t upload_budget_per_frame = 0;

    // v7 阴影：阴影图边长（`RenderSettings::shadow_map_size`；`0` = 关闭 = 现状）。
    // 消费方 = 现代路径的 `create()`（建 `ShadowMap`）；默认 0 ⇒ 不建任何资源。
    std::uint32_t shadow_map_size = 0;

    // v7 `V7.10`：色调映射（`RenderSettings::{tone_map, exposure, white_point}`；
    // `tone_map = 0` = 关闭 = 现状，PS 里逐位原样返回）。
    std::uint32_t tone_map = 0;

    float exposure = 1.0f;
    float white_point = 3.0f;

    // v7 `V7.8`：GPU 调试标记开关（`RenderSettings::gpu_markers`；默认 false = 零开销）。
    bool gpu_markers = false;

    // v7 `V7.2`：**GPU 剔除**（`RenderSettings::gpu_cull`；`false` = 关闭 = 现状）。
    // 值类型（同 `upload_budget_per_frame`）—— 引擎初始化时定死，路径构造时抄一份自己的成员。
    // 消费方 = `ModernPath` **与** `GlCompatPath`（v7 `M3` 起 GL 也真剔除）。
    bool gpu_cull = false;

    // v7 `C20`：**每帧提交耗时统计**（`RenderSettings::bench`；原 `ASG_BENCH` 环境变量）。
    // 值类型，路径构造时抄一份自己的成员（同 `upload_budget_per_frame`）。`false` = 零开销。
    bool bench = false;
};

} // namespace asg
