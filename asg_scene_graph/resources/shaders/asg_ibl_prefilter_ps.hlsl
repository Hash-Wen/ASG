// asg_ibl_prefilter_ps.hlsl —— 镜面 IBL：**GGX importance sampling** → prefiltered cube
// （每面 × 每 mip 一遍，mip 级 = roughness 级）。
//
// 数学照抄 DiligentFX `Shaders/PBR/private/PrefilterEnvMap.psh`（Karis split-sum 第一项），
// 含 `OPTIMIZE_SAMPLES` 的"立体角 → 源图 mip"自适应 —— 不做这步时太阳等高亮小区域
// 会在粗糙度低的面产生明显噪点。
//
// 输出约定：mip 0 = 镜面（roughness 0），最粗 mip = 全糊（roughness 1）。
// 运行时 `asg_ibl.hlsli` 按 `roughness * (ASG_IBL_PREFILTERED_MIP_LEVELS - 1)` 选级。

#include "asg_ibl_bake_env.hlsli"

float3 PrefilterEnvMap(float perceptual_roughness, float3 r)
{
    const uint num_samples = uint(g_ibl_env_params.w);

    // 关键近似（Karis）：N = V = R ⇒ 只按反射方向做单点估计。
    const float3 n = r;
    const float3 v = r;

    const float alpha = perceptual_roughness * perceptual_roughness;

    float3 prefiltered = float3(0.0, 0.0, 0.0);
    float total_weight = 0.0;

    for (uint i = 0u; i < num_samples; ++i)
    {
        const float2 xi = Hammersley2D(i, num_samples);

        const float3 h = ImportanceSampleGGX(xi, perceptual_roughness, n);
        const float3 l = 2.0 * dot(v, h) * h - v;

        const float n_dot_l = clamp(dot(n, l), 0.0, 1.0);
        const float v_dot_h = clamp(dot(v, h), 0.0, 1.0);
        if (n_dot_l > 0.0 && v_dot_h > 0.0)
        {
            const float n_dot_h = clamp(dot(n, h), 0.0, 1.0);

            // 采样 pdf（GGX 法线分布 → 方向 pdf）：pdf = D·NoH / (4·VoH)。
            const float pdf = max(DistributionGGX(n_dot_h, alpha) * n_dot_h / max(4.0 * v_dot_h, 1e-6), 0.0001);

            // alpha == 0（镜面）时不做 mip 自适应，直接采最清晰一级。
            const float mip =
                (alpha == 0.0) ? 0.0 : EnvironmentMipForSample(g_ibl_env_params.w, pdf, l.y, 1.0);

            prefiltered += SampleEnvironment(l, mip) * n_dot_l;
            total_weight += n_dot_l;
        }
    }

    return (total_weight > 0.0) ? prefiltered / total_weight : float3(0.0, 0.0, 0.0);
}

float4 main(in IblBakeVSOut i) : SV_Target
{
    const float3 r = DirectionFromCubeFace(g_ibl_bake.x, i.ndc);
    // a = 1（与 FX 的 0 不同是有意的：我们不做 alpha 混合，值无意义，但 1 更利于排查）
    return float4(PrefilterEnvMap(g_ibl_bake.y, r), 1.0);
}
