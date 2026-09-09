// record_ps.hlsl —— 像素着色器（texture array 采样 × 顶点色 × 前向光照）。
// E.4 光照模型（Blinn-Phong，前向、帧粒度 uniform——GL 安全）：
//   final = albedo × (ambient + directional×(lambert + spec×lightColor))
// albedo = texture(g_tex, float3(uv, slice)) × color（color 已含顶点色×材质
// base_color_factor，见 GeometryCache 打包）。无贴图几何经全白 slice 兜底。
Texture2DArray g_tex;
SamplerState   g_tex_sampler;

// 整帧灯参（record() 每帧每录制 ctx Map，cbuffer 20 floats，与 CPU 侧 pack 对齐）：
//   g_ambient      .xyz = 环境光辐照（color×intensity）
//   g_directional  .xyz = 平行光辐照（color×intensity）
//   g_dir          .xyz = 表面指向光源的方向（单位化；由 DirectionalLight.direction 取反）
//   g_view_pos     .xyz = 相机世界位置（spec）
//   g_spec         .x   = 高光幂（shininess），.yzw 预留
cbuffer LightParams
{
    float4 g_ambient;
    float4 g_directional;
    float4 g_dir;
    float4 g_view_pos;
    float4 g_spec;
};

struct PSInput
{
    float4 pos    : SV_Position;
    float2 uv     : TEXCOORD0;
    float3 color  : COLOR0;
    float3 normal : TEXCOORD1;
    float3 world  : TEXCOORD2;
    float  slice  : TEXCOORD3;
};

void main(in PSInput ps_input, out float4 out_color : SV_Target)
{
    const float3 albedo = g_tex.Sample(g_tex_sampler, float3(ps_input.uv, ps_input.slice)).rgb *
                          ps_input.color;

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
    out_color = float4(albedo * light, 1.0);
}
