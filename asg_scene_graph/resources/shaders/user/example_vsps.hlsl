// user/example_vsps.hlsl —— 用户自定义**完整 VS + PS**样例（v4 F.4，T2b 轨）。
//
// 接入方式：与 T2a **同一个字段** —— `geometry->material->shader = "user/example_vsps.hlsl"`
// （文件名相对 shaders/，支持子目录）。分轨判据由文件自身决定：出现 `#pragma vertex` → T2b
// （用户 VS + 用户 PS）；不出现 → T2a（复用 asg 内置 VS，只换 PS）。
//
// 契约（docs/reference/shader_contract.md）：
//   - 公共区 = 第一个 pragma 之前；VS/PS 专属声明分放各自段（两份编译单元互不污染）；
//   - VS 段必须声明 SceneAttribs + DrawItem（校验器按名检查）；顶点输入固定 ATTRIB0..3；
//   - PS 段必须声明 LightParams + g_base_tex / g_emissive_tex / g_base_sampler /
//     g_emissive_sampler；**不得**声明 DrawItem（走甲：per-draw 值经 PSInput 传入）；
//   - SM ≤ 5.1（D3D11 无 DXC）；仅现代三端（VK/D3D11/D3D12）；GL 端会显式拒绝并回退内置着色。
//
// 本样例刻意与内置/T2a 都不同，便于对拍确认「用户 VS 真的生效」：
//   - VS：沿模型空间法线按**世界位置**做正弦形变（确定性、无时间输入 → 对拍可复现。
//     若 VS 被忽略，几何形状会与内置一致，对拍/肉眼立即可见）；
//   - PS：半兰伯特 + 暖色自发光（与内置 Blinn-Phong、T2a 双段 toon 都不同）。
//
// 说明：T2b 可以复用契约结构体 `AsgPSInput` 作为 VS→PS 接口（本样例即如此）——这样 PS 侧与
// T2a 写法完全一致；也可以完全自定义 PSInput 结构体（两端自行对齐即可）。

#include "asg_psinput.hlsli"

// =============================== VS 区 ===============================
#pragma vertex vs_main

cbuffer SceneAttribs
{
    float4x4 g_mvp;
};

// per-draw 数据槽（v8：cbuffer → StructuredBuffer）。布局与字段宏见 asg_draw_item.hlsli。
// 用户 VS 可以只用到其中一部分字段（本例只用 world / normal / base_color / emissive）。
#include "../asg_draw_item.hlsli"

struct VSInput
{
    float3 pos    : ATTRIB0;
    float2 uv     : ATTRIB1;
    float3 color  : ATTRIB2;
    float3 normal : ATTRIB3;
};

AsgPSInput vs_main(in VSInput vs_input)
{
    // 世界位置（形变强度的输入；不用时间，保证可复现）。
    const float4 world_pos = mul(g_world, float4(vs_input.pos, 1.0));

    // 自定义顶点形变：沿模型空间法线起伏（世界 x/y 驱动的确定性正弦）。
    const float wave = 0.22 * sin(world_pos.x * 2.5) * cos(world_pos.y * 2.0);
    const float3 displaced = vs_input.pos + vs_input.normal * wave;
    const float4 world_pos2 = mul(g_world, float4(displaced, 1.0));

    AsgPSInput ps_output;
    ps_output.pos   = mul(g_mvp, world_pos2);
    ps_output.uv    = vs_input.uv;
    ps_output.color = vs_input.color * g_base_color.rgb;
    // 2026-11-11：`g_normal` 拆成 3 列（payload 240B）⇒ 显式列线性组合。
    // 顺带去掉原 `(float3x3)` 转换（GLSL 不允许 C 风格转换，DG 转译会失败）。
    ps_output.normal = g_normal0.xyz * vs_input.normal.x + g_normal1.xyz * vs_input.normal.y +
                       g_normal2.xyz * vs_input.normal.z;
    ps_output.world  = world_pos2.xyz;
    ps_output.emissive = g_emissive.rgb;
    // v7 M3/M4：`AsgPSInput` 新增的材质插值字段**必须由每个 VS 填**（自定义 VS 也不例外），
    // 否则 PS 读到的是未初始化值（实测：`t1` 的 builtin-vs-ABI 逐位对拍立刻红）。
    ps_output.unlit = 0.0;                        // 自定义着色器不参与 unlit 语义
    ps_output.sheen_color = float3(0.0, 0.0, 0.0); // 同理：不参与 sheen
    ps_output.sheen_roughness = 0.0;
    // v8 ②a：specular / ior —— 填**规范默认**（F0 基线 = 0.04），与内置 VS 同值。
    ps_output.specular = float4(1.0, 1.0, 1.0, 1.0);
    ps_output.ior = 1.5;
    ps_output.clearcoat = float2(0.0, 0.0); // v8 ②b：规范默认（无清漆层）
    ps_output.clearcoat_normal_params = 0.0; // v8 ②c-5：无清漆法线贴图
    return ps_output;
}

// =============================== PS 区 ===============================
#pragma fragment ps_main

Texture2D    g_base_tex;
SamplerState g_base_sampler;
Texture2D    g_emissive_tex; // 本样例不采样自发光贴图，但契约要求声明
SamplerState g_emissive_sampler;

cbuffer LightParams
{
    float4 g_ambient;
    float4 g_directional;
    float4 g_dir;
    float4 g_view_pos;
    float4 g_spec;
};

float4 ps_main(in AsgPSInput ps_input) : SV_Target
{
    const float3 albedo = g_base_tex.Sample(g_base_sampler, ps_input.uv).rgb * ps_input.color;

    const float3 n = normalize(ps_input.normal);
    const float3 l = normalize(g_dir.xyz);
    // 半兰伯特（与内置 max(dot,0) 不同）+ 暖色自发光偏置（与 T2a 样例也不同）。
    const float half_lambert = 0.5 + 0.5 * dot(n, l);
    const float3 light = g_ambient.xyz + g_directional.xyz * half_lambert;
    return float4(albedo * light + ps_input.emissive * 0.15, 1.0);
}
