// asg_ibl_bake.hlsli —— IBL 烘焙的**单点数学实现**（自研，替代 DiligentFX 的
// ComputeIrradianceMap.psh / PrefilterEnvMap.psh）。
//
// 为什么自研：DiligentFX 从源码构建时**硬性依赖 DiligentTools**（见
// `DiligentFX/CMakeLists.txt` 的 `if(NOT DILIGENT_TOOLS_FOUND) FATAL_ERROR` 与
// `PUBLIC Diligent-AssetLoader/TextureLoader/Imgui`），而 asg 只需要它的 3 个烘焙函数。
// 自研后 DG 依赖面收缩到 **DiligentCore 一个仓库**（可整体 FetchContent）。
//
// 数学来源（逐式对齐，避免"改了不报错、只是画面悄悄不同"）：
//   - 余弦半球采样 / Hammersley / GGX importance sampling → DiligentFX
//     `Shaders/PBR/private/PBR_PrecomputeCommon.fxh`
//   - 等距柱状 UV 映射 → `Shaders/Common/public/ShaderUtilities.fxh`
//     `TransformDirectionToSphereMapUV`（Row0IsNegativeY = false）
//   - split-sum 两项 → Karis 2013（s2013_pbs_epic_notes_v2）
//
// 与运行时采样的契约（`asg_ibl.hlsli`）：
//   - irradiance **已按 π 归一化**（白环境返回 1.0，故运行时乘 albedo 即得漫反射）；
//   - prefiltered 的 **每个 mip 对应一个 roughness**，mip 级数 = ASG_IBL_PREFILTERED_MIP_LEVELS。

#ifndef ASG_IBL_BAKE_HLSLI
#define ASG_IBL_BAKE_HLSLI

#ifndef ASG_PI
#define ASG_PI 3.1415926536
#endif

// 烘焙参数（与 CPU 侧 `ibl_cache.cpp` 的 k_bake_params_floats 布局一致）。
//
// 两个 float4 而非零散字段：cbuffer 需 16 字节对齐，打包成向量最不容易算错。
//   x = 面索引（0..5，BRDF LUT 时不使用）
//   y = perceptual roughness（prefiltered 用；其余忽略）
//   z = 渲染目标宽 / 高（BRDF LUT 的 NdotV 采样需要）
//   w = 渲染目标高 / 采样数
cbuffer IblBakeParams
{
    float4 g_ibl_bake;      // face, roughness, rt_width, rt_height
    float4 g_ibl_env_params; // env_width, env_height, env_mip_count, num_samples
};

// ⚠️ **本文件不声明任何纹理/采样器**：BRDF LUT 不需要环境图，若它也带上
// `Texture2D g_ibl_env`，DG 会因"shader 里有资源、PSO 布局里没有"而拒绝创建 PSO。
// 环境采样相关的声明与函数在 `asg_ibl_bake_env.hlsli`。

struct IblBakeVSOut
{
    float4 pos : SV_Position;
    float2 ndc : TEXCOORD0;
};

// ---------------------------------------------------------------------------
// 采样工具（照抄 FX 的 PBR_PrecomputeCommon.fxh）
// ---------------------------------------------------------------------------
float2 Hammersley2D(uint i, uint n)
{
    // Radical inverse based on http://holger.dammertz.org/stuff/notes_HammersleyOnHemisphere.html
    const uint bits = reversebits(i);
    const float rdi = float(bits) * 2.3283064365386963e-10;
    return float2(float(i) / float(n), rdi);
}

float3 TransformHemisphereSampleToWorld(float3 sample_dir, float3 n)
{
    const float3 up = abs(n.z) < 0.999 ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0);
    const float3 tangent_x = normalize(cross(up, n));
    const float3 tangent_y = cross(n, tangent_x);
    return tangent_x * sample_dir.x + tangent_y * sample_dir.y + n * sample_dir.z;
}

// 余弦加权半球采样（irradiance 用）：pdf = cosθ / π。
// 因为 pdf 里已经带了 cosθ，`ΣL / N` 就等于 `(1/π)∫L·cosθ dω` —— 正是运行时
// `asg_ibl_ambient` 期望的"已按 π 归一化"约定（白环境 → 1.0）。
float3 SampleDirectionCosineHemisphere(float2 xi)
{
    const float phi = 2.0 * ASG_PI * xi.x;
    const float cos_theta = sqrt(saturate(1.0 - xi.y));
    const float sin_theta = sqrt(saturate(xi.y));
    return float3(sin_theta * cos(phi), sin_theta * sin(phi), cos_theta);
}

