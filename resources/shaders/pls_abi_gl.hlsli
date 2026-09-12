// pls_abi_gl.hlsli —— T1 契约轨的 **GL 端**实现（Diligent OpenGL 后端）。
//
// 用户源在两端**逐字相同**（都写 `#include "pls_abi.hlsli"`）；加载器在 GL 平台把该 include
// 重定向到本文件。两端差异**全部收在这里**，用户侧只依赖函数名与公共成员名：
//   - 纹理是 `Texture2DArray`（全场景打包，draw 之间零纹理切换，见 gl_backend.md §8.4）；
//     采样需要 array slice → 本头声明 `SamplerState` 为 immutable（随纹理名自动关联）；
//   - slice 来自顶点属性（ATTRIB4 主色 / ATTRIB5 自发光，CPU 折入），由 PLS 的 GL VS
//     （record_vs_gl.hlsl）转发到 `PlsPSInput`，包装入口再填进 `PlsFragmentIn.pls_slices`；
//   - `color` 已含材质主色、`pos`/`normal` 已是 world 空间（CPU 折入）——**与现代化端语义一致**，
//     故 ABI 函数无需做任何空间/系数换算。
// 设计权威：docs/planning/t1_contract_abi.md §4.3。

struct PlsFragmentIn
{
    float2 uv;        // 原始 UV
    float3 color;     // 顶点色 × 材质主色（CPU 已折入）
    float3 normal_ws; // 世界空间法线（CPU 已折入）
    float3 world_pos; // 世界空间位置
    float3 emissive;  // 自发光系数（per-draw 常量，flat 语义）
    // 用户自定义参数（CPU 折入顶点属性 ATTRIB7）。⚠️ v4 F.4 收尾的**验证实例**，非承诺能力
    //（ABI core 冻结，扩展走 T2；见 docs/reference/shader_contract.md §13、decisions.md D82）。
    float4 params;
    // ⚠️ ABI 内部成员（GL 端专有）：用户**不得**引用——校验器会拒绝用户源里出现 `pls_slices`
    //    （现代端没有这个成员，用户写了会在现代化端编译失败）。
    float2 pls_slices; // .x = 主色 array slice，.y = 自发光 array slice
};

// ---------------------------------------------------------------------------
// 契约资源（**由本头声明**；名字与 GL 内置程序 record_ps_gl.hlsl 完全一致）
// ---------------------------------------------------------------------------
Texture2DArray g_tex;
SamplerState   g_tex_sampler;
Texture2DArray g_emissive_tex;
SamplerState   g_emissive_tex_sampler;

cbuffer LightParams
{
    float4 g_ambient;
    float4 g_directional;
    float4 g_dir;
    float4 g_view_pos;
    float4 g_spec;
};

// ---------------------------------------------------------------------------
// ABI 函数（白名单）：语义与现代化端实现一致，差异只在"怎么取到纹理与 slice"
// ---------------------------------------------------------------------------

float4 pls_sample_base(PlsFragmentIn f)
{
    return g_tex.Sample(g_tex_sampler, float3(f.uv, f.pls_slices.x));
}

float4 pls_sample_emissive(PlsFragmentIn f)
{
    return g_emissive_tex.Sample(g_emissive_tex_sampler, float3(f.uv, f.pls_slices.y));
}

// 光照：与内置 GL PS（record_ps_gl.hlsl）**逐式一致** → "T1 复刻内置"可逐位对比。
float3 pls_light(float3 normal_ws, float3 world_pos)
{
    const float3 nrm = normalize(normal_ws);
    const float3 light_dir = normalize(g_dir.xyz);
    const float lambert = max(dot(nrm, light_dir), 0.0);

    float spec = 0.0;
    if (lambert > 0.0)
    {
        const float3 view_dir = normalize(g_view_pos.xyz - world_pos);
        const float3 half_dir = normalize(light_dir + view_dir);
        spec = pow(max(dot(nrm, half_dir), 0.0), max(g_spec.x, 1.0));
    }
    return g_ambient.xyz + g_directional.xyz * (lambert + spec);
}
