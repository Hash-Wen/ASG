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
