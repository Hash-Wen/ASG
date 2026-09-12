// record.hlsl —— 现代端着色程序（**单文件双入口**，v4 F.4b P1 形态；VK / D3D11 / D3D12 使用）。
//
// 一份源里写 VS 与 PS，用 `#pragma vertex` / `#pragma fragment` 标记入口；加载器
// （backend/shader_loader.h 的 load_shader_program）按 pragma 切成两份源：
//   公共区（第一个 pragma 之前） + VS 区（两 pragma 之间） → VS 编译单元（不含 PS 资源）
//   公共区（第一个 pragma 之前） + PS 区（第二个 pragma 之后） → PS 编译单元（不含 DrawItem）
// 两侧各自过契约校验（docs/reference/shader_contract.md §2）。
//
// 本文件的结构亦即**外部 shader 的书写样板**（契约文档 §7 / §11）。
//
// 现代端形态：per-draw 数据走 uniform 槽（cbuffer DrawItem）；纹理为独立 mip 纹理 +
// per-material SRB（`UseCombinedTextureSamplers = False`）。
// 走甲（契约 §4.2）：VS 把 PS 需要的 per-draw 值全部算好并经 PlsPSInput 传给 PS
// → **PS 不声明 DrawItem**。
//
// GL 后端不使用本文件（DG GL 不按 draw 重放 per-draw 状态）——见 record_vs_gl.hlsl /
// record_ps_gl.hlsl。两份实现语义一致，**不合并成条件编译**：实测 DG 的 HLSL→GLSL 转换
// 对含条件分支的双 main 源不稳定（报 "OpenGL requires main to take no parameters"）。
//
// MVP 乘法约定：CPU 侧 mat4 为列主序，shader 用「矩阵 × 列向量」mul(g_mvp, pos)。

#include "pls_psinput.hlsli"

// =============================== VS 区 ===============================
#pragma vertex vs_main

cbuffer SceneAttribs
{
    float4x4 g_mvp;
};

// per-draw uniform 槽（每 draw 一段；SRB 变量经 SetBufferRange + SetBufferOffset 指向本段）。
// 布局与 backend/draw_item.h 的 DrawItemData 严格对齐：内容 192B，槽对齐 256B。
cbuffer DrawItem
{
    float4x4 g_world;      // 世界矩阵（列主序）
    float4x4 g_normal;     // world 的逆转置（法线变换，非均匀缩放安全）
    float4   g_base_color; // 材质主色系数（× 顶点色）
    float4   g_emissive;   // 自发光系数（经 PlsPSInput.emissive 传给 PS）
    float4   g_tex_slices; // 现代端不使用；必须保留以保持槽布局与 CPU 侧一致
    float4   g_params;     // 用户自定义参数（v4 F.4 收尾**验证实例**，见 shader_contract.md §13）
};

struct VSInput
{
    float3 pos    : ATTRIB0;
    float2 uv     : ATTRIB1;
    float3 color  : ATTRIB2;
    float3 normal : ATTRIB3;
};

PlsPSInput vs_main(in VSInput vs_input)
{
    PlsPSInput ps_output;
    const float4 world_pos = mul(g_world, float4(vs_input.pos, 1.0));
    ps_output.pos = mul(g_mvp, world_pos);
    ps_output.uv  = vs_input.uv;
    // 材质主色在 shader 内与顶点色相乘（GL 变体在 CPU 侧折入；因系数为逐几何常量，
    // 与插值可交换：lerp(c×f) == lerp(c)×f）。
    ps_output.color  = vs_input.color * g_base_color.rgb;
    ps_output.normal = mul((float3x3)g_normal, vs_input.normal);
    ps_output.world  = world_pos.xyz;
    // 走甲：自发光系数随接口传给 PS（nointerpolation → GLSL flat，不参与插值）。
    ps_output.emissive = g_emissive.rgb;
    // v4 F.4 收尾（验证实例）：自定义参数随接口传给 PS（nointerpolation = per-draw 常量语义）。
    ps_output.params = g_params;
    return ps_output;
}

// =============================== PS 区 ===============================
#pragma fragment ps_main

Texture2D    g_base_tex;
SamplerState g_base_sampler;
Texture2D    g_emissive_tex;
SamplerState g_emissive_sampler;

// 整帧灯参（每帧每录制 ctx Map，cbuffer 20 floats，与 backend/light_params.h 对齐）。
cbuffer LightParams
{
    float4 g_ambient;
    float4 g_directional;
    float4 g_dir;
    float4 g_view_pos;
    float4 g_spec;
};

//   final = albedo × (ambient + directional×(lambert + spec)) + emissive
//   albedo   = g_base_tex × color（color = 顶点色 × 材质主色，VS 已乘）
//   emissive = g_emissive_tex × ps_input.emissive（无自发光贴图时 SRB 绑白纹理、系数为 0）
float4 ps_main(in PlsPSInput ps_input) : SV_Target
{
    const float3 albedo = g_base_tex.Sample(g_base_sampler, ps_input.uv).rgb * ps_input.color;
    const float3 emissive =
        g_emissive_tex.Sample(g_emissive_sampler, ps_input.uv).rgb * ps_input.emissive;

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
