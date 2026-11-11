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

            // ⚠️ **固定采源图 mip 0**（2026-11-11 修复跨端分歧）：
            // 原实现的 `EnvironmentMipForSample`（按立体角/采样数自适应 mip）在 **GL 端不可靠** ——
            // GL 对 float 纹理的三线性 mip 过滤支持不一致（`SampleLevel` 的 mip 插值行为与 D3D/VK 不同），
            // 导致同一份天空在 GL 上采到更亮的值（四端对拍肉眼可见）。实测：把 mip 固定 0 后
            // **四端明暗一致**（`-q` 对比）。程序天空是平滑渐变，本就不需要 mip 降噪；
            // 噪点靠采样数（`k_bake_num_samples`）控制。将来接真实 HDR（有太阳亮点）时，
            // 应在 **CPU 侧预过滤**源图，而不是依赖 shader 的 mip 自适应。
            const float mip = 0.0;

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
