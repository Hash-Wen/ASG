// asg_ibl_brdf_ps.hlsl —— split-sum 第二项：**BRDF LUT**（与环境无关，一张表跨场景复用）。
//
// 输入 = (N·V, roughness) 两个参数，输出 = (scale, bias) 两个系数：
//     f0 * scale + bias
// 这是 Karis 2013 的标准近似（s2013_pbs_epic_notes_v2 §"Pre-Integrated BRDF"），
// 与 FX 的 `PreintegratedGGX` 同一套公式；采样数由 CPU 侧传入。
//
// ⚠️ 本 PS **不需要环境图**（故只 include 纯数学版）：若带上 `Texture2D g_ibl_env` 声明，
//    DG 会因"shader 资源不在 PSO 布局里"拒绝创建 PSO。

#include "asg_ibl_bake.hlsli"

// 单个 (N·V, roughness) 的积分：GGX importance sampling 求两项系数。
float2 IntegrateBRDF(float n_dot_v, float roughness)
{
    const uint num_samples = uint(g_ibl_env_params.w);

    const float3 v = float3(sqrt(saturate(1.0 - n_dot_v * n_dot_v)), 0.0, n_dot_v);
    const float3 n = float3(0.0, 0.0, 1.0);

    // 近似为常量光照（L = 1）：这一项的积分只与 N·V 和 roughness 有关。
    float scale = 0.0;
    float bias = 0.0;

    for (uint i = 0u; i < num_samples; ++i)
    {
        const float2 xi = Hammersley2D(i, num_samples);

        const float3 h = ImportanceSampleGGX(xi, roughness, n);
        const float3 l = 2.0 * dot(v, h) * h - v;

        const float n_dot_l = saturate(l.z);
        const float n_dot_h = saturate(h.z);
        const float v_dot_h = saturate(dot(v, h));
        if (n_dot_l > 0.0)
        {
            // G_Vis：把"入射光可见部分"折算成权重（Karis 的 G/(4·NoL·NoV) 消去后即此式）。
            const float g = GeometrySmith(n_dot_v, n_dot_l, roughness);
            const float g_vis = (g * v_dot_h) / max(n_dot_h * n_dot_v, 1e-6);
            const float fc = pow(1.0 - v_dot_h, 5.0);

            scale += (1.0 - fc) * g_vis;
            bias += fc * g_vis;
        }
    }

    return float2(scale, bias) / float(num_samples);
}

float4 main(in IblBakeVSOut i) : SV_Target
{
    // NDC → LUT 的 (N·V, roughness)。
    //   u = NDC.x（左 = N·V 0 → 右 = 1）
    //   v = roughness，**v = 0 在顶部**（NDC.y = +1）—— 与 asg_ibl.hlsli 采样
    //   `float2(n_dot_v, roughness)` 的纹理坐标约定一致。
    const float2 uv = float2(i.ndc.x * 0.5 + 0.5, 0.5 - i.ndc.y * 0.5);

    const float n_dot_v = clamp(uv.x, 1e-3, 1.0);
    const float roughness = clamp(uv.y, 0.0, 1.0);

    const float2 brdf = IntegrateBRDF(n_dot_v, roughness);
    return float4(brdf, 0.0, 1.0);
}
