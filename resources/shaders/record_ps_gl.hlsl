// record_ps_gl.hlsl —— GL 兼容变体像素着色器（v4 F.2 分叉，仅 DG GL 后端使用）。
// 与 record_vs_gl.hlsl 配套：slice 来自顶点属性（CPU 折入路线），光照模型与 record_ps.hlsl
// 的现代变体一致（Blinn-Phong，帧粒度 uniform）。
//
//   final = albedo × (ambient + directional×(lambert + spec)) + emissive
//   albedo   = texture(g_tex, float3(uv, slice)) × color（color 已含顶点色×材质主色）
//   emissive = texture(g_emissive_tex, float3(uv, emissive_slice)) × ps_input.emissive
//              （无自发光贴图时该 slice 指向白层、系数为 0 → 不改变画面）
//
// v4 F.4：接口结构体由 include 给出（GL 平台展开为 pls_psinput_gl.hlsli，含 slice 类成员）；
// 用户侧只需依赖成员名（契约文档 §4.3）。

#include "pls_psinput.hlsli"

Texture2DArray g_tex;
SamplerState   g_tex_sampler;
Texture2DArray g_emissive_tex;
SamplerState   g_emissive_tex_sampler;

// 整帧灯参（每帧每录制 ctx Map，cbuffer 20 floats，与 backend/light_params.h 对齐）。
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
    const float3 albedo = g_tex.Sample(g_tex_sampler, float3(ps_input.uv, ps_input.slice)).rgb *
                          ps_input.color;
    const float3 emissive = g_emissive_tex
                                .Sample(g_emissive_tex_sampler,
                                        float3(ps_input.uv, ps_input.emissive_slice))
                                .rgb *
                            ps_input.emissive;

    const float3 nrm = normalize(ps_input.normal);

    // 平行光（g_dir.xyz = 表面→光源）。无平行光时 g_dir 为 0，diffuse 恒 0。
    const float3 light_dir = normalize(g_dir.xyz);
    const float lambert = max(dot(nrm, light_dir), 0.0);

    // spec：Blinn 半程向量（仅在受光面计算，避免背光高光）。
    float spec = 0.0;
    if (lambert > 0.0)
    {
        const float3 view_dir = normalize(g_view_pos.xyz - ps_input.world);
        const float3 half_dir = normalize(light_dir + view_dir);
        spec = pow(max(dot(nrm, half_dir), 0.0), max(g_spec.x, 1.0));
    }

    const float3 light = g_ambient.xyz + g_directional.xyz * (lambert + spec);
    // 自发光是加项（不参与光照，与 glTF emissive 语义一致）。
    return float4(albedo * light + emissive, 1.0);
}
