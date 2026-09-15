#pragma once

// backend 私有共享：interleaved 顶点布局常量（pos+uv+color+normal+slice 单 vertex buffer）。
// 对齐 DG 官方 Tutorial03 的单缓冲交错布局 + Tutorial05/09 的 texture array slice 属性，
// 绕开 DG GL 后端多 BufferSlot attribute 绑定 bug 与 per-draw 换纹理缺陷。
//
// stride 与各 attribute offset 在 scene_pipeline（PSO InputLayout，AUTO offset 隐式对齐）
// 与 geometry_cache（ensure_interleaved_buffer 打包）两处共用，不得漂移。
// 顶点格式（E.4 起含 normal；F.2b/A.4/G2 逐次追加）：pos vec3(0,12B) + uv vec2(12,8B) +
// color vec3(20,12B) + normal vec3(32,12B) + slice float(44,4B) + emissive_slice float(48,4B) +
// emissive vec3(52,12B) + params vec4(64,16B) + pbr vec2(80,8B) + mr_slice float(88,4B) = stride 92。

#include <cstdint>

namespace pls
{

inline constexpr std::uint32_t k_vertex_stride = 92; // 12+8+12+12+4+4+12+16+8+4（见上）
inline constexpr std::uint32_t k_pos_offset = 0;
inline constexpr std::uint32_t k_uv_offset = 12;
inline constexpr std::uint32_t k_color_offset = 20;
inline constexpr std::uint32_t k_normal_offset = 32;
inline constexpr std::uint32_t k_slice_offset = 44;
// v4 F.2b：emissive 走同一套折入路线（DG GL 无 per-draw 重放）——自发光贴图的 slice 与
// 自发光系数都折进顶点（系数为逐几何常量，按顶点冗余表达，与 GL 的 attribute 惯例一致）。
inline constexpr std::uint32_t k_emissive_slice_offset = 48;
inline constexpr std::uint32_t k_emissive_offset = 52;
// v4 F.4 收尾（验证实例）：自定义参数同样折进顶点（ATTRIB7，float4）——
// 代价 = **+16B/顶点**（stride 64 → 80），这正是 R4 要实测的数字。
inline constexpr std::uint32_t k_params_offset = 64;
// v5 G2：PBR metallic/roughness（ATTRIB8，float2，stride 80 → 88）。
// 代价 = **+8B/顶点**；与 F.4 的 float4（+16B）相比，per-draw 标量在 GL 端的成本是
// 「每个值 +4B/顶点」——PBR 参数继续变多时须按 verification/uniform_cost.md 的口径先算后加。
inline constexpr std::uint32_t k_pbr_offset = 80;
// v5 G2 收尾：MR 贴图 slice（ATTRIB9，float，stride 88 → 92）。GL 端不重放绑定，故与
// base/emissive 同路线折进顶点；代价 = **+4B/顶点**（per-draw 标量在 GL 端的成本口径见
// verification/uniform_cost.md）。现代端**不折**（独立纹理 + per-material SRB，零成本）。
inline constexpr std::uint32_t k_mr_slice_offset = 88;

// ---------------------------------------------------------------------------
// 现代端布局（v4 F.2a）：pos + uv + color + normal，stride 44。
// 世界矩阵、材质主色、纹理 slice **不折入顶点**，改走 per-draw uniform 槽（见 draw_item.h）
// —— 顶点缓冲可跨实例共享（缓存键不含矩阵值），材质/变换变化不再触发顶点重打。
// offset 与上面一致（0/12/20/32），仅无 slice 字段、stride 更小。
// ---------------------------------------------------------------------------
inline constexpr std::uint32_t k_modern_vertex_stride = 44; // 12(pos) + 8(uv) + 12(color) + 12(normal)

} // namespace pls
