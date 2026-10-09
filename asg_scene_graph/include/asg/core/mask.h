#pragma once

#include <cstdint>

namespace asg
{

// ---------------------------------------------------------------------------
// 位掩码类型（对照 vsg::Mask）：64 位掩码，作为场景图节点可见性等位标志的
// 载体，后续 Switch 节点以 Mask 控制子节点开合。
// 原版为 vsg::Mask = uint64_t + MASK_OFF/MASK_ALL（UPPER_CASE constexpr），
// 按 asg 规范（constexpr 用 snake_case）整改为 mask_off / mask_all。
// ---------------------------------------------------------------------------

using Mask = uint64_t;

// 全 0 掩码：不匹配任何位（如 Switch 中关闭全部子节点）。
constexpr Mask mask_off = 0ull;

// 全 1 掩码：匹配所有位（如 Switch 中打开全部子节点）。
constexpr Mask mask_all = ~mask_off;

// **资产级可见性位**（bit0）：glTF `KHR_node_visibility.visible` 的落点 ——
//   本位 = 1 ⇔ `visible: true`（规范默认值 ⇒ 写侧**不写**该扩展）；本位 = 0 ⇔ 写出
//   `visible: false`（隐藏该节点**及其整棵子树** —— 与 asg 的递归前剪枝同义，见 inherit.h）。
// ⚠️ 其余 63 位是**运行时**语义（多视图 / 多趟并行：主视图 / 阴影视图 / 拾取视图各一位），
//   glTF 里**无标准落点** ⇒ 不落盘（`planning/target_format_mapping.md` §2.3）。
constexpr Mask mask_visible = 1ull;

// 掩码相交判定 —— **可见性剪枝的统一判据**（任一位同时为 1 ⇒ true）。
// 剪枝处的表达式一律走本函数，避免 `(a & b) != mask_off` 散落多处后语义漂移
// （现使用者：`Inherit::accept` 的掩码门、`backend/scene_collect.h` 的两条
// 手工递归）。
constexpr bool mask_intersects(Mask lhs, Mask rhs) noexcept
{
    return (lhs & rhs) != mask_off;
}

} // namespace asg
