#pragma once

#include <cstdint>

namespace asg
{

// ---------------------------------------------------------------------------
// RenderSettings
//
// 渲染设置（值类型）：渲染靶级别、由 RenderEngine 拥有的配置。当前有 MSAA 采样数
// （`V6.4`）与 CPU 准备并行度（`V6.3` `M3a`），也是"引擎级渲染设置"膨胀时的收纳位
//（对齐 vsg::WindowTraits 的承载方式）。
//
// 为什么在 state 域而非 app 域：
//   - 该类型的**消费方是 backend 域**（`RenderEngine::initialize*` 的形参、PSO 的
//     SmplDesc 来源），而 app 域**依赖** backend 域（`window_traits.h` include
//     `render_engine.h`）⇒ 放进 app 会造成方向倒置（backend → app）。
//   - 它本身是零依赖纯数据（同 vsg/state 下的 MultisampleState），backend / app 都可就近取用。
//
// 单一真源：本结构只做**携带**（`WindowTraits::render_settings` / `initialize_offscreen`
// 形参）；实际生效值（能力协商后的结果）存放在 `RenderEngine::Impl` 内，见 V6.4 的 `M3`。
// ---------------------------------------------------------------------------
struct RenderSettings
{
    // MSAA 采样数：1 = 关闭（默认，零扰动）。
    // 只支持 1 / 4 两档（`V6.4` `M2`，DG 官方口径）；落不到的档位由引擎能力协商回落并告警。
    uint32_t sample_count = 1;

    // CPU 准备的并行度（v6 `V6.3` `M3a`）：把**纯数据的资源准备**（顶点交错 / 世界矩阵与材质
    // 折入顶点 / 纹理 mip 链 / 缩放打包）摊给后台 worker，**同帧汇合**（GPU 创建仍在渲染线程）。
    //   `0` = 自动（硬件并发数 − 1，上限 8）—— **默认**，`M3a` 的收益默认生效；
    //   `1` = 禁用并行（准备在渲染线程串行跑，= `M3a` 之前的旧行为）—— 供 A/B 对照；
    //   `N` = 强制 N 个 worker。
    // ⚠️ worker 只做纯数据，绝不碰图形设备（GL 的 `glGen*` 需要 current context，见
    // `planning/mt_upload.md` §9）；`--stream 0`（无未命中）时**不建池、不起线程** ⇒ 零扰动。
    uint32_t prep_workers = 0;
};

} // namespace asg
