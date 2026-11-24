// asg_abi_gl.hlsli —— T1 契约轨的 **GL 端**实现（Diligent OpenGL 后端）。
//
// 用户源在两端**逐字相同**（都写 `#include "asg_abi.hlsli"`）；加载器在 GL 平台把该 include
// 重定向到本文件。两端差异**全部收在这里**，用户侧只依赖函数名与公共成员名：
//   - 纹理是 `Texture2DArray`（全场景打包，draw 之间零纹理切换，见 gl_backend.md §8.4）；
//     采样需要 array slice → 本头声明 `SamplerState` 为 immutable（随纹理名自动关联）；
//   - slice 来自顶点属性（ATTRIB4 主色 / ATTRIB5 自发光，CPU 折入），由 asg 的 GL VS
//     （record_vs_gl.hlsl）转发到 `AsgPSInput`，包装入口再填进 `AsgFragmentIn.asg_slices`；
//   - `color` 已含材质主色、`pos`/`normal` 已是 world 空间（CPU 折入）——**与现代化端语义一致**，
//     故 ABI 函数无需做任何空间/系数换算。
// 设计权威：docs/planning/t1_contract_abi.md §4.3。

struct AsgFragmentIn
{
    float2 uv;        // 材质级 UV（`KHR_texture_transform` 已折入；不一致 / 多 UV 集时 = 原始 UV）
    float3 color;     // 顶点色 × 材质主色（CPU 已折入）
    float3 normal_ws; // 世界空间法线（CPU 已折入）
    float3 world_pos; // 世界空间位置
    float3 emissive;  // 自发光系数（per-draw 常量，flat 语义）
    // 用户自定义参数（CPU 折入顶点属性 ATTRIB7）。⚠️ v4 F.4 收尾的**验证实例**，非承诺能力
    //（ABI core 冻结，扩展走 T2；见 docs/reference/shader_contract.md §13、decisions.md D82）。
    float4 params;
    // PBR 金属度/粗糙度（CPU 折入顶点属性 ATTRIB8；v5 G2）。仅新增数据成员，既有函数签名不变。
    float2 mr;
    // v8 ②a/②b：specular / ior / clearcoat —— 同"仅新增数据成员"的模式（既有函数签名不变）。
    float4 specular;   // x = specularFactor, yzw = specularColorFactor
    float  ior;        // 折射率（规范默认 1.5）
    float2 clearcoat;  // x = clearcoatFactor, y = clearcoatRoughnessFactor
    // ⚠️ ABI 内部成员（GL 端专有）：用户**不得**引用——校验器会拒绝用户源里出现 `asg_slices`
    //    （现代端没有这个成员，用户写了会在现代化端编译失败）。
    float3 asg_slices; // .x = 主色 array slice，.y = 自发光 array slice，.z = MR array slice
};

// ---------------------------------------------------------------------------
// 契约资源（**由本头声明**；名字与 GL 内置程序 record_ps_gl.hlsl 完全一致）
// ---------------------------------------------------------------------------
Texture2DArray g_tex;
SamplerState   g_tex_sampler;
Texture2DArray g_emissive_tex;
SamplerState   g_emissive_tex_sampler;
// v5 G2 收尾：MR 贴图 array（**UNORM 线性**，非 sRGB）——G = roughness，B = metallic。
Texture2DArray g_mr_tex;
SamplerState   g_mr_tex_sampler;

cbuffer LightParams
{
    float4 g_ambient;
    float4 g_directional;
    float4 g_dir;
    float4 g_view_pos;
    float4 g_spec;
};

// 多光源数组（v5 G2 收尾；布局真源 = backend/light_array.h，与现代化端实现逐字相同）。
// ⚠️ GL 端写 HLSL 的**两条限制**（实测踩到，见 troubleshooting/gl_backend.md）：
//    ① 数组下标的比较必须用 **`int(x)` 构造式**，`(int)x` 的 C 风格转换会被拒
//       （`C7503: OpenGL does not allow C-style casts`）；
//    ② 循环边界必须**编译期常量**（这里用常量上限 + 运行时 break）。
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

// v5 G3：IBL 三张预计算图 + split-sum 环境项（**单点实现**，与内置 GL PS 共用同一文件）。
// GL 端这三张也是独立 TextureCube/Texture2D（cube 不能进 Texture2DArray）；采样器由 DG 按
// `<纹理名>_sampler` 自动关联进 combined sampler，故这里**无需**额外声明 immutable 之外的东西。
#include "asg_ibl.hlsli"
// v8 ②a：F0 的**唯一实现**（与内置 PS 共用 ⇒ 「T1 复刻内置」逐位一致的前提）。
#include "asg_material.hlsli"

// ---------------------------------------------------------------------------
// ABI 函数（白名单）：语义与现代化端实现一致，差异只在"怎么取到纹理与 slice"
// ---------------------------------------------------------------------------

