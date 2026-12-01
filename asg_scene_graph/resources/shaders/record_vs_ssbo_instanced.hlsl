// record_vs_ssbo_instanced.hlsl —— 现代端 **SSBO 驱动**实例化着色程序（v7 `V7.2`；VK / D3D11 / D3D12）。
//
// 与 `record_instanced.hlsl` **逐字同源**，只换 VS 段的两处：
//   ① 逐实例 T/R/S **不再走顶点属性**（槽 1），改从 `StructuredBuffer g_instances` 读（每实例 3 个 vec4：
//      [i*3+0]=(T.xyz, radius) / [i*3+1]=quat / [i*3+2]=(S.xyz, 0)，见 `backend/instance_data.h`）；
//   ② 实例索引由 GPU 剔除决定：`SV_InstanceID` → `g_visible[id]` → `g_instances[idx*3+k]`
//      （`g_visible` = `asg_cull_cs.hlsl` 的输出，`[N]` 是计数槽）。
// ⇒ 减去顶点属性后，**可见实例数可以由 GPU 决定**（一次 `DrawIndexedIndirect` 画完）。
//
// PS 段**逐字不变**（与 `record_instanced.hlsl` 完全相同）—— 两份实现画面必须像素级可比。
//
// ⚠️ **GL 不使用本文件**：DG GL 不按 draw 重放 SRV/UAV 绑定（`gl_backend.md` §8.3 + `compute.md` §10 实测），
//    GL 继续走 `record_vs_gl_instanced.hlsl` 的逐实例属性路径（没有 GPU 剔除）。
// ⚠️ 与 `record_instanced.hlsl` 的已知差异：**逐实例颜色（`inst_c`）暂不在 SSBO 布局里** ⇒ 本文件恒用
//    顶点色 × 材质主色（逐实例颜色只在属性路径生效）。

#include "asg_psinput.hlsli"
// v8 ②a：F0（ior + specular）计算的**唯一实现**，与 T1 ABI 共用（逐位一致的前提）。
#include "asg_material.hlsli"

// =============================== VS 区 ===============================
#pragma vertex vs_main

cbuffer SceneAttribs
{
    float4x4 g_mvp;
};

// per-draw 数据槽（v8：cbuffer → StructuredBuffer）。布局与字段宏见 asg_draw_item.hlsli。
#include "asg_draw_item.hlsli"

// 实例 SSBO（`backend/instance_data.h::build_instance_gpu_data` 的产物，每实例 3 个 vec4）。
StructuredBuffer<float4> g_instances;

// 可见实例索引（`asg_cull_cs.hlsl` 的产物：`[0..N-1]` 索引，`[N]` 计数）。
StructuredBuffer<uint> g_visible;

struct VSInput
{
    // 只有**逐顶点**属性（ATTRIB0~3）；逐实例数据改从 SSBO 读 ⇒ 槽 1 不再需要。
    float3 pos    : ATTRIB0;
    float2 uv     : ATTRIB1;
    float3 color  : ATTRIB2;
    float3 normal : ATTRIB3;
};

// 单位化四元数（口径同 `record_instanced.hlsl`：非单位先归一、零 ⇒ 单位旋转）。
float4 asg_instance_rotation(float4 q)
{
    const float len2 = dot(q, q);
    return len2 > 1e-12 ? q * rsqrt(len2) : float4(0.0, 0.0, 0.0, 1.0);
}

// 绕四元数旋转向量（同 `record_instanced.hlsl`：v' = v + 2·cross(q.xyz, cross(q.xyz, v) + q.w·v)）。
float3 asg_rotate_by_quat(float3 v, float4 q)
{
    const float3 t = cross(q.xyz, v) + q.w * v;
    return v + 2.0 * cross(q.xyz, t);
}