float3 ImportanceSampleGGX(float2 xi, float perceptual_roughness, float3 n)
{
    const float alpha = perceptual_roughness * perceptual_roughness;
    const float a2 = alpha * alpha;

    const float phi = 2.0 * ASG_PI * xi.x;
    const float cos_theta = sqrt(saturate((1.0 - xi.y) / (1.0 + (a2 - 1.0) * xi.y)));
    const float sin_theta = sqrt(saturate(1.0 - cos_theta * cos_theta));

    const float3 h = float3(sin_theta * cos(phi), sin_theta * sin(phi), cos_theta);
    return TransformHemisphereSampleToWorld(h, n);
}

// GGX 法线分布（prefilter 的 pdf 用）。
float DistributionGGX(float n_dot_h, float alpha)
{
    const float a2 = alpha * alpha;
    const float d = n_dot_h * n_dot_h * (a2 - 1.0) + 1.0;
    return a2 / (ASG_PI * d * d + 1e-12);
}

// Schlick-GGX 几何项（IBL 用 k = α/2），与 Karis 的 BRDF LUT 积分一致。
float GeometrySchlickGGX(float n_dot_v, float roughness)
{
    const float k = (roughness * roughness) / 2.0;
    return n_dot_v / (n_dot_v * (1.0 - k) + k);
}

float GeometrySmith(float n_dot_v, float n_dot_l, float roughness)
{
    return GeometrySchlickGGX(n_dot_v, roughness) * GeometrySchlickGGX(n_dot_l, roughness);
}

// ---------------------------------------------------------------------------
// 方向 ↔ 纹理
// ---------------------------------------------------------------------------

// 立方体面 + NDC → 采样方向。
//
// 面顺序 = D3D/DG 的 `RESOURCE_DIM_TEX_CUBE` 约定：+X, -X, +Y, -Y, +Z, -Z。
// `ndc` 来自全屏三角形，范围 [-1, 1]，**y 向上**。
//
// ⚠️ **符号约定（2026-11-10 修正，勿改回）**：
//   D3D 的 cube 面公式用的是 `v`（**屏幕向下为正**，v = 2*sc.y - 1）；而这里的 `t = ndc.y`
//   **向上为正** ⇒ 代入时 `v = -t`。故各面的 y/z 分量与"直接套 t"**符号相反**。
//   此前把六个面的 t 符号全部写反 ⇒ 烘出的 cube **上下翻转**：程序天空上亮下暗，
//   翻转后物体反射采到的是**地面**（暗），表现为整体偏暗、玻璃面罩失去通透感。
//   （checker_texture 有直接光、几何简单 ⇒ 当时看不出来；DamagedHelmet 的面罩靠环境
//     反射表现，一测即暴露。）
float3 DirectionFromCubeFace(float face, float2 ndc)
{
    const float s = ndc.x;
    const float t = ndc.y; // 向上为正（D3D 公式里的 v 取负）
    const int f = int(face + 0.5);

    float3 dir;
    if (f == 0)
    {
        dir = float3(1.0, t, -s); // +X: (1, v_up, -u)
    }
    else if (f == 1)
    {
        dir = float3(-1.0, t, s); // -X: (-1, v_up, u)
    }
    else if (f == 2)
    {
        dir = float3(s, 1.0, -t); // +Y: (u, 1, -v_up)
    }
    else if (f == 3)
    {
        dir = float3(s, -1.0, t); // -Y: (u, -1, v_up)
    }
    else if (f == 4)
    {
        dir = float3(s, t, 1.0); // +Z: (u, v_up, 1)
    }
    else
    {
        dir = float3(-s, t, -1.0); // -Z: (-u, v_up, -1)
    }
    return normalize(dir);
}

// 方向 → 等距柱状 UV（Row0IsNegativeY = false ⇒ v=0 是 +Y/天顶）。
// 与 asg 的 `create_environment`（CPU 生成天空，v=0 = 天顶）严格一致。
float2 DirectionToSphereMapUV(float3 dir)
{
    const float one_over_pi = 0.3183098862;
    const float latitude = -asin(clamp(dir.y, -1.0, 1.0));
    return one_over_pi * float2(0.5 * atan2(dir.z, dir.x), latitude) + float2(0.5, 0.5);
}

#endif // ASG_IBL_BAKE_HLSLI
