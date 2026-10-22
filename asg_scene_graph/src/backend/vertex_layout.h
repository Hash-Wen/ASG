#pragma once

// backend 私有共享：interleaved 顶点布局常量（pos+uv+color+normal+slice 单 vertex buffer）。
// 对齐 DG 官方 Tutorial03 的单缓冲交错布局 + Tutorial05/09 的 texture array slice 属性，
// 绕开 DG GL 后端多 BufferSlot attribute 绑定 bug 与 per-draw 换纹理缺陷。
//
// stride 与各 attribute offset 在 scene_pipeline（PSO InputLayout，AUTO offset 隐式对齐）
// 与 geometry_cache（ensure_interleaved_buffer 打包）两处共用，不得漂移。
// 顶点格式（E.4 起含 normal；F.2b/A.4/G2 逐次追加）：pos vec3(0,12B) + uv vec2(12,8B) +
// color vec3(20,12B) + normal vec3(32,12B) + slice float(44,4B) + emissive_slice float(48,4B) +
// emissive vec3(52,12B) + params vec4(64,16B) + pbr vec2(80,8B) + mr_slice float(88,4B) +
// alpha vec3(92,12B) + occlusion vec2(104,8B) + normal vec2(112,8B) = stride 120
//（v6 批次 3 步 1 遮蔽追加：slice + 强度**合并为一个 float2**，+8B/顶点；步 2 法线同款追加
//  slice + 强度合并的 float2，再 +8B/顶点；见 docs/planning/normal_ao.md §5 N5「合并」口径）。

#include <cstdint>