AsgPSInput vs_main(in VSInput vs_input, in uint instance_id : SV_InstanceID)
{
    AsgPSInput ps_output;

    // 可见列表 → 真实实例下标 → SSBO 三元组。
    const uint instance_index = g_visible[instance_id];
    const float4 t_r = g_instances[instance_index * 4u + 0u];      // (T.xyz, radius)
    const float4 q   = g_instances[instance_index * 4u + 1u];      // quat
    const float3 s   = g_instances[instance_index * 4u + 2u].xyz;  // scale
    const float3 c   = g_instances[instance_index * 4u + 3u].rgb;  // 逐实例颜色

    const float4 rotation = asg_instance_rotation(q);
    // 逐实例变换在**内层**：先 S → R → T，再乘父级 `g_world`（与 `record_instanced.hlsl` 同式）。
    const float3 instance_pos = asg_rotate_by_quat(vs_input.pos * s, rotation) + t_r.xyz;
    const float4 world_pos = mul(g_world, float4(instance_pos, 1.0));
    ps_output.pos = mul(g_mvp, world_pos);
    ps_output.uv  = vs_input.uv;
    // 逐实例颜色（与属性路径 `ATTRIB7` 同语义；`colors` 缺省 = (1,1,1) ⇒ 退化为逐顶点色）。
    ps_output.color  = vs_input.color * c * g_base_color.rgb;
    // 法线：逐实例的逆缩放 + 旋转（`M_i⁻ᵀ` 的方向部分 = R · S⁻¹），再乘父级 `g_normal`。
    // v7 `M7`：同上（逐行点积）。
    const float3 n_ls2 = asg_rotate_by_quat(vs_input.normal / s, rotation);
    // 2026-11-11：`g_normal` 拆成 3 列（payload 240B）⇒ 显式列线性组合（与 `mul(mat4, v)` 等价）。
    ps_output.normal =
        g_normal0.xyz * n_ls2.x + g_normal1.xyz * n_ls2.y + g_normal2.xyz * n_ls2.z;
    ps_output.world  = world_pos.xyz;
    ps_output.emissive = g_emissive.rgb;
    ps_output.params = g_params;
    ps_output.mr = g_pbr.xy;
    ps_output.alpha_params = g_alpha.xyz;
    ps_output.occlusion = g_surface.x;
    ps_output.normal_params = g_surface.y;
    ps_output.unlit = g_material_flags.x; // v7 M3: unlit 开关（PS 经 AsgPSInput 读）
    ps_output.sheen_color = g_material_flags.yzw;  // v7 M4: sheen 颜色
    ps_output.sheen_roughness = g_surface.z;      // v7 M4: sheen 粗糙度（借 spare）
    // v8 ②a：specular (factor + color) 与 ior（per-draw 常量，经接口传给 PS）。
    ps_output.specular = g_specular;
    ps_output.ior = g_ior_block.x;
    ps_output.clearcoat = float2(g_clearcoat, g_clearcoat_roughness); // v8 ②b
    ps_output.clearcoat_normal_params = g_surface.w;                  // v8 ②c-5：清漆法线强度
    return ps_output;
}

// =============================== PS 区（与 record_instanced.hlsl 逐字相同）===============================
#pragma fragment ps_main

Texture2D    g_base_tex;
SamplerState g_base_sampler;
Texture2D    g_emissive_tex;
SamplerState g_emissive_sampler;
Texture2D    g_mr_tex;
SamplerState g_mr_sampler;
Texture2D    g_occlusion_tex;
SamplerState g_occlusion_sampler;
Texture2D    g_normal_tex;
SamplerState g_normal_sampler;
// v8 ②c：清漆层强度贴图（glTF `clearcoatTexture`，**R 通道**，线性数据；无贴图 ⇒ 白纹理）。
Texture2D    g_clearcoat_tex;
SamplerState g_clearcoat_sampler;
// v8 ②c-2：清漆层**粗糙度**贴图（glTF `clearcoatRoughnessTexture`，**G 通道**，线性数据）。
Texture2D    g_clearcoat_roughness_tex;
SamplerState g_clearcoat_roughness_sampler;
// v8 ②c-3：specular 强度贴图（**A 通道**，线性数据）。
Texture2D    g_specular_tex;
SamplerState g_specular_sampler;
// v8 ②c-4：specular **颜色**贴图（**RGB**，sRGB）。
Texture2D    g_specular_color_tex;
SamplerState g_specular_color_sampler;
// v8 ②c-5：清漆层独立法线贴图（RGB，线性）。
Texture2D    g_clearcoat_normal_tex;
SamplerState g_clearcoat_normal_sampler;

