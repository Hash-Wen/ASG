#pragma once

// backend 私有共享：per-draw 数据包（v4 F.2 分叉层的「内容」，见 roadmap_v4 §2.2 注 / MD1）。
//
// 双轨唯一填充点：`fill_draw_item` 从「几何 + 世界矩阵 + 材质」解析出一份 DrawItemData；
// 两条路径只在这份数据之上分道，不各写一份：
//   - 现代端：写入 per-draw 槽（`StructuredBuffer`，见 modern_path / modern_pipeline）；
//   - GL 端：折进顶点属性（见 geometry_cache 的烘焙打包）。
// ⚠️ 禁止在别处再写一份等价解析（否则双轨会漂移，违背「共享层单一实现」验收项）。
//
// 矩阵语义：列主序 mat4，顶点列向量 p_world = world * p（与 scene_collect 一致）。

#include <cstdint>
#include <cstdlib>
#include <cstring> // v7 M6-b：`pack_draw_item` 的 memcpy

#include <asg/maths/mat3.h>
#include <asg/maths/mat4.h>
#include <asg/maths/transform.h>
#include <asg/maths/vec4.h>

#include "material_util.h"
#include "scene_collect.h"

namespace asg
{
namespace backend
{

// per-draw 数据（与 shader 侧的 `StructuredBuffer<AsgDrawItem>` 对齐，见
// resources/shaders/asg_draw_item.hlsli）：
// 现代端整份写进槽；GL 端把同样的值分别折进顶点（world→位置/法线、
// base_color.rgb→color、emissive→属性、slices→属性）。
struct DrawItemData
{
    asg::mat4 world{};                            // 世界矩阵（列主序）
    // world 的逆转置（法线变换；非均匀缩放下线性部分会歪斜，见 ST 里程碑结论）。
    // 现代端 shader 用 mul((float3x3)g_normal, n)；GL 侧 geometry_cache 目前自算同式。
    asg::mat4 normal_matrix{};
    asg::vec4 base_color{1.0f, 1.0f, 1.0f, 1.0f}; // 材质主色系数（× 顶点色 × 贴图）
    asg::vec4 emissive{0.0f, 0.0f, 0.0f, 1.0f};   // 自发光系数（× emissive 贴图）
    float base_slice = 0.0f;                      // 主色贴图 slice（GL 折顶点用；现代端随槽传）
    float emissive_slice = 0.0f;                  // 自发光贴图 slice（同上）
    // 用户自定义 shader 参数（v4 F.4 收尾验证实例）：现代端随槽传、GL 端折进顶点。
    asg::vec4 shader_params{1.0f, 1.0f, 1.0f, 1.0f};
    // PBR 金属度 / 粗糙度（v5 G2；glTF `metallicFactor` / `roughnessFactor`，缺省 1.0）：
    // 现代端写进槽的 g_pbr.xy；GL 端折进顶点（ATTRIB8，float2）。
    float metallic = 1.0f;
    float roughness = 1.0f;
    // 半透明（v6 批次 1，MASK 档）：现代端写进槽的 g_alpha.xy；GL 端折进顶点（ATTRIB10，float2）。
    //   - `alpha_cutoff` = **有效**阈值（`material_util.h::effective_alpha_cutoff`，非 MASK ⇒ 0）
    //     ⇒ shader 里 `clip(alpha - alpha_cutoff)` 对既有不透明材质**永不触发**；
    //   - `base_alpha` = `base_color_factor.a`（glTF 语义：alpha = 贴图 .a × 系数 .a）。
    //     GL 端主色按 RGB 折入（ATTRIB2 是 float3）⇒ 系数 alpha 另走这一路，不能省。
    float alpha_cutoff = 0.0f;
    float base_alpha = 1.0f;
    // v6 批次 1 步骤 2（BLEND 档）：`material_util.h::uses_alpha_blend` ⇒ 1.0，否则 0.0。
    // 走 `g_alpha.z`（GL 端 = ATTRIB10.z）→ PS 据此决定"输出真 alpha 还是恒 1.0"；
    // CPU 侧据此决定"进透明队列 + 用 transparent PSO"。
    // ⚠️ 用 flag 而非"把 alpha 乘好传下来"：alpha 来自**贴图采样**（PS 才有），CPU 拿不到。
    float blend_alpha = 0.0f;
    // v6 批次 3 步 1（遮蔽 / glTF `occlusionTexture.strength`）：现代端写进槽的 `g_surface.x`；
    // GL 端折进顶点（步 1 的 GL 侧）。语义：**环境 / 间接光项**乘 `mix(1, tex.r, occlusion_strength)`
    //（直接光不乘）；无贴图 ⇒ 绑白纹理使 `.r = 1` ⇒ 乘 1（浮点精确）⇒ **既有场景逐位不变**。
    float occlusion_strength = 1.0f;
    // v6 批次 3 步 2（法线 / glTF `normalTexture.scale`）：现代端写进槽的 `g_surface.y`；GL 端折进
    // 顶点（ATTRIB12.y）。⚠️ 存的是 **`material_util.h::effective_normal_scale()`**（**无法线贴图 ⇒
    // 0**）—— 0 使 PS 里切线空间扰动的 xy 归零 ⇒ `normalize(N)` == 原法线（构造性逐位不变）。
    // 默认 0.0 = 与"无贴图"同语义（未显式填充者也不会动画面）。
    float normal_scale = 0.0f;

