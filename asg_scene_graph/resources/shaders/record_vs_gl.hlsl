// record_vs_gl.hlsl —— GL 兼容变体顶点着色器（v4 F.2 分叉的「第二实现」，仅 DG GL 后端使用）。
//
// v7 `M6-b`：**逐几何常量改走 `DrawItem` cbuffer**（原为 ATTRIB6..12 折入），
// 属性占用 13 → 6（`slice` / `emissive_slice` 仍走 ATTRIB4/5）。
//
// ⚠️ **本文件不得带 UTF-8 BOM**：DG 的 GL 着色器编译器遇到 BOM 会**直接崩溃**
//    （不是报错，是 `CreateShader` 里 abort，现场无任何日志 —— 2026-10-20 实测踩过，
//     用 PowerShell `Set-Content -Encoding UTF8` 改文件就会写出 BOM）。
//
// v4 F.4：VS→PS 接口结构体改由 asg 提供的 include 给出——`asg_psinput.hlsli` 在 GL 平台
// 展开为 `asg_psinput_gl.hlsli`（成员名相同、语义索引保持 GL 既有分配），
// 因此用户侧只需依赖成员名（契约文档 §4.3）。
//
// 加载方：backend::ScenePipeline（经 asg io 读文本 + shader_loader 展开 include）。
// MVP 乘法约定：CPU 侧 mat4 为列主序，shader 用「矩阵 × 列向量」mul(g_mvp, pos)。

#include "asg_psinput.hlsli"

cbuffer SceneAttribs
{
    float4x4 g_mvp;
};

// 逐几何常量（布局与 `draw_item.h` / `record.hlsl` 完全一致）。
cbuffer DrawItem
{
    float4x4 g_world;      // 不用（世界矩阵已烘进顶点）
    float4x4 g_normal;     // 不用（法线已烘进顶点）
    float4   g_base_color; // 不用（主色系数已乘进顶点色）
    float4   g_emissive;   // 自发光系数（原 ATTRIB6）
    float4   g_tex_slices; // 主色/自发光 slice（GL 仍走 ATTRIB4/5，此处不读）
    float4   g_params;     // 用户自定义参数（原 ATTRIB7）
    float4   g_pbr;        // x=metallic, y=roughness（原 ATTRIB8）
    float4   g_alpha;      // x=有效 cutoff, y=主色系数 a, z=BLEND 开关（原 ATTRIB10）
    float4   g_surface;    // x=遮蔽强度, y=有效法线强度（原 ATTRIB11.y / ATTRIB12.y）
    float4   g_gl_slices;  // x=MR slice, y=遮蔽 slice, z=法线 slice（原 ATTRIB9/11.x/12.x）
};

struct VSInput
{
    float3 pos            : ATTRIB0;
    float2 uv             : ATTRIB1;
    float3 color          : ATTRIB2;
    float3 normal         : ATTRIB3; // 法线（world，未归一化也可，PS normalize）
    float  slice          : ATTRIB4; // 主色 texture array slice index
    float  emissive_slice : ATTRIB5; // 自发光 texture array slice index（v4 F.2b）
};

AsgPSInput main(in VSInput vs_input)
{
    AsgPSInput ps_output;
    ps_output.pos            = mul(g_mvp, float4(vs_input.pos, 1.0));
    ps_output.uv             = vs_input.uv;
    ps_output.color          = vs_input.color;
    ps_output.normal         = vs_input.normal;
    ps_output.world          = vs_input.pos;
    ps_output.slice          = vs_input.slice;
    ps_output.emissive_slice = vs_input.emissive_slice;
    // v7 `M6-b`：以下由 `DrawItem` cbuffer 提供（原为 ATTRIB6..12 折入）。
    ps_output.emissive       = g_emissive.xyz;
    ps_output.params         = g_params;
    ps_output.mr             = g_pbr.xy;
    ps_output.mr_slice       = g_gl_slices.x;
    ps_output.alpha_params   = g_alpha.xyz;
    ps_output.occlusion      = float2(g_gl_slices.y, g_surface.x);
    ps_output.normal_params  = float2(g_gl_slices.z, g_surface.y);
    return ps_output;
}