// 「屏幕导数推 TBN」的单点实现（`B` 路线）。现代三端 `ddy` 与 HLSL 语义一致。
#ifdef ASG_IS_GL
// GL：窗口 y 向上且 DG 未对导数补偿 ⇒ ddy 必须整体取反（见 asg_tbn.hlsli 头注释）。
#define ASG_DDY(v) (-(ddy(v)))
#else
#define ASG_DDY(v) ddy(v)
#endif
#include "asg_tbn.hlsli"

// 整帧灯参（ABI 冻结面：不得追加/重排）。
cbuffer LightParams
{
    float4 g_ambient;
    float4 g_directional;
    float4 g_dir;
    float4 g_view_pos;
    float4 g_spec;
};

// 多光源数组（布局真源 = backend/light_array.h）。
cbuffer LightArray
{
    float4 g_light_counts;      // x = 平行光数, y = 点光数, z = 聚光数
    float4 g_dir_light[4];      // xyz = 表面→光源单位向量, w = angle_subtended
    float4 g_dir_color[4];      // rgb = color × intensity
    float4 g_point_light[8];    // xyz = 世界位置, w = radius
    float4 g_point_color[8];    // rgb = color × intensity
    float4 g_spot_light[4];     // xyz = 世界位置, w = radius
    float4 g_spot_dir[4];       // xyz = 表面→光源单位向量, w = cos(inner_angle)
    float4 g_spot_color[4];     // rgb = color × intensity, a = cos(outer_angle)
};

#include "asg_ibl.hlsli"

