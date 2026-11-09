// asg_ibl_irradiance_ps.hlsl —— 漫反射 IBL：**余弦半球卷积** → irradiance cube（每面一遍）。
//
// 数学照抄 DiligentFX `Shaders/PBR/private/ComputeIrradianceMap.psh`（含 OPTIMIZE_SAMPLES
// 的 mip 自适应），保证与替换前的烘焙结果同尺度。
//
// 输出约定：**已按 π 归一化**（白环境 → 1.0）。运行时 `asg_ibl_ambient` 里
// `diffuse_color * irradiance` 直接成立，不需要再除 π。

#include "asg_ibl_bake_env.hlsli"

float3 Irradiance(float3 n)
{
    const uint num_samples = uint(g_ibl_env_params.w);

    float3 tangent, bitangent;
    // 与 FX 的 BasisFromNormal 一致（N 的 y 分量大时换参考轴，避免退化）。
    tangent = normalize(cross(n, abs(n.y) > 0.5 ? float3(1.0, 0.0, 0.0) : float3(0.0, 1.0, 0.0)));
    bitangent = cross(tangent, n);

    float3 irradiance = float3(0.0, 0.0, 0.0);
    for (uint i = 0u; i < num_samples; ++i)
    {
        const float2 xi = Hammersley2D(i, num_samples);

        // 余弦加权采样：pdf = cosθ/π ⇒ 直接平均即得 (1/π)∫L·cosθ dω。
        const float3 local_dir = SampleDirectionCosineHemisphere(xi);
        const float3 l = normalize(local_dir.x * tangent + local_dir.y * bitangent + local_dir.z * n);

        // 自适应 mip：抑制 HDR 亮点（太阳）在 irradiance 上产生的亮度尖刺。
        const float pdf = saturate(local_dir.z) / ASG_PI;
        const float mip = EnvironmentMipForSample(g_ibl_env_params.w, max(pdf, 1e-6), l.y, 0.5);

        irradiance += SampleEnvironment(l, mip);
    }
    return irradiance / float(num_samples);
}

float4 main(in IblBakeVSOut i) : SV_Target
{
    const float3 n = DirectionFromCubeFace(g_ibl_bake.x, i.ndc);
    return float4(Irradiance(n), 1.0);
}
