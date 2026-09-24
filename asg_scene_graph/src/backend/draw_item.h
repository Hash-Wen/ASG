#pragma once

// backend 私有共享：per-draw 数据包（v4 F.2 分叉层的「内容」，见 roadmap_v4 §2.2 注 / MD1）。
//
// 双轨唯一填充点：`fill_draw_item` 从「几何 + 世界矩阵 + 材质」解析出一份 DrawItemData；
// 两条路径只在这份数据之上分道，不各写一份：
//   - 现代端：写入 per-draw uniform 槽（cbuffer DrawItem，见 modern_path / modern_pipeline）；
//   - GL 端：折进顶点属性（见 geometry_cache 的烘焙打包）。
// ⚠️ 禁止在别处再写一份等价解析（否则双轨会漂移，违背「共享层单一实现」验收项）。
//
// 矩阵语义：列主序 mat4，顶点列向量 p_world = world * p（与 scene_collect 一致）。

#include <cstdint>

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

// per-draw 数据（与 shader 侧 cbuffer DrawItem 对齐，见 resources/shaders/record.hlsl 的 VS 区）：
// 现代端整份写进 uniform 槽；GL 端把同样的值分别折进顶点（world→位置/法线、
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
};

// 现代端 uniform 槽布局：内容 **208B**（13 个 16B 对齐块）→ 槽按 256B 对齐
//（D3D12 的 ConstantBufferOffsetAlignment = 256；256 为其下限，实际按 device limits 取）。
// 176 → 192B（F.4 收尾验证实例 +1 个 vec4）→ **208B**（v5 G2 PBR +1 个 vec4）：槽 256B 仍余 48B，
// **槽尺寸与块容量不变**（16384 draw/路径）。
//
// ⚠️ 字段偏移以**下面的常量为单一真源**：`pack_draw_item`（modern_pipeline.cpp）不再写偏移字面量。
// 背景（backlog「三处 per-draw 布局无编译期校验」）：CPU 结构体 / 打包代码 / shader cbuffer 三处
// 曾靠人工同步，任一处漂移即**静默错位**；下方 static_assert 至少让**尺寸**漂移在编译期炸出来。
inline constexpr std::uint32_t k_draw_item_payload_size = 208;
inline constexpr std::uint32_t k_draw_item_slot_size = 256;

// 各字段在 payload 中的 **float 偏移**（顺序 = resources/shaders/record.hlsl 的 cbuffer DrawItem）。
inline constexpr std::uint32_t k_draw_item_world_offset = 0;       // float4x4 g_world（16）
inline constexpr std::uint32_t k_draw_item_normal_offset = 16;     // float4x4 g_normal（16）
inline constexpr std::uint32_t k_draw_item_base_color_offset = 32; // float4   g_base_color
inline constexpr std::uint32_t k_draw_item_emissive_offset = 36;   // float4   g_emissive
inline constexpr std::uint32_t k_draw_item_slices_offset = 40;     // float4   g_tex_slices（x/y）
inline constexpr std::uint32_t k_draw_item_params_offset = 44;     // float4   g_params
inline constexpr std::uint32_t k_draw_item_pbr_offset = 48;        // float4   g_pbr（x=metallic, y=roughness）

static_assert(k_draw_item_pbr_offset + 4 == k_draw_item_payload_size / sizeof(float),
              "DrawItem payload 尺寸与字段偏移不一致：改槽布局必须同步 "
              "resources/shaders/record.hlsl 的 cbuffer DrawItem 与 pack_draw_item 的偏移常量");

// ── 槽位通道（v4 F.3）────────────────────────────────────────────────────────
// 单块 64KB（= 256 槽 × 256B）是 **D3D11 constant buffer 的硬上限**，所以不能靠"换成一块更大的
// UBO"扩容。槽位通道按**块**组织：块内每 draw 一个槽，块数按需增长（环形/分块语义）。
//   - 每录制路径持有自己的块序列（与 SRB 数一一对应）；
//   - 帧内第 i 个 draw（**路径局部**序号）落在 块 i/每块槽数、槽 i%每块槽数；
//   - 每块在一帧内**只 Map(DISCARD) 一次**，且**写块必须先于引用该块的任何 Commit**
//     （D3D11 deferred 约束：不能在 Commit 之后再 Map 同一块缓冲）。
// 容量 = 每块槽数 × 最大块数；超出时现代端报错并只提交前 N 个 draw。
inline constexpr std::uint32_t k_draw_item_slots_per_block = 256;
inline constexpr std::uint32_t k_draw_item_max_blocks = 64;
inline constexpr std::uint32_t k_draw_item_slot_capacity =
    k_draw_item_slots_per_block * k_draw_item_max_blocks;

// 填充 per-draw 数据（双轨唯一实现）。slice 由调用方从纹理资源解析后写入
// （GL：TextureBank::resolve_slice；现代端：F.2a 同样来自 TextureBank）。
inline void fill_draw_item(const DrawGeometry& item, DrawItemData& out)
{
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
    }
}

} // namespace backend
} // namespace asg
