// record_ps_gl_cull.hlsl —— GL 兼容变体像素着色器【**单面材质**版，背面剔除】（2026-09-15）
//
// 为什么需要这个文件（用户可见缺陷的修复，backlog 2026-09-15 段 A）：
//   DG 的 GL 后端**不应用 PSO 的 `RasterizerDesc.CullMode`**（实测，见
//   `docs/troubleshooting/gl_backend.md` §8.10）⇒ 单面材质在 GL 上**照画背面**。对**封闭体**无影响
//   （背面被正面深度遮挡），但**薄壳几何**（人物头发、双面卡片）的背面直接暴露，而它的法线背离
//   相机 ⇒ `N·L` 全负 ⇒ **发黑**（用户实测：GL 端人物头发大片发黑，正脸看不到、侧面一眼可见）。
//   §8.10 已给出唯一可行方向：**只能在几何或着色器层解决，不能依赖管线状态** ⇒ 本文件即着色器层解法。
//
// 做法：入口多收一个 `SV_IsFrontFace`（DG 的 HLSL→GLSL 转换器把它映射为 `gl_FrontFacing`），
//   首行 `discard` 掉背面像素 ⇒ 与另三端（管线级剔除）**收敛到同一画面**。
//
// 变体如何选择（**不新增任何数据通道/缓存键**）：复用**已有的** `double_sided` PSO 维度 ——
//   `ScenePipeline` 的 `pso_[0]`（单面）用本文件、`pso_[1]`（双面）用 `record_ps_gl.hlsl`；
//   T1 轨同理按 `double_sided` 选 `asg_ps_gl_cull.hlsl` / `asg_ps_gl.hlsl` 包装源。
//   （GL 端无 per-draw uniform 通道，但 `double_sided` 是**材质/POS 级**常量，天然可走 PSO 变体。）
//
// 与 record_ps_gl.hlsl 的关系：**主体逐字一致**，只多入口参数 + 首行 discard。
//   ⚠️ 改一个必须同步另一个（同在 ABI 冻结口径下：LightParams 前 20 floats 不可动）。
//
//   PBR（v5 G2）：albedo = texture(g_tex, float3(uv, slice)) × color（color 已含顶点色×主色）
//                 metallic/roughness = 折入顶点属性（ATTRIB8）
//                 emissive = texture(g_emissive_tex, float3(uv, emissive_slice)) × ps_input.emissive
//                            （无自发光贴图时该 slice 指向白层、系数为 0 → 不改变画面）

#include "asg_psinput.hlsli"

Texture2DArray g_tex;
SamplerState   g_tex_sampler;
Texture2DArray g_emissive_tex;
SamplerState   g_emissive_tex_sampler;
// v5 G2 收尾：MR 贴图 array（**UNORM 线性**，非 sRGB）——G = roughness，B = metallic。
Texture2DArray g_mr_tex;
SamplerState   g_mr_tex_sampler;
// v6 批次 3 步 1：遮蔽贴图 array（**UNORM 线性**，R 通道为遮蔽因子）——只乘**环境 / 间接光项**
//（直接光不乘，glTF 语义）。无贴图时 slice 指向白层 → `.r = 1` → 乘 1（浮点精确）⇒ 逐位不变。
Texture2DArray g_occlusion_tex;
SamplerState   g_occlusion_tex_sampler;
// v6 批次 3 步 2：法线贴图 array（**UNORM 线性**，RGB = 切线空间扰动法线）—— slice 折入 ATTRIB12.x、
// 强度折入 ATTRIB12.y；无贴图 ⇒ 强度 0 ⇒ 扰动短路（同 record_ps_gl.hlsl）。
Texture2DArray g_normal_tex;
SamplerState   g_normal_tex_sampler;

// 「屏幕导数推 TBN」单点实现（`B` 路线）。⚠️ **GL 的 `ddy` 整体取反**（见 record_ps_gl.hlsl 同处
// 注释与 docs/verification/ddx_convention.md）；与 record.hlsl 的 `#define` 是**一对**，改一处必须
// 改另一处。
#define ASG_DDY(v) (-(ddy(v)))
#include "asg_tbn.hlsli"

// 整帧灯参（每帧每录制 ctx Map，cbuffer 20 floats，与 backend/light_params.h 对齐）。
// ⚠️ **ABI 冻结面**（asg_light() / T1 源按名读）——不得追加/重排（D82/D86）。
cbuffer LightParams
{
    float4 g_ambient;
    float4 g_directional;
    float4 g_dir;
    float4 g_view_pos;
    float4 g_spec;
};

// 多光源数组（v5 G2 收尾；布局真源 = backend/light_array.h，与 record.hlsl 逐字对齐）。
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

// v5 G3：IBL 三张预计算图 + 采样公式（**单点实现**，四份 PS 共用同一文件）。GL 端这三张也是
// 独立 TextureCube/Texture2D（cube 不能进 Texture2DArray），且**不折顶点**——整帧不变。
#include "asg_ibl.hlsli"