float4 ps_main(in AsgPSInput ps_input) : SV_Target
{
    const float4 base_sample = g_base_tex.Sample(g_base_sampler, ps_input.uv);
    if ((base_sample.a * ps_input.alpha_params.y - ps_input.alpha_params.x) < 0.0)
    {
        discard; // v7 `M7`：GLSL 无 `clip()`（DG 报 C7506）
    }
    const float3 albedo = base_sample.rgb * ps_input.color;
    const float3 emissive =
        g_emissive_tex.Sample(g_emissive_sampler, ps_input.uv).rgb * ps_input.emissive;

    const float3 geo_normal = normalize(ps_input.normal);
    const float3 tangent_normal = g_normal_tex.Sample(g_normal_sampler, ps_input.uv).xyz * 2.0 - 1.0;
    const float3 nrm = asg_normal_map(geo_normal, ps_input.world, ps_input.uv, tangent_normal,
                                      ps_input.normal_params);
    // v8 ②c-5：清漆层自己的微表面法线（不叠加基材法线；无贴图 ⇒ scale=0 ⇒ 返回几何法线）。
    const float3 cc_tangent_normal =
        g_clearcoat_normal_tex.Sample(g_clearcoat_normal_sampler, ps_input.uv).xyz * 2.0 - 1.0;
    const float3 cc_nrm = asg_normal_map(geo_normal, ps_input.world, ps_input.uv, cc_tangent_normal,
                                         ps_input.clearcoat_normal_params);
    const float3 view_dir = normalize(g_view_pos.xyz - ps_input.world);

    const float2 mr_tex = g_mr_tex.Sample(g_mr_sampler, ps_input.uv).gb;
    const float metallic = saturate(ps_input.mr.x * mr_tex.y);
    const float roughness = clamp(ps_input.mr.y * mr_tex.x, 1e-3, 1.0);

    const float n_dot_v = max(dot(nrm, view_dir), 1e-4);
    // v8 ②c-5：清漆层用它自己的法线算 N·V。
    const float cc_ndv = max(dot(cc_nrm, view_dir), 1e-4);
    // v8 ②a：F0 由 ior + specular 推出（规范默认 ⇒ 0.04，与旧写法逐位一致）。
    // v8 ②c-3：specular 强度 = factor × 贴图 A（无贴图 ⇒ 白纹理 ⇒ 等于 factor）。
    const float spec_factor =
        ps_input.specular.x * g_specular_tex.Sample(g_specular_sampler, ps_input.uv).a;
    // v8 ②c-4：specular 颜色 = factor × 贴图 RGB（无贴图 ⇒ 白纹理 ⇒ 等于 factor）。
    const float3 spec_color =
        ps_input.specular.yzw * g_specular_color_tex.Sample(g_specular_color_sampler, ps_input.uv).rgb;
    const float3 f0 = asg_f0(albedo, metallic, ps_input.ior, spec_color, spec_factor);
    const float3 diffuse_color = albedo * (1.0 - metallic);
    const float alpha = roughness * roughness;
    const float alpha2 = alpha * alpha;
    const float k = alpha * 0.5;
    // v8 ②b：清漆层参数（per-draw **运行时值**；规范默认 0 ⇒ 该项数值为 0）。
    // v8 ②c：清漆层强度 = factor × 贴图 R（无贴图 ⇒ 白纹理 ⇒ 等于 factor）。
    const float cc_factor = ps_input.clearcoat.x * g_clearcoat_tex.Sample(g_clearcoat_sampler, ps_input.uv).r;
    // v8 ②c-2：清漆层粗糙度 = factor × 贴图 G（无贴图 ⇒ 白纹理 ⇒ 等于 factor）。
    const float cc_roughness =
        ps_input.clearcoat.y * g_clearcoat_roughness_tex.Sample(g_clearcoat_roughness_sampler, ps_input.uv).g;

    const float occlusion_sample = g_occlusion_tex.Sample(g_occlusion_sampler, ps_input.uv).r;
    float3 shaded = asg_ibl_ambient(nrm, view_dir, f0, diffuse_color, roughness, n_dot_v, g_ambient.xyz)
                    * lerp(1.0, occlusion_sample, ps_input.occlusion);

    for (int i = 0; i < 4; ++i)
    {
        if (i >= int(g_light_counts.x)) { break; }
        const float3 light_dir = normalize(g_dir_light[i].xyz);
        const float n_dot_l = max(dot(nrm, light_dir), 0.0);
        const float3 half_dir = normalize(light_dir + view_dir);
        const float n_dot_h = max(dot(nrm, half_dir), 0.0);
        const float v_dot_h = max(dot(view_dir, half_dir), 0.0);
        const float d_denom = n_dot_h * n_dot_h * (alpha2 - 1.0) + 1.0;
        const float d = alpha2 / max(3.14159265 * d_denom * d_denom, 1e-6);
        const float g = (n_dot_v / (n_dot_v * (1.0 - k) + k)) * (n_dot_l / (n_dot_l * (1.0 - k) + k));
        const float3 f = f0 + (1.0 - f0) * pow(1.0 - v_dot_h, 5.0);
        const float3 spec = (d * g) * f / max(4.0 * n_dot_v * n_dot_l, 1e-4);
        // v8 ②c-5：清漆层用它自己的法线算半程向量与 N·L。
        const float cc_ndl = max(dot(cc_nrm, light_dir), 0.0);
        const float3 cc_half = normalize(light_dir + view_dir);
        const float cc_ndh = max(dot(cc_nrm, cc_half), 0.0);
        const float cc_vdh = max(dot(view_dir, cc_half), 0.0);
        shaded += (diffuse_color + spec
                   + asg_clearcoat_spec(cc_ndv, cc_ndl, cc_ndh, cc_vdh, cc_factor, cc_roughness))
                  * n_dot_l * g_dir_color[i].rgb;
    }
    for (int i = 0; i < 8; ++i)
    {
        if (i >= int(g_light_counts.y)) { break; }
        const float3 to_light = g_point_light[i].xyz - ps_input.world;
        const float dist2 = max(dot(to_light, to_light),
                                max(g_point_light[i].w * g_point_light[i].w, 1e-4));
        const float3 light_dir = normalize(to_light);
        const float n_dot_l = max(dot(nrm, light_dir), 0.0);
        const float3 half_dir = normalize(light_dir + view_dir);
        const float n_dot_h = max(dot(nrm, half_dir), 0.0);
        const float v_dot_h = max(dot(view_dir, half_dir), 0.0);
        const float d_denom = n_dot_h * n_dot_h * (alpha2 - 1.0) + 1.0;
        const float d = alpha2 / max(3.14159265 * d_denom * d_denom, 1e-6);
        const float g = (n_dot_v / (n_dot_v * (1.0 - k) + k)) * (n_dot_l / (n_dot_l * (1.0 - k) + k));
        const float3 f = f0 + (1.0 - f0) * pow(1.0 - v_dot_h, 5.0);
        const float3 spec = (d * g) * f / max(4.0 * n_dot_v * n_dot_l, 1e-4);
        // v8 ②c-5：清漆层用它自己的法线算半程向量与 N·L。
        const float cc_ndl = max(dot(cc_nrm, light_dir), 0.0);
        const float3 cc_half = normalize(light_dir + view_dir);
        const float cc_ndh = max(dot(cc_nrm, cc_half), 0.0);
        const float cc_vdh = max(dot(view_dir, cc_half), 0.0);
        shaded += (diffuse_color + spec
                   + asg_clearcoat_spec(cc_ndv, cc_ndl, cc_ndh, cc_vdh, cc_factor, cc_roughness))
                  * n_dot_l * g_point_color[i].rgb / dist2;
    }
    for (int i = 0; i < 4; ++i)
    {
        if (i >= int(g_light_counts.z)) { break; }
        const float3 to_light = g_spot_light[i].xyz - ps_input.world;
        const float dist2 = max(dot(to_light, to_light),
                                max(g_spot_light[i].w * g_spot_light[i].w, 1e-4));
        const float3 light_dir = normalize(to_light);
        const float cos_inner = g_spot_dir[i].w;
        const float cos_outer = g_spot_color[i].a;
        const float cos_theta = dot(light_dir, -g_spot_dir[i].xyz);
        const float cone = saturate((cos_theta - cos_outer) / max(cos_inner - cos_outer, 1e-4));
        const float n_dot_l = max(dot(nrm, light_dir), 0.0);
        const float3 half_dir = normalize(light_dir + view_dir);
        const float n_dot_h = max(dot(nrm, half_dir), 0.0);
        const float v_dot_h = max(dot(view_dir, half_dir), 0.0);
        const float d_denom = n_dot_h * n_dot_h * (alpha2 - 1.0) + 1.0;
        const float d = alpha2 / max(3.14159265 * d_denom * d_denom, 1e-6);
        const float g = (n_dot_v / (n_dot_v * (1.0 - k) + k)) * (n_dot_l / (n_dot_l * (1.0 - k) + k));
        const float3 f = f0 + (1.0 - f0) * pow(1.0 - v_dot_h, 5.0);
        const float3 spec = (d * g) * f / max(4.0 * n_dot_v * n_dot_l, 1e-4);
        // v8 ②c-5：清漆层用它自己的法线算半程向量与 N·L。
        const float cc_ndl = max(dot(cc_nrm, light_dir), 0.0);
        const float3 cc_half = normalize(light_dir + view_dir);
        const float cc_ndh = max(dot(cc_nrm, cc_half), 0.0);
        const float cc_vdh = max(dot(view_dir, cc_half), 0.0);
        shaded += (diffuse_color + spec
                   + asg_clearcoat_spec(cc_ndv, cc_ndl, cc_ndh, cc_vdh, cc_factor, cc_roughness))
                  * n_dot_l * g_spot_color[i].rgb * (cone * cone) / dist2;
    }

    const float out_alpha = (ps_input.alpha_params.z > 0.5)
                                ? base_sample.a * ps_input.alpha_params.y
                                : 1.0;
    return float4(shaded + emissive, out_alpha);
}