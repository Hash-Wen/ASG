// user/example_ps.hlsl —— **用户自定义像素着色器样例**（v4 F.4b-2，T2a 轨）。
//
// 接入方式：`material->shader = "user/example_ps.hlsl"`（文件名相对 shaders/，支持子目录）。
// 契约（docs/reference/shader_contract.md）：
//   - **只写 PS**（VS 由 asg 固定提供：record.hlsl 的 VS 区；接口结构体 PlsPSInput）；
//   - 入口名固定 `main`；
//   - 必须声明契约要求的资源名（校验器按名检查，缺一即拒）：
//       cbuffer LightParams + g_base_tex / g_emissive_tex / g_base_sampler / g_emissive_sampler；
//   - **不得**声明 DrawItem（per-draw 值经 PlsPSInput 传入）；
//   - SM ≤ 5.1（D3D11 无 DXC）；
//   - 仅现代三端（VK/D3D11/D3D12）；GL 端会显式拒绝并回退内置着色。
//
// 本样例故意做出与内置不同的效果（双段 toon），便于肉眼/对拍确认自定义 PS 生效。

#include "pls_psinput.hlsli" // 契约结构体（asg 提供；GL 平台会重定向到 GL 实现）
#include "common.hlsli"      // 同级共享头（验证「include 优先相对 includer 目录」）

Texture2D    g_base_tex;
SamplerState g_base_sampler;
Texture2D    g_emissive_tex; // 本样例不采样自发光，但契约要求声明（校验器按名检查）
SamplerState g_emissive_sampler;

cbuffer LightParams
{
    float4 g_ambient;
    float4 g_directional;
    float4 g_dir;
    float4 g_view_pos;
    float4 g_spec;
};

float4 main(in PlsPSInput ps_input) : SV_Target
{
    const float3 albedo = g_base_tex.Sample(g_base_sampler, ps_input.uv).rgb * ps_input.color;

    const float3 n = normalize(ps_input.normal);
    const float3 l = normalize(g_dir.xyz);
    const float ndl = max(dot(n, l), 0.0);

    // 双段 toon（与内置的 Blinn-Phong + spec 明显不同）。
    const float3 light = g_ambient.xyz + g_directional.xyz * pls_toon_ramp(ndl);
    return float4(albedo * light, 1.0);
}
