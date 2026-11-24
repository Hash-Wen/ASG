// asg_material.hlsli -- shared material shading helpers
//
// v8 ②a (2026-11-24): F0 computation was hard-coded in 6 places (4 built-in PS + 2 ABI
// implementations). `scene_diff --scene t1 / t1mr` requires "T1 replica == built-in"
// BIT-EXACT (max = 0), so any drift between those copies (even operator order) shows up as
// a 1-ulp difference and turns the gate red. Hence this single source of truth.
#pragma once

// Dielectric F0 (glTF spec, KHR_materials_ior + KHR_materials_specular):
//   dielectric_f0 = min( ((ior - 1) / (ior + 1))^2 * specularColorFactor, 1.0 ) * specularFactor
// Spec defaults: ior = 1.5, specularColor = (1,1,1), specularFactor = 1
//   => ((0.5) / (2.5))^2 = 0.04  -- identical to the literal `0.04` used since v5 G2.
float3 asg_dielectric_f0(float ior, float3 specular_color, float specular_factor)
{
    const float f = (ior - 1.0) / (ior + 1.0);
    return min(f * f * specular_color, float3(1.0, 1.0, 1.0)) * specular_factor;
}

// Full F0: metals use albedo, dielectrics use the ior/specular baseline above.
float3 asg_f0(float3 albedo, float metallic, float ior, float3 specular_color, float specular_factor)
{
    return lerp(asg_dielectric_f0(ior, specular_color, specular_factor), albedo, metallic);
}

// Spec-default F0 -- used by the frozen T1 ABI (`asg_pbr` signature is locked by D82 and
// carries no specular/ior). With spec defaults this is bit-identical to the literal 0.04.
// ⚠️ Assets that DO declare KHR_materials_specular / KHR_materials_ior cannot be reproduced
//    through `asg_pbr`; use the T2 track (custom VS/PS) for those.
float3 asg_f0_default(float3 albedo, float metallic)
{
    return asg_f0(albedo, metallic, 1.5, float3(1.0, 1.0, 1.0), 1.0);
}

// 清漆层（KHR_materials_clearcoat, v8 ②b）：叠加在基材 BRDF 之上的**独立镜面层**。
//   固定 F0 = 0.04（规范），自己的粗糙度（`clearcoatRoughnessFactor`），整体强度乘 `clearcoat_factor`。
//   `clearcoat_factor == 0` ⇒ 返回值**恒为 0** ⇒ 现有资产逐位不变（构造性，②b-2 的判据支点）。
//
// ⚠️ 这是**近似**：未做基材的能量衰减（真实模型里清漆层反射掉的能量应从基材扣除）。
//    理由：a) 衰减系数依赖视角，会让 4 个 PS 的 `diffuse_color` 从常量变成逐像素量，改动面陡增；
//         b) 本项目的门禁是「逐位对拍」，无衰减的实现更稳定；
//         c) 视觉上清漆层的主要效果（多一层锐利高光）由本项即可体现。
float3 asg_clearcoat_spec(float n_dot_v, float n_dot_l, float n_dot_h, float v_dot_h,
                          float clearcoat_factor, float clearcoat_roughness)
{
    const float alpha = max(clearcoat_roughness * clearcoat_roughness, 1e-3);
    const float alpha2 = alpha * alpha;
    const float d_denom = n_dot_h * n_dot_h * (alpha2 - 1.0) + 1.0;
    const float d = alpha2 / max(3.14159265 * d_denom * d_denom, 1e-6);
    const float k = alpha * 0.5;
    const float g = (n_dot_v / (n_dot_v * (1.0 - k) + k)) * (n_dot_l / (n_dot_l * (1.0 - k) + k));
    // F0 固定 0.04（**不**乘 factor，否则 Fresnel 项会在 factor=0 时仍非零）。
    const float3 f0 = float3(0.04, 0.04, 0.04);
    const float3 f = f0 + (1.0 - f0) * pow(1.0 - v_dot_h, 5.0);
    // factor 作为整体强度缩放 ⇒ factor = 0 时精确为 0。
    return (d * g) * f * clearcoat_factor / max(4.0 * n_dot_v * n_dot_l, 1e-4);
}
