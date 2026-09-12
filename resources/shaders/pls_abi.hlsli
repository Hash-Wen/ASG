// pls_abi.hlsli —— T1 契约轨（`pls_*()` ABI）的**现代化端**实现（VK / D3D11 / D3D12）。
//
// T1 的含义：用户**只写一个材质函数** `pls_material(PlsFragmentIn)`，调用 `pls_*()` 取数据/采样/光照；
// 资源声明与 PS 入口由 PLS 提供（本头 + `pls_ps_modern.hlsl`），**同一份用户源四端通用**。
// 设计权威：docs/planning/t1_contract_abi.md（状态：设计已定，实现中）。
//
// ⚠️ 本文件由 PLS 维护。用户 shader 通过 `#include "pls_abi.hlsli"` 引用；GL 平台加载时本 include 会被
//    重定向到 `pls_abi_gl.hlsli`（**用户只依赖函数名与公共成员名**，两端文件内容不同但接口一致）。
//
// 契约要点（用户必须遵守）：
//   - 必须实现 `float4 pls_material(PlsFragmentIn f)`；
//   - **不得**声明任何契约资源名（SceneAttribs / LightParams / 纹理与采样器）——本头已声明；
//   - **不得**引用 `pls_slices`（GL 端专有的 ABI 内部成员）；
//   - 只允许调用白名单内的 `pls_*` 函数（pls_sample_base / pls_sample_emissive / pls_light）；
//   - SM ≤ 5.1（D3D11 无 DXC）。
// 违反任一条会被加载期校验器拒绝（backend/shader_loader.cpp，名单真源 backend/shader_contract.h）。

struct PlsFragmentIn
{
    float2 uv;        // 原始 UV（未做任何 tiling/atlas 变换）
    float3 color;     // 顶点色 × 材质主色（VS 已乘）
    float3 normal_ws; // 世界空间法线（world 的逆转置变换后结果，未归一化）
    float3 world_pos; // 世界空间位置
    float3 emissive;  // 自发光系数（per-draw 常量，flat 语义）
    // 用户自定义参数（per-draw 常量，flat 语义）。
    // ⚠️ v4 F.4 收尾的**验证实例**，**不是**已承诺的正式能力：ABI core 保持冻结，扩展能力
    //    走 T2 自声明轨（见 docs/reference/shader_contract.md §13、decisions.md D82）。
    float4 params;
};

// ---------------------------------------------------------------------------
// 契约资源（**由本头声明**；名字与内置程序 record.hlsl 完全一致 → 共用同一 SRB 布局）
// ---------------------------------------------------------------------------
Texture2D    g_base_tex;
SamplerState g_base_sampler;
Texture2D    g_emissive_tex;
SamplerState g_emissive_sampler;

cbuffer LightParams
{
    float4 g_ambient;
    float4 g_directional;
    float4 g_dir;
    float4 g_view_pos;
    float4 g_spec;
};

// ---------------------------------------------------------------------------
// ABI 函数（白名单）
// ---------------------------------------------------------------------------

float4 pls_sample_base(PlsFragmentIn f)
{
    return g_base_tex.Sample(g_base_sampler, f.uv);
}

float4 pls_sample_emissive(PlsFragmentIn f)
{
    return g_emissive_tex.Sample(g_emissive_sampler, f.uv);
}

// 光照：与内置 PS（record.hlsl）**逐式一致**（Blinn-Phong；g_dir 为"表面→光源"）
// → "T1 复刻内置"可用逐位对拍判定（见 t1_contract_abi.md §6 T1-P1）。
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
