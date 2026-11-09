// asg_ibl_bake_env.hlsli —— IBL 烘焙中**需要环境源图**的部分（irradiance / prefiltered）。
//
// 与 `asg_ibl_bake.hlsli`（纯数学，无资源）分开的理由见后者文件头：BRDF LUT 不需要
// 环境图，共用一份带纹理声明的 include 会让 DG 报"shader 资源不在 PSO 布局里"。
//
// 采样器命名 `<纹理名>_sampler`：现代端由 SRB 显式绑定，GL 端由 DG 关联进 combined
// sampler（与 asg_ibl.hlsli 同一约定）。

#ifndef ASG_IBL_BAKE_ENV_HLSLI
#define ASG_IBL_BAKE_ENV_HLSLI

#include "asg_ibl_bake.hlsli"

// 环境源图：等距柱状 **HDR**（RGBA32F + 完整 mip 链，由 `ibl_cache` 创建）。
Texture2D g_ibl_env;
SamplerState g_ibl_env_sampler;

// 单像素立体角（等距柱状）：宽度对应经度（2π），高度对应纬度（π）。
// 沿用 FX 的 `ComputeSphereMapPixelSolidAngle`（其 width/height 与调用点一一对应）。
float SphereMapPixelSolidAngle(float width, float height, float theta, float gamma)
{
    const float d_theta = ASG_PI / width;
    const float d_phi = 2.0 * ASG_PI / height;
    return d_phi * (cos(theta - 0.5 * d_theta * gamma) - cos(theta + 0.5 * d_theta * gamma));
}

// 采样环境源图。`mip` 由采样数/立体角自适应（抗 HDR 亮点噪点，见 FX 注释）。
float3 SampleEnvironment(float3 dir, float mip)
{
    return g_ibl_env.SampleLevel(g_ibl_env_sampler, DirectionToSphereMapUV(dir), mip).rgb;
}

// 采样数自适应 mip：抽样立体角越大，就用越粗的 mip（抑制太阳这类高频亮点的噪点）。
float EnvironmentMipForSample(float num_samples, float pdf, float sample_dir_y, float gamma)
{
    const float omega_s = 1.0 / max(num_samples * pdf, 1e-10);
    const float omega_p = SphereMapPixelSolidAngle(g_ibl_env_params.x, g_ibl_env_params.y,
                                                   acos(clamp(sample_dir_y, -1.0, 1.0)), gamma);
    return clamp(0.5 * log2(omega_s / max(omega_p, 1e-10)) + 1.0, 0.0, g_ibl_env_params.z - 1.0);
}

#endif // ASG_IBL_BAKE_ENV_HLSLI
