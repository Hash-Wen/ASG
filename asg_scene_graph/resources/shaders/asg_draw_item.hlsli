// asg_draw_item.hlsli -- per-draw data slot layout (single source of truth for all 5 VS)
//
// v8 (2026-11-24): cbuffer -> StructuredBuffer. D3D11 was removed, and the remaining four
// backends (D3D12 / Vulkan / OpenGL / WebGPU) all support structured buffers, so per-draw
// data is no longer capped by the 64 KB cbuffer limit.
//
// Layout MUST match backend/draw_item.h::DrawItemData:
//   payload 272 B + 240 B pad = **512 B** (= k_draw_item_slot_size = buffer ElementByteStride)
// The struct MUST be exactly k_draw_item_slot_size, otherwise stride and indexing diverge.
//
// ⚠️ (2026-12-01) The slot size MUST be a multiple of 256: WebGPU's
//    `minStorageBufferOffsetAlignment` is ALWAYS 256 (D3D12 / VK / GL accept <= 32), so a
//    288-byte slot made Dawn reject the whole command buffer ("Dynamic Offset[3] (288) is
//    not 256 byte aligned" -> all-black WebGPU). Hence 272 payload padded up to 512.
//
// The variable name MUST be `DrawItem` (shader_contract::k_draw_item looks it up by name).
//
// ⚠️ IMPORTANT: struct fields must NOT be named `g_xxx`. A macro like
//   #define g_world (DrawItem[0].g_world)
// is expanded RECURSIVELY into `(DrawItem[0].(DrawItem[0].g_world))` by the preprocessor,
// producing "undeclared identifier" (DXC) or "syntax error, unexpected '('" (GLSL).
// Hence fields use bare names and macros map `g_xxx` -> `DrawItem[0].xxx`.
#pragma once

struct AsgDrawItem
{
    float4x4 world;          // world matrix (column-major)
    float4   normal0;        // inverse-transpose, first 3 columns only (4th column is always 0)
    float4   normal1;
    float4   normal2;
    float4   base_color;     // material base color factor
    float4   emissive;       // emissive factor
    float4   tex_slices;     // unused on modern backends; kept for layout parity
    float4   params;         // user shader parameters
    float4   pbr;            // x = metallic, y = roughness
    float4   alpha;          // x = effective cutoff, y = base alpha, z = blend flag
    float4   surface;        // x = occlusion strength, y = normal strength, z = sheen roughness
    float4   material_flags; // x = unlit, yzw = sheen color
    float4   specular;       // v8 ②a: x = specular factor, yzw = specular color (KHR_materials_specular)
    float4   ior_block;      // v8 ②a: x = ior; v8 ②b: y = clearcoat factor, z = clearcoat roughness
    // (2026-12-01) Pad up to 512 B -- MUST be a multiple of 256 (WebGPU alignment), see top comment.
    float4   pad[14];        // -> 288 + 224 = 512 B (= k_draw_item_slot_size)
};

StructuredBuffer<AsgDrawItem> DrawItem;

#define g_world          (DrawItem[0].world)
#define g_normal0        (DrawItem[0].normal0)
#define g_normal1        (DrawItem[0].normal1)
#define g_normal2        (DrawItem[0].normal2)
#define g_base_color     (DrawItem[0].base_color)
#define g_emissive       (DrawItem[0].emissive)
#define g_tex_slices     (DrawItem[0].tex_slices)
#define g_params         (DrawItem[0].params)
#define g_pbr            (DrawItem[0].pbr)
#define g_alpha          (DrawItem[0].alpha)
#define g_surface        (DrawItem[0].surface)
#define g_material_flags (DrawItem[0].material_flags)
#define g_specular       (DrawItem[0].specular)
#define g_ior_block      (DrawItem[0].ior_block)
#define g_clearcoat      (DrawItem[0].ior_block.y)          // v8 ②b：清漆层强度
#define g_clearcoat_roughness (DrawItem[0].ior_block.z)     // v8 ②b：清漆层粗糙度
