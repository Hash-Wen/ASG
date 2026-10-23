#pragma once

// backend 私有共享：interleaved 顶点布局常量。
//
// ⚠️ **历史**：本文件曾同时描述**两条**布局 —— 现代端（per-draw 走 `DrawItem` cbuffer）
// 与已删除的 GL 兼容路径（per-draw 常量全部"折进顶点"，stride 一路涨到 **120 B**）。
// `M7` 收官后 GL 也走 `ModernPath`、旧路径连同 `GeometryCache` 一并移除，
// 那套 120 字节布局的常量（`k_vertex_stride` / `k_slice_offset` / `k_alpha_offset` /
// `k_occlusion_offset` / `k_normal_map_offset` / `k_instance_matrix_stride` 等）**已删除** ——
// 它们曾让"GL 属性额度已满 16"这种过时结论继续误导人（见 `planning/morph.md` §9.6）。
//
// 现在四端**共用同一套布局**，唯一真源就是下面的常量。

#include <cstdint>

namespace asg
{

// ---------------------------------------------------------------------------
// 现代端**逐顶点**布局：pos + uv + color + normal + joints + weights，stride 52。
//
// 世界矩阵、法线矩阵、材质主色、纹理参数**都不折进顶点**，改走 per-draw uniform 槽
// （见 `draw_item.h`）—— 顶点缓冲因此可跨实例共享（缓存键不含矩阵值），
// 材质/变换变化不再触发顶点重打。这正是旧 GL 路径与新路径的根本差别。
//
// 语义编号（`modern_pipeline.cpp` 的 `layout_elements` 必须与此一致）：
//   ATTRIB0 = pos(vec3) · ATTRIB1 = uv(vec2) · ATTRIB2 = color(vec3) · ATTRIB3 = normal(vec3)
//   ATTRIB8 = JOINTS_0(uint8×4) · ATTRIB9 = WEIGHTS_0(unorm8×4)
//   ⚠️ `ATTRIB4~7` 被**逐实例**元素占用，故蒙皮必须用 8/9。
//   「非归一化 UINT8 顶点属性四端可用」由 `instancing_probe` 的 P8 实证。
// ---------------------------------------------------------------------------
inline constexpr std::uint32_t k_pos_offset = 0;
inline constexpr std::uint32_t k_uv_offset = 12;
inline constexpr std::uint32_t k_color_offset = 20;
inline constexpr std::uint32_t k_normal_offset = 32;

// v7 `V7.5` 蒙皮：`JOINTS_0`（UINT8×4，4 B）+ `WEIGHTS_0`（UNORM8×4，4 B）⇒ stride 44 → **52**。
inline constexpr std::uint32_t k_modern_vertex_stride = 52;
inline constexpr std::uint32_t k_joints_offset = 44;
inline constexpr std::uint32_t k_weights_offset = 48;

// ---------------------------------------------------------------------------
// 现代端**逐实例**缓冲（槽 1，`INPUT_ELEMENT_FREQUENCY_PER_INSTANCE`，步进 1）：
// 逐实例 T(vec3, 12) + R(vec4, 16) + S(vec3, 12) + 颜色(vec3, 12) = **52 字节**。
// 颜色为空时打包成 (1,1,1) ⇒ 乘 1 ⇒ 逐位不变。
// 元素偏移 0 / 12 / 28 / 40 见 `modern_pipeline.cpp` 的 `instance_elements`。
// ---------------------------------------------------------------------------
inline constexpr std::uint32_t k_instance_stride = 52; // 12(T) + 16(R) + 12(S) + 12(颜色)

} // namespace asg