float4 asg_sample_base(AsgFragmentIn f)
{
    return g_tex.Sample(g_tex_sampler, float3(f.uv, f.asg_slices.x));
}

float4 asg_sample_emissive(AsgFragmentIn f)
{
    return g_emissive_tex.Sample(g_emissive_tex_sampler, float3(f.uv, f.asg_slices.y));
}

// 金属度-粗糙度贴图采样（v5 G2 收尾）：返回 **(G = roughness, B = metallic)**。
// ⚠️ 返回的是**贴图值**，还须与 per-draw factor（`f.mr`）相乘才是最终 mr —— 内置 GL PS
//    （record_ps_gl.hlsl）同式；`user/t1_replica.hlsl` 即按此复刻，故两者保持逐位一致。
float2 asg_sample_mr(AsgFragmentIn f)
{
    return g_mr_tex.Sample(g_mr_tex_sampler, float3(f.uv, f.asg_slices.z)).gb;
}

// 光照（**旧 Blinn-Phong 模型**）。⚠️ v5 G2 起内置 GL PS 已改为 PBR（见 asg_pbr）：本函数
// 保留是因 ABI core 冻结（D82），但**不再与内置画面一致**；要与内置逐位一致请用 `asg_pbr`。
float3 asg_light(float3 normal_ws, float3 world_pos)
{
    const float3 nrm = normalize(normal_ws);
    const float3 light_dir = normalize(g_dir.xyz);
    const float lambert = max(dot(nrm, light_dir), 0.0);

    float spec = 0.0;
    if (lambert > 0.0)
    {
        const float3 view_dir = normalize(g_view_pos.xyz - world_pos);
        const float3 half_dir = normalize(light_dir + view_dir);
        spec = pow(max(dot(nrm, half_dir), 0.0), max(g_spec.x, 1.0));
    }
    return g_ambient.xyz + g_directional.xyz * (lambert + spec);
}

// ⚠️ v8（2026-11-24）：`asg_pbr_full()`（含 specular / ior / clearcoat）目前**只在
//    `asg_abi.hlsli` 实现** —— 因为 GL 的 T1 包装源（`asg_ps_gl.hlsl`）**当前未被启用**：
//    T1 一律以 `Platform::modern` 加载（`modern_pipeline.cpp` 的加载点），
//    `shader_loader.cpp` 的 `Platform::gl` 分支不生效。
//    若将来启用 GL 包装源，**必须在此同步实现 `asg_pbr_full`**（签名与 `asg_abi.hlsli` 一致、
//    三个光源循环同样带 `asg_clearcoat_spec`），否则编译会 fail loud。
//    另外 `AsgFragmentIn` 的 specular / ior / clearcoat 字段已在本文件同步加好（供包装源填充）。

// PBR 着色（v5 G2）：与内置 GL PS（record_ps_gl.hlsl）**逐式一致** → 逐位对拍判定。
// 与现代化端 asg_pbr 逐字相同（差异只在"怎么取到纹理/slice"，光照数学与资源无关）。
float3 asg_pbr(float3 albedo, float3 normal_ws, float3 world_pos, float2 mr)
{
    const float3 nrm = normalize(normal_ws);
    const float3 view_dir = normalize(g_view_pos.xyz - world_pos);

    const float metallic = saturate(mr.x);
    const float roughness = clamp(mr.y, 1e-3, 1.0);
    const float n_dot_v = max(dot(nrm, view_dir), 1e-4);
    // v8 ②a：**规范默认**（`asg_pbr` 签名冻结在 D82，不含 specular/ior）
    //   ⇒ 与内置 `asg_f0(..., 1.5, (1,1,1), 1.0)` 逐位一致（默认值下 F0 = 0.04）。
    const float3 f0 = asg_f0_default(albedo, metallic);
    const float3 diffuse_color = albedo * (1.0 - metallic);
    const float alpha = roughness * roughness;
    const float alpha2 = alpha * alpha;
    const float k = alpha * 0.5;

    // 多光源（v5 G2 收尾）：环境项来自 LightParams（冻结面），灯来自 LightArray（逐盏累加）。
    // ⚠️ 与内置 GL PS（record_ps_gl.hlsl）**必须逐式一致**；与现代化端 asg_pbr 逐字相同。
    // IBL 环境项（v5 G3）：**替换** v5 G2 的常量近似 `g_ambient × albedo`（推导见 asg_ibl.hlsli）。
    // ⚠️ 与内置 GL PS（record_ps_gl.hlsl）**必须逐式一致** —— GL↔VK 跨实现档靠逐位对拍判定。
    float3 shaded = asg_ibl_ambient(nrm, view_dir, f0, diffuse_color, roughness, n_dot_v, g_ambient.xyz);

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
        const float3 to_light = g_point_light[i].xyz - world_pos;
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
        const float3 to_light = g_spot_light[i].xyz - world_pos;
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
    return shaded;
}