namespace asg
{

inline constexpr std::uint32_t k_vertex_stride = 120; // 12+8+12+12+4+4+12+16+8+4+12+8+8（见上）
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
// v6 批次 1「半透明」：半透明参数折进顶点（ATTRIB10；MASK 档 float2 → stride 92 → 100，
// 步骤 2 BLEND 档 float3 → stride 100 → 104，累计代价 = **+12B/顶点**）：
//   x = **有效 alpha 裁剪阈值**（`material_util.h::effective_alpha_cutoff`：非 MASK ⇒ 0
//       ⇒ shader 的 `clip(a - 0)` 永不触发 ⇒ 既有不透明场景**逐位不变**是构造性保证）；
//   y = **主色系数 alpha**（`base_color_factor.a`）—— glTF 语义 alpha = 贴图 .a × 系数 .a，
//       而 GL 端主色按 **RGB** 折入（ATTRIB2 是 float3，见 geometry_cache）⇒ 系数 alpha 无法
//       从既有通道取回，故必须随本通道下来。
//   z = **BLEND 开关**（`material_util.h::uses_alpha_blend` ⇒ 1.0）：PS 据此决定"输出真 alpha
//       （供 PSO 混合）还是恒 1.0"。与 x/y 同通道 ⇒ 只多 4B/顶点。
// ⚠️ 这是本仓**第二次**为"逐几何常量"付顶点带宽（前几次：params +16B、pbr +8B、mr_slice +4B）；
//    口径 = **每个 float 值 +4B/顶点**（见 verification/uniform_cost.md）。现代端**不折**
//    （per-draw 槽，零顶点成本）——两条路径的差就在这类字段上，对拍时留意。
inline constexpr std::uint32_t k_alpha_offset = 92;
// v6 批次 3 步 1「遮蔽」（glTF `occlusionTexture`）：slice + 强度**合并为一个 float2**（ATTRIB11，
// stride 104 → 112，+8B/顶点）—— 按 N5「合并」口径省一个属性位（GL 属性 11 → 12，DG 上限 16
// ⇒ 余 4）。两值语义：
//   x = **遮蔽贴图的 array slice**（`texture_array` 的 occlusion bank；无贴图 = 白层）；
//   y = **遮蔽强度**（`material_util.h::occlusion_factor`，规范默认 1.0）。
// PS 用法：**环境 / 间接光项**乘 `lerp(1, tex.r, y)`（直接光不乘，glTF 语义；对齐现代端
// record.hlsl:167-170）。无贴图 ⇒ 白层 `.r = 1` ⇒ 乘 1（浮点精确）⇒ 既有场景逐位不变。
inline constexpr std::uint32_t k_occlusion_offset = 104;
// v6 批次 3 步 2「法线」（glTF `normalTexture`，TBN `B` 路线）：slice + **有效强度**同样**合并为
// 一个 float2**（ATTRIB12，stride 112 → 120，+8B/顶点）—— 沿用 N5 的「合并」口径（GL 属性
// 12 → 13，DG 上限 16 ⇒ 余 3）。两值语义：
//   x = **法线贴图的 array slice**（`texture_array` 的 normal bank；无贴图 = 白层）；
//   y = **有效法线强度**（`material_util.h::effective_normal_scale`：**无贴图 ⇒ 0**）。
// PS 用法：`asg_tbn.hlsli::asg_normal_map(..., float2(2·tex.xy − 1, 2·tex.z − 1), y)`；
//   `y == 0`（无贴图 / 强度 0）⇒ 该函数**首行直接返回几何法线**（不进扰动算术）⇒ 逐位不变
//   （构造性零扰动，见 asg_tbn.hlsli 与该常量名的"map"后缀：`k_normal_offset` 已被**顶点法线**占用）。
inline constexpr std::uint32_t k_normal_map_offset = 112;

// ---------------------------------------------------------------------------
// 现代端布局（v4 F.2a）：pos + uv + color + normal，stride 44。
// 世界矩阵、材质主色、纹理 slice **不折入顶点**，改走 per-draw uniform 槽（见 draw_item.h）
// —— 顶点缓冲可跨实例共享（缓存键不含矩阵值），材质/变换变化不再触发顶点重打。
// offset 与上面一致（0/12/20/32），仅无 slice 字段、stride 更小。
// ---------------------------------------------------------------------------
// v7 `V7.5` 蒙皮：+ `JOINTS_0`（UINT8×4，4 B，偏移 44）+ `WEIGHTS_0`（UNORM8×4，4 B，偏移 48）
// ⇒ stride **44 → 52**。属性语义编号必须是 `ATTRIB8`/`ATTRIB9`（`ATTRIB4~7` 已被逐实例元素占用）。
inline constexpr std::uint32_t k_modern_vertex_stride = 52;
inline constexpr std::uint32_t k_joints_offset = 44;
inline constexpr std::uint32_t k_weights_offset = 48;

// 现代端**实例缓冲**（v6 `V6.5` 步 2，路线 A）：逐实例 T(vec3, 12) + R(vec4, 16) + S(vec3, 12)
// + **颜色(vec3, 12)** = **52 字节**（颜色 v6 `V6.5` 之后补：`colors` 空时打包成 (1,1,1) ⇒ 乘 1
// 逐位不变）。⚠️ 它绑在**槽 1**（`INPUT_ELEMENT_FREQUENCY_PER_INSTANCE`，步进 1），
// 与槽 0 的逐顶点缓冲是两个缓冲、两套 stride；元素偏移 0 / 12 / 28 / 40 见
// `modern_pipeline.cpp` 的 `instance_elements`。
inline constexpr std::uint32_t k_instance_stride = 52; // 12(T) + 16(R) + 12(S) + 12(颜色)

// GL 端**实例缓冲**（v6 `V6.5` 步 3）：逐实例 **3 × float4 = 48 B** —— `W_i = parent · T_i · R_i · S_i`
// 的 **4×3** 部分（行主序：行 i = `{ A[i][0], A[i][1], A[i][2], t[i] }`）。⚠️ 绑**槽 1**（步进 1），
// 且**用满 GL 的全部属性余量**（ATTRIB13/14/15 ⇒ 13 + 3 = **16** = `GL_MAX_VERTEX_ATTRIBS` 上限）。
// 为什么不像现代端那样传 T/R/S（40 B）：GL 端**没有** per-draw uniform 通道（不重放）⇒ 父级 `world`
// 无处可传、也无法在 shader 里合成 ⇒ 只能在 CPU 侧预乘成整槽矩阵。
// 实测依据 = `docs/verification/instancing.md` **P7**（16 元素顶格 + 矩阵整槽，四端 ok）；
// 元素偏移 0 / 16 / 32 见 `scene_pipeline.cpp` 的 `instance_layout_elements`。
inline constexpr std::uint32_t k_instance_matrix_stride = 48; // 3 × float4（4×3 矩阵整槽）

} // namespace asg