float4 main(in AsgPSInput ps_input, in bool is_front_face : SV_IsFrontFace) : SV_Target
{
    // 单面材质：背面不画（对齐现代三端的管线级剔除；见文件头"为什么"）。
    if (!is_front_face)
    {
        discard;
    }

    // v6 批次 1（半透明 · MASK 档）：与 record_ps_gl.hlsl **逐字一致**（本文件只多入口参数 +
    // 首行 discard，见文件头；两文件同改同测）。
    const float4 base_sample = g_tex.Sample(g_tex_sampler, float3(ps_input.uv, ps_input.slice));
    // ⚠️ GLSL 无 `clip()`（C7506）⇒ `discard`（与 record_ps_gl.hlsl 同改同测）。
    if (base_sample.a * ps_input.alpha_params.y - ps_input.alpha_params.x < 0.0)
        discard;
    const float3 albedo = base_sample.rgb * ps_input.color;
    const float3 emissive = g_emissive_tex
                                .Sample(g_emissive_tex_sampler,
                                        float3(ps_input.uv, ps_input.emissive_slice))
                                .rgb *
                            ps_input.emissive;

    // v6 批次 3 步 2（法线）：与 record_ps_gl.hlsl **逐字一致**的 TBN 扰动（`B` 路线）；无贴图 ⇒
    // 强度 0 ⇒ 直接返回几何法线（构造性零扰动）。
    const float3 geo_normal = normalize(ps_input.normal);
    const float3 tangent_normal =
        g_normal_tex.Sample(g_normal_tex_sampler, float3(ps_input.uv, ps_input.normal_params.x)).xyz * 2.0
        - 1.0;
    const float3 nrm = asg_normal_map(geo_normal, ps_input.world, ps_input.uv, tangent_normal,
                                      ps_input.normal_params.y);
    const float3 view_dir = normalize(g_view_pos.xyz - ps_input.world);

    // glTF metallicRoughnessTexture（v5 G2 收尾）：G = roughness，B = metallic，与折入的
    // per-draw factor（ATTRIB8）**相乘**。无 MR 贴图时 slice 指向白层 → (1,1) → factor × 1.0f
    // 浮点精确 → 与"只吃 factor"的旧画面**逐位一致**。
    const float2 mr_tex = g_mr_tex.Sample(g_mr_tex_sampler, float3(ps_input.uv, ps_input.mr_slice)).gb;
    const float metallic = saturate(ps_input.mr.x * mr_tex.y);
    const float roughness = clamp(ps_input.mr.y * mr_tex.x, 1e-3, 1.0);

    // 多光源（v5 G2 收尾）：与 record.hlsl（现代端内置 PS）**逐式一致**（GL 端只差纹理/slice 取法）。
    const float n_dot_v = max(dot(nrm, view_dir), 1e-4);
    const float3 f0 = lerp(float3(0.04, 0.04, 0.04), albedo, metallic);
    const float3 diffuse_color = albedo * (1.0 - metallic);
    const float alpha = roughness * roughness;
    const float alpha2 = alpha * alpha;
    const float k = alpha * 0.5;

    // IBL 环境项（v5 G3）：**替换** v5 G2 的常量近似 `g_ambient × albedo`（推导见 asg_ibl.hlsli）。
    // ⚠️ 与 asg_abi_gl.hlsli::asg_pbr / record.hlsl **必须逐式一致**（GL↔VK 跨实现档对拍）。
    // v6 批次 3 步 1（遮蔽 / glTF `occlusionTexture`）：**只乘环境 / 间接光项**（直接光不乘，
    // glTF 语义；同 record.hlsl:167-170）。无贴图 ⇒ 白层 `.r = 1` ⇒ lerp(1, 1, s) == 1
    //（浮点精确）⇒ 既有场景逐位不变。
    const float occlusion_sample = g_occlusion_tex
                                       .Sample(g_occlusion_tex_sampler,
                                               float3(ps_input.uv, ps_input.occlusion.x))
                                       .r;
    float3 shaded = asg_ibl_ambient(nrm, view_dir, f0, diffuse_color, roughness, n_dot_v, g_ambient.xyz)
                    * lerp(1.0, occlusion_sample, ps_input.occlusion.y);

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
        shaded += (diffuse_color + spec) * n_dot_l * g_dir_color[i].rgb;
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
        shaded += (diffuse_color + spec) * n_dot_l * g_point_color[i].rgb / dist2;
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
        shaded += (diffuse_color + spec) * n_dot_l * g_spot_color[i].rgb * (cone * cone) / dist2;
    }
    // 自发光是加项（不参与光照，与 glTF emissive 语义一致）。
    // v6 批次 1 步骤 2（BLEND 档）：与 record_ps_gl.hlsl **同参同改**（本文件是它的剔除变体，
    // 主体逐字一致，改一处必须改两处）。
    const float out_alpha = (ps_input.alpha_params.z > 0.5)
                                ? base_sample.a * ps_input.alpha_params.y
                                : 1.0;
    return float4(shaded + emissive, out_alpha);
}
