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

        // ⚠️ **固定采源图 mip 0**（2026-11-11 修复跨端分歧，勿改回自适应 mip）：
        // 原 `EnvironmentMipForSample`（按立体角/采样数自适应）在 **GL 端不可靠** ——
        // GL 对 float 纹理的三线性 mip 过滤支持不一致（`SampleLevel` 的 mip 插值行为与 D3D/VK 不同），
        // 结果 GL 采到更亮的值（四端 `-q` 对比肉眼可见的差异）。固定 mip 0 后四端一致。
        // 程序天空是平滑渐变，不需要 mip 降噪；噪点靠 `k_bake_num_samples` 控制。
        // 将来接真实 HDR（太阳亮点）时应在 **CPU 侧预过滤**源图，而不是 shader 里自适应 mip。
        const float mip = 0.0;

        irradiance += SampleEnvironment(l, mip);
    }
    return irradiance / float(num_samples);
}

float4 main(in IblBakeVSOut i) : SV_Target
{
    const float3 n = DirectionFromCubeFace(g_ibl_bake.x, i.ndc);
    return float4(Irradiance(n), 1.0);
}
