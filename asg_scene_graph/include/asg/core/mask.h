#pragma once

#include <cstdint>

namespace asg
{

// ---------------------------------------------------------------------------
// 位掩码类型（对照 vsg::Mask）：64 位掩码，作为场景图节点可见性等位标志的
// 载体，后续 Switch 节点以 Mask 控制子节点开合。
// 原版为 vsg::Mask = uint64_t + MASK_OFF/MASK_ALL（UPPER_CASE constexpr），
// 按 PLS 规范（constexpr 用 snake_case）整改为 mask_off / mask_all。
// ---------------------------------------------------------------------------

using Mask = uint64_t;

// 全 0 掩码：不匹配任何位（如 Switch 中关闭全部子节点）。
constexpr Mask mask_off = 0ull;

// 全 1 掩码：匹配所有位（如 Switch 中打开全部子节点）。
constexpr Mask mask_all = ~mask_off;

} // namespace asg