    // v7 `M6-b`：**GL 专用的 3 个贴图 slice**（MR / 遮蔽 / 法线）。
    // 为什么在 `DrawItem` 里：GL 走 `Texture2DArray`，这三张的图层号原本折在顶点属性
    // （ATTRIB9 / ATTRIB11.x / ATTRIB12.x）；搬进 cbuffer 后 GL 的属性可降到 4 个。
    // 现代端**不用**它们（走 per-material 纹理），保持 0 即可。
    // ⚠️ 占用的是**槽里原本空着的最后 16B**（payload 240 → 256 = 槽大小）⇒
    //    **槽尺寸与块容量都不变**，不是"扩容量"。
    float mr_slice = 0.0f;
    float occlusion_slice = 0.0f;
    float normal_slice = 0.0f;
    // v7 M3（材质着色）：1 = KHR_materials_unlit（只输出主色，不算光照/IBL）。
    float unlit = 0.0f;
    // v7 M4（材质着色）：KHR_materials_sheen 的因子档（贴图通道未接入）。
    asg::vec3 sheen_color{0.0f, 0.0f, 0.0f};
    float sheen_roughness = 0.0f;
    // v8（2026-11-24，材质着色线 ②a）：KHR_materials_specular / KHR_materials_ior。
    //   规范默认 (1,1,1,1) 与 ior=1.5 ⇒ 电介质 F0 = ((1.5-1)/(1.5+1))² ≈ **0.04**，
    //   与既有写死的 `lerp(float3(0.04,...), albedo, metallic)` **数值相同**
    //   ⇒ 现有资产（未声明这两个扩展）的着色**逐位不变**（构造性，②a-2 的判据支点）。
    float specular_factor = 1.0f;
    asg::vec3 specular_color{1.0f, 1.0f, 1.0f};
    float ior = 1.5f;
    // v8 ②b（2026-11-24，KHR_materials_clearcoat）：清漆层强度与粗糙度。
    //   规范默认 0 / 0 = **无清漆层** ⇒ 着色与加本字段前逐位一致（②b-1 的判据支点）。
    float clearcoat_factor = 0.0f;
    float clearcoat_roughness = 0.0f;
};

// 现代端 uniform 槽布局：内容 **240 B**（15 个 16B 对齐块）→ 槽按 256B 对齐
//（D3D12 的 ConstantBufferOffsetAlignment = 256；256 为其下限，实际按 device limits 取）。
//
// 历史：176 → 192（F.4）→ 208（v5 G2 PBR）→ 224（v6 半透明）→ 240（v6 遮蔽）→
//   **256**（v7 `M6-b`：吃掉最后 16B 放 3 个 GL slice + 1 保留；槽/块容量不变）→
//   **240**（2026-11-11：`g_normal` 只传 3 列，见下）。
//
// ⚠️ **槽大小的约束已于 2026-11-24 解除**：`DrawItem` 已从 cbuffer 迁到 `StructuredBuffer`
//    （SSBO），不再受「D3D11 单 cbuffer 64 KB」/「ConstantBufferOffsetAlignment」限制，
//    **槽大小可以自由增大**（只需同步 shader 侧的 `AsgDrawItem` 结构体大小）。
//    历史：176 → 192（F.4）→ 208（v5 G2）→ 224（v6 半透明）→ 240（v6 遮蔽）→
//    256（v7 `M6-b`）→ 240（2026-11-11：法线只传 3 列）→
//    **272 / 槽 288**（2026-11-24：v8 材质着色线 `specular` + `ior`，见下）。
//
// ⚠️ **2026-11-11 变更（腾出 4 floats / 16 B）**：`g_normal` 从 `float4x4`（16 floats）压成
//    **3 个 `float4`（12 floats，只传前 3 列）** —— 法线变换只用 3×3，第 4 列本来就是 0。
//    为什么不整个删掉：那要在 shader 里对 world 现算 3×3 逆转置，而 GL 后端对 `(float3x3)`
//    转换 / `inverse()` 的 HLSL→GLSL 转译**不可靠**（v7 `M7` 踩过，见 `record.hlsl`），
//    且 `g_normal` 被 **5 个 VS** 使用 ⇒ 风险与收益不成比例。
//
// ⚠️ **2026-11-24 变更（v8 材质着色线 ②a）**：末尾追加 `g_specular`（factor + color.rgb）与
//    `g_ior`，**payload 240 → 272，槽 256 → 288**。为什么不挤之前那 16 B 尾部 + 6 个散落 spare：
//    那些 spare 分散在 `slices.zw` / `pbr.zw` / `alpha.w` / `surface.w`，塞进去是**语义污染**
//    （`ior` 是材质常量，放"表面参数"里）。SSBO 之后扩容零成本，故按语义追加。
inline constexpr std::uint32_t k_draw_item_payload_size = 272;
inline constexpr std::uint32_t k_draw_item_slot_size = 288;

// 各字段在 payload 中的 **float 偏移**（顺序 = resources/shaders/asg_draw_item.hlsli 的 AsgDrawItem）。
inline constexpr std::uint32_t k_draw_item_world_offset = 0;       // float4x4 g_world（16）
inline constexpr std::uint32_t k_draw_item_normal_offset = 16;     // float4 ×3 g_normal0/1/2（12）
inline constexpr std::uint32_t k_draw_item_base_color_offset = 28; // float4   g_base_color
inline constexpr std::uint32_t k_draw_item_emissive_offset = 32;   // float4   g_emissive
inline constexpr std::uint32_t k_draw_item_slices_offset = 36;     // float4   g_tex_slices（x/y）
inline constexpr std::uint32_t k_draw_item_params_offset = 40;     // float4   g_params
inline constexpr std::uint32_t k_draw_item_pbr_offset = 44;        // float4   g_pbr（x=metallic, y=roughness）
inline constexpr std::uint32_t k_draw_item_alpha_offset = 48;      // float4   g_alpha（x=有效 cutoff, y=主色系数 a, z=BLEND 开关）
inline constexpr std::uint32_t k_draw_item_surface_offset = 52;    // float4   g_surface（x=遮蔽强度, y=法线强度；w 备用）
// v7 M3（材质着色）：这一格原本是 GL 专用 slice 组（`GlCompatPath` 退役后现代端不读）
// ⇒ 改作**材质标志位**（`x = unlit`，`yzw` 留给 sheen 等）。
inline constexpr std::uint32_t k_draw_item_material_offset = 56;    // float4   g_material_flags（x = unlit，yzw = sheenColor）
// v7 M4：sheen 粗糙度借 `g_surface.z`（那也是 spare）—— 槽位零增长。
inline constexpr std::uint32_t k_draw_item_sheen_roughness_offset = 54; // float g_surface.z（sheen 粗糙度）
// v8（2026-11-24）：`KHR_materials_specular` —— 电介质镜面强度与色相。
//   `g_specular` = (specular_factor, specular_color.rgb)。
// 规范默认 (1,1,1,1) = 不改变基线 BRDF（见 material.h 的注释）。
inline constexpr std::uint32_t k_draw_item_specular_offset = 60;    // float4   g_specular
// `KHR_materials_ior` —— 折射率（规范默认 1.5）。与 `specular` 配合决定电介质 F0：
//   F0_dielectric = ((ior - 1) / (ior + 1))² × specular_color × specular_factor
// 单独占一格（而不是与 specular 拼半个 float4）：留出的 w 预给 ②b 的 clearcoat。
inline constexpr std::uint32_t k_draw_item_ior_offset = 64;         // float    g_ior
// v8 ②b（2026-11-24）：`KHR_materials_clearcoat` —— 清漆层的强度与粗糙度。
//   **零布局成本**：紧接 `g_ior` 之后的两个 float（shader 侧是 `g_ior_block.y` / `.z`），
//   payload 仍是 272 B、槽仍是 288 B。规范默认 0 / 0（= 无清漆层 ⇒ 现有资产逐位不变）。
inline constexpr std::uint32_t k_draw_item_clearcoat_factor_offset = 65;    // float g_ior_block.y
inline constexpr std::uint32_t k_draw_item_clearcoat_roughness_offset = 66; // float g_ior_block.z

static_assert(k_draw_item_material_offset + 4 == k_draw_item_specular_offset,
              "DrawItem 布局漂移：g_specular 必须紧接 g_material_flags（改布局须同步 "
              "resources/shaders/asg_draw_item.hlsli 的 AsgDrawItem）");
static_assert(k_draw_item_specular_offset + 4 == k_draw_item_ior_offset,
              "DrawItem 布局漂移：g_ior 必须紧接 g_specular");
static_assert(k_draw_item_clearcoat_factor_offset == k_draw_item_ior_offset + 1,
              "DrawItem 布局漂移：clearcoat_factor 必须紧跟 g_ior（= shader 的 g_ior_block.y）");
static_assert(k_draw_item_clearcoat_roughness_offset == k_draw_item_clearcoat_factor_offset + 1,
              "DrawItem 布局漂移：clearcoat_roughness 必须紧跟 clearcoat_factor");
static_assert(k_draw_item_clearcoat_roughness_offset + 1 <= k_draw_item_payload_size / sizeof(float),
              "DrawItem payload 尺寸与字段偏移不一致：改槽布局必须同步 "
              "resources/shaders/asg_draw_item.hlsli 的 AsgDrawItem 与 pack_draw_item 的偏移常量");
static_assert(k_draw_item_payload_size <= k_draw_item_slot_size,
              "payload 不得大于槽大小（槽是 SSBO 的元素步长，必须能容纳整条记录）");

// 把 `DrawItemData` 落位成 cbuffer 布局（**唯一实现**：现代端与 GL 都调它）。
// ⚠️ 不能用 `memcpy(sizeof(DrawItemData))` —— 结构体布局（含对齐/分开的 float 成员）与 cbuffer 的
//    float4 槽位**不是同一套偏移**，直接拷结构体会让 shader 读到错位/全 0（v7 `M6-b` 实测踩过）。
inline void pack_draw_item(const DrawItemData& data,
                           float (&payload)[k_draw_item_payload_size / sizeof(float)])
{
    for (float& value : payload)
    {
        value = 0.0f;
    }
    std::memcpy(payload + k_draw_item_world_offset, data.world.data(), 16 * sizeof(float));
    // 法线矩阵**只传前 3 列**（12 floats）：第 4 列恒为 0，法线变换只用 3×3。
    // `mat4` 是列主序 ⇒ data() 前 12 个 float 正好是前 3 列（见 2026-11-11 变更说明）。
    std::memcpy(payload + k_draw_item_normal_offset, data.normal_matrix.data(), 12 * sizeof(float));
    std::memcpy(payload + k_draw_item_base_color_offset, data.base_color.value, 4 * sizeof(float));
    std::memcpy(payload + k_draw_item_emissive_offset, data.emissive.value, 4 * sizeof(float));
    payload[k_draw_item_slices_offset] = data.base_slice;
    payload[k_draw_item_slices_offset + 1] = data.emissive_slice;
    std::memcpy(payload + k_draw_item_params_offset, data.shader_params.value, 4 * sizeof(float));
    payload[k_draw_item_pbr_offset] = data.metallic;
    payload[k_draw_item_pbr_offset + 1] = data.roughness;
    payload[k_draw_item_alpha_offset] = data.alpha_cutoff;
    payload[k_draw_item_alpha_offset + 1] = data.base_alpha;
    payload[k_draw_item_alpha_offset + 2] = data.blend_alpha;
    payload[k_draw_item_surface_offset] = data.occlusion_strength;
    payload[k_draw_item_surface_offset + 1] = data.normal_scale;
    payload[k_draw_item_material_offset] = data.unlit;
    payload[k_draw_item_material_offset + 1] = data.sheen_color.x;
    payload[k_draw_item_material_offset + 2] = data.sheen_color.y;
    payload[k_draw_item_material_offset + 3] = data.sheen_color.z;
    payload[k_draw_item_sheen_roughness_offset] = data.sheen_roughness;
    // v8 材质着色线 ②a：specular (factor + color.rgb) 与 ior。
    payload[k_draw_item_specular_offset] = data.specular_factor;
    payload[k_draw_item_specular_offset + 1] = data.specular_color.x;
    payload[k_draw_item_specular_offset + 2] = data.specular_color.y;
    payload[k_draw_item_specular_offset + 3] = data.specular_color.z;
    payload[k_draw_item_ior_offset] = data.ior;
    // v8 ②b：清漆层（紧接 ior 的两个 float，见偏移常量处的说明）。
    payload[k_draw_item_clearcoat_factor_offset] = data.clearcoat_factor;
    payload[k_draw_item_clearcoat_roughness_offset] = data.clearcoat_roughness;
}

// ── 槽位通道（v4 F.3）────────────────────────────────────────────────────────
// v8（2026-11-24）：DrawItem 已迁到 `StructuredBuffer`（SSBO），**块大小不再受 64 KB 限制**
//（当前 = `k_draw_item_slots_per_block × k_draw_item_slot_size` = 256 × 288 B = 72 KB）。
// 槽位通道仍按**块**组织：块内每 draw 一个槽，块数按需增长（环形/分块语义）。
//   - 每录制路径持有自己的块序列（与 SRB 数一一对应）；
//   - 帧内第 i 个 draw（**路径局部**序号）落在 块 i/每块槽数、槽 i%每块槽数；
//   - 每块在一帧内**只写一次**（CPU 侧组装 + 一次 `UpdateBuffer`），
//     且**写块必须先于引用该块的任何 Commit**。
// 容量 = 每块槽数 × 最大块数；超出时现代端报错并只提交前 N 个 draw。
inline constexpr std::uint32_t k_draw_item_slots_per_block = 256;
inline constexpr std::uint32_t k_draw_item_max_blocks = 64;
inline constexpr std::uint32_t k_draw_item_slot_capacity =
    k_draw_item_slots_per_block * k_draw_item_max_blocks;

// 填充 per-draw 数据（双轨唯一实现）。slice 由调用方从纹理资源解析后写入
// （GL：TextureBank::resolve_slice；现代端：F.2a 同样来自 TextureBank）。
inline void fill_draw_item(const DrawGeometry& item, DrawItemData& out)
{
    // 诊断开关（同 ASG_NO_SKIN / ASG_NO_MORPH 的套路）：强制所有材质走 unlit，供 A/B 判据用。
    static const bool unlit_all = std::getenv("ASG_UNLIT_ALL") != nullptr;
    static const bool sheen_all = std::getenv("ASG_SHEEN_ALL") != nullptr;
    // ⚠️ 材质相关的尾字段必须**在两条分支之前复位**：`DrawItemData` 实例会在多次 draw 之间复用，
    // 只在"有材质"分支里赋值 ⇒ 没有材质的几何会**串用上一个 draw 的值**（实测：`t1mr` 出现
    // 2.9% 的局部亮斑，max=144 —— sheen 颜色被上一帧的垃圾值带过来了）。
    out.unlit = 0.0f;
    out.sheen_color = asg::vec3{0.0f, 0.0f, 0.0f};
    out.sheen_roughness = 0.0f;
    // v8 材质着色线 ②a：规范默认 ⇒ 电介质 F0 = 0.04（与既有写死值一致 ⇒ 构造性零扰动）。
    out.specular_factor = 1.0f;
    out.specular_color = asg::vec3{1.0f, 1.0f, 1.0f};
    out.ior = 1.5f;
    // v8 ②b：清漆层规范默认 0 ⇒ 无清漆（与"未声明该扩展"同语义）。
    out.clearcoat_factor = 0.0f;
    out.clearcoat_roughness = 0.0f;
    static const bool dump_sheen = std::getenv("ASG_DUMP_SHEEN") != nullptr;
    if (dump_sheen && item.geometry != nullptr && item.geometry->material != nullptr)
    {
        const asg::Material& m = *item.geometry->material;
        std::fprintf(stderr, "[sheen] color=(%.3f,%.3f,%.3f) rough=%.3f unlit=%d\n",
                     static_cast<double>(m.sheen_color_factor.x),
                     static_cast<double>(m.sheen_color_factor.y),
                     static_cast<double>(m.sheen_color_factor.z),
                     static_cast<double>(m.sheen_roughness_factor),
                     m.unlit ? 1 : 0);
    }
    out.world = item.world;
    // 法线矩阵与 GL 侧 geometry_cache 同式（mat3 逆转置）→ 两轨数值一致，避免对拍出现
    // 与实现无关的精度差。存进 mat4 的前 3 列（第 4 列留 0），shader 取 (float3x3) 使用。
    const asg::mat3 normal_matrix = asg::transpose(asg::inverse_3x3(item.world));
    out.normal_matrix = asg::mat4{};
    for (int c = 0; c < 3; ++c)
    {
        for (int r = 0; r < 3; ++r)
        {
            out.normal_matrix.value[c][r] = normal_matrix.value[c][r];
        }
    }
    if (item.geometry != nullptr)
    {
        out.base_color = base_color_factor(*item.geometry);
        out.emissive = emissive_factor(*item.geometry);
        out.shader_params = shader_params(*item.geometry);
        out.metallic = metallic_factor(*item.geometry);
        out.roughness = roughness_factor(*item.geometry);
        // v6 批次 1：有效 cutoff（非 MASK ⇒ 0）+ 主色系数 alpha（glTF：alpha = 贴图 .a × 系数 .a）。
        out.alpha_cutoff = effective_alpha_cutoff(*item.geometry);
        out.base_alpha = out.base_color.w;
        out.blend_alpha = uses_alpha_blend(*item.geometry) ? 1.0f : 0.0f;
        // v6 批次 3 步 1：遮蔽强度（glTF `occlusionTexture.strength`，默认 1.0）。
        out.occlusion_strength = occlusion_factor(*item.geometry);
        // v6 批次 3 步 2：**有效**法线强度（glTF `normalTexture.scale`；**无贴图 ⇒ 0**，
        // 见 material_util.h::effective_normal_scale 的"零扰动支点"注释）。
        out.normal_scale = effective_normal_scale(*item.geometry);
        // v7 M4：sheen 因子（规范默认 (0,0,0)/0 = 无光泽层 ⇒ 全 0 时着色不变）。
        if (item.geometry->material != nullptr)
        {
            out.sheen_color = item.geometry->material->sheen_color_factor;
            out.sheen_roughness = item.geometry->material->sheen_roughness_factor;
            // v8 材质着色线 ②a：specular / ior（数据层早已读入，见 material.h:184-200）。
            out.specular_factor = item.geometry->material->specular_factor;
            out.specular_color = item.geometry->material->specular_color_factor;
            out.ior = item.geometry->material->ior;
            // v8 ②b：清漆层（数据层自 v8 C8 起已读入，见 material.h:184-190）。
            out.clearcoat_factor = item.geometry->material->clearcoat_factor;
            out.clearcoat_roughness = item.geometry->material->clearcoat_roughness_factor;
        }
        if (sheen_all)
        {
            out.sheen_color = asg::vec3{1.0f, 0.8f, 0.6f};
            out.sheen_roughness = 0.3f;
        }
        // v7 M3：KHR_materials_unlit 接进着色（数据层自 R4a 起读写已通）。
        out.unlit = (item.geometry->material != nullptr && item.geometry->material->unlit) ? 1.0f : 0.0f;
        if (unlit_all)
        {
            out.unlit = 1.0f;
        }
    }
    else
    {
        out.base_color = asg::vec4{1.0f, 1.0f, 1.0f, 1.0f};
        out.emissive = asg::vec4{0.0f, 0.0f, 0.0f, 1.0f};
        out.shader_params = asg::vec4{1.0f, 1.0f, 1.0f, 1.0f};
        // 与 material_util.h 的无材质回退一致（metallic 0.0 = 电介质，见 Material 成员注释；
        // roughness 1.0 = glTF 规范默认）。
        out.metallic = 0.0f;
        out.roughness = 1.0f;
        out.alpha_cutoff = 0.0f; // 无材质 ⇒ 不裁剪（与 effective_alpha_cutoff 同一口径）
        out.base_alpha = 1.0f;
        out.blend_alpha = 0.0f;  // 无材质 ⇒ 不混合（与 uses_alpha_blend 同一口径）
        out.occlusion_strength = 1.0f; // 无材质 ⇒ 不遮蔽（与 occlusion_factor 同一口径）
        out.normal_scale = 0.0f;       // 无材质 ⇒ 无主色贴图也无它（与 effective_normal_scale 同一口径）
    }

    // 诊断开关（同 `ASG_UNLIT_ALL` / `ASG_SHEEN_ALL` 的套路）：强制 ior，用于验证 v8 ②a 的
    // F0 通路**真的生效**（否则"公式改了但永远走默认值"是看不见的）。
    //   ASG_IOR_ALL=2  ⇒ 电介质 F0 从 0.04 变 ((2-1)/(2+1))² ≈ 0.111 ⇒ 镜面明显变亮。
    if (std::getenv("ASG_IOR_ALL") != nullptr)
    {
        out.ior = 2.0f;
    }
    // v8 ②b 诊断：强制清漆层（配合 PS 侧的 `#ifdef ASG_CLEARCOAT_ON`，两者由同一个环境变量驱动）。
    if (std::getenv("ASG_CLEARCOAT_ALL") != nullptr)
    {
        out.clearcoat_factor = 1.0f;
        out.clearcoat_roughness = 0.02f;
    }
}

} // namespace backend
} // namespace asg
