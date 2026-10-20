#pragma once

#include <cstdint>

#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/BufferView.h"

namespace asg
{
namespace backend
{

// ---------------------------------------------------------------------------
// v7 `V7.2`：GPU 剔除载荷（现代三端；**GL 自 `M3` 起也产**，见 `GlCompatPath::prepare_gpu_cull`）。
//
// 由"预热段"（立即 context，形态 A：cull / args / draw 同一 context，无跨 context 同步）产出：
//   cull CS  → `visible`（[0..N-1] 可见索引 + [N] 计数）
//   args CS  → `args`（5×uint：DrawIndexedIndirect 参数）
// 录制期只读它：绑 `g_instances` / `g_visible` 两个 DYNAMIC 变量 + 用 `pso_instanced_ssbo` +
// `DrawIndexedIndirect`（可见实例数由 GPU 决定，CPU 不读回）。
//
// ⚠️ 指针是**观察指针**，生命周期归 `ModernPath` 的每帧缓存（`gpu_cull_cache_`）。
// ---------------------------------------------------------------------------
struct GpuCullData
{
    Diligent::IBufferView* instance_data_srv = nullptr; // `g_instances`（实例 SSBO 的 SRV 视图）
    Diligent::IBufferView* visible_srv = nullptr;       // `g_visible`（cull 输出）
    Diligent::IBuffer* args_buffer = nullptr;           // `DrawIndexedIndirect` 参数（5×uint）
    std::uint32_t instance_count = 0u;
};

} // namespace backend
} // namespace asg
