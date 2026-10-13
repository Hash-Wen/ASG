#pragma once

#include <cstdint>

namespace asg
{

// ---------------------------------------------------------------------------
// RenderSettings
//
// 渲染设置（值类型）：渲染靶级别、由 RenderEngine 拥有的配置。当前只有 MSAA 采样数，
// 将来"引擎级渲染设置"膨胀时的收纳位（对齐 vsg::WindowTraits 的承载方式）。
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
};

} // namespace asg
