// asg_abi.hlsli —— T1 契约轨（`asg_*()` ABI）的**现代化端**实现（VK / D3D11 / D3D12）。
//
// T1 的含义：用户**只写一个材质函数** `asg_material(AsgFragmentIn)`，调用 `asg_*()` 取数据/采样/光照；
// 资源声明与 PS 入口由 asg 提供（本头 + `asg_ps_modern.hlsl`），**同一份用户源四端通用**。
// 设计权威：docs/planning/t1_contract_abi.md（状态：设计已定，实现中）。
//
// ⚠️ 本文件由 asg 维护。用户 shader 通过 `#include "asg_abi.hlsli"` 引用；GL 平台加载时本 include 会被
//    重定向到 `asg_abi_gl.hlsli`（**用户只依赖函数名与公共成员名**，两端文件内容不同但接口一致）。
//
// 契约要点（用户必须遵守）：
//   - 必须实现 `float4 asg_material(AsgFragmentIn f)`；
//   - **不得**声明任何契约资源名（SceneAttribs / LightParams / 纹理与采样器）——本头已声明；
//   - **不得**引用 `asg_slices`（GL 端专有的 ABI 内部成员）；
//   - 只允许调用白名单内的 `asg_*` 函数（asg_sample_base / asg_sample_emissive / asg_sample_mr /
//     asg_pbr / asg_light；权威名单见 backend/shader_contract.h 的 k_t1_symbols）；
//   - SM ≤ 5.1（D3D11 无 DXC）。
// 违反任一条会被加载期校验器拒绝（backend/shader_loader.cpp，名单真源 backend/shader_contract.h）。

struct AsgFragmentIn
{
    float2 uv;        // 材质级 UV（`KHR_texture_transform` 已折入；通道变换不一致 / 多 UV 集时 = 原始 UV）
    float3 color;     // 顶点色 × 材质主色（VS 已乘）
    float3 normal_ws; // 世界空间法线（world 的逆转置变换后结果，未归一化）
    float3 world_pos; // 世界空间位置
    float3 emissive;  // 自发光系数（per-draw 常量，flat 语义）
    // 用户自定义参数（per-draw 常量，flat 语义）。
    // ⚠️ v4 F.4 收尾的**验证实例**，**不是**已承诺的正式能力：ABI core 保持冻结，扩展能力
    //    走 T2 自声明轨（见 docs/reference/shader_contract.md §13、decisions.md D82）。
    float4 params;
    // PBR 金属度/粗糙度（per-draw 常量，flat 语义；v5 G2，glTF metallicFactor/roughnessFactor）。
    // ⚠️ **仅新增数据成员**：既有函数（asg_sample_* / asg_light）的签名与语义不变 ——
    //    ABI core 维持冻结（decisions.md D82），PBR 走**新增**的 asg_pbr()。
    float2 mr;
    // v8 ②a（KHR_materials_specular + KHR_materials_ior）：电介质镜面强度/色相 + 折射率。
    // v8 ②b（KHR_materials_clearcoat）：清漆层的强度与粗糙度。
    // ⚠️ 同一模式（**仅新增数据成员**）：既有 `asg_pbr()` / `asg_light()` / `asg_sample_*()`
    //    的签名与语义**一个字都不改** ⇒ D82 的"ABI core 冻结"不受影响。
    //    完整材质（含 specular/ior/clearcoat）走**新增**的 `asg_pbr_full()`。
    float4 specular;   // x = specularFactor, yzw = specularColorFactor（规范默认 (1,1,1,1)）
    float  ior;        // 折射率（规范默认 1.5）
    float2 clearcoat;  // x = clearcoatFactor, y = clearcoatRoughnessFactor（规范默认 0,0）
};

// ---------------------------------------------------------------------------
// 契约资源（**由本头声明**；名字与内置程序 record.hlsl 完全一致 → 共用同一 SRB 布局）
// ---------------------------------------------------------------------------
Texture2D    g_base_tex;
SamplerState g_base_sampler;
Texture2D    g_emissive_tex;
// v5 G2 收尾：MR 贴图（线性数据）——G = roughness，B = metallic。
Texture2D    g_mr_tex;
SamplerState g_mr_sampler;
// v8 ②c：清漆层强度贴图（glTF `clearcoatTexture`，**R 通道**，线性数据；无贴图 ⇒ 白纹理）。
Texture2D    g_clearcoat_tex;
SamplerState g_clearcoat_sampler;
// v8 ②c-2：清漆层**粗糙度**贴图（glTF `clearcoatRoughnessTexture`，**G 通道**，线性数据）。
Texture2D    g_clearcoat_roughness_tex;
SamplerState g_clearcoat_roughness_sampler;
// v8 ②c-3：specular 强度贴图（`specularTexture`，**A 通道**，线性数据）。
Texture2D    g_specular_tex;
SamplerState g_specular_sampler;
// v8 ②c-4：specular **颜色**贴图（`specularColorTexture`，**RGB**，sRGB）。
Texture2D    g_specular_color_tex;
SamplerState g_specular_color_sampler;
SamplerState g_emissive_sampler;

cbuffer LightParams
{
    float4 g_ambient;
    float4 g_directional;
    float4 g_dir;
    float4 g_view_pos;
    float4 g_spec;
};

// 多光源数组（v5 G2 收尾；布局真源 = backend/light_array.h）。`asg_pbr` 消费它；与 LightParams
// **并列**（后者冻结，只供 asg_light 的旧 Blinn-Phong 语义）。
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

// v5 G3：IBL 三张预计算图 + split-sum 环境项（**单点实现**，与内置 PS 共用同一文件）。
// 契约资源**只由 asg 声明**（用户源不声明）⇒ 符合 §13.2 判据（D86 澄清），不踩红线。
#include "asg_ibl.hlsli"
// v8 ②a：F0 的**唯一实现**（与内置 PS 共用 ⇒ 「T1 复刻内置」逐位一致的前提）。
#include "asg_material.hlsli"

// ---------------------------------------------------------------------------
// ABI 函数（白名单）
// ---------------------------------------------------------------------------

float4 asg_sample_base(AsgFragmentIn f)
{
    return g_base_tex.Sample(g_base_sampler, f.uv);
}

float4 asg_sample_emissive(AsgFragmentIn f)
{
    return g_emissive_tex.Sample(g_emissive_sampler, f.uv);
}

// 金属度-粗糙度贴图采样（v5 G2 收尾）：返回 **(G = roughness, B = metallic)**。
// ⚠️ 返回的是**贴图值**，还须与 per-draw factor（`f.mr`）相乘才是最终 mr —— 内置 PS
//    （record.hlsl）同式；`user/t1_replica.hlsl` 即按此复刻，故两者保持逐位一致。
float2 asg_sample_mr(AsgFragmentIn f)
{
    return g_mr_tex.Sample(g_mr_sampler, f.uv).gb;
}

// 清漆层强度贴图采样（v8 ②c）：返回 **R 通道**（glTF `KHR_materials_clearcoat.clearcoatTexture`）。
// ⚠️ 与 `asg_sample_mr` 同款：返回的是**贴图值**，须与 per-draw factor 相乘才是最终强度 ——
//    内置 PS（record.hlsl）同式；`user/t1_replica.hlsl` 按此复刻，故两者保持逐位一致。
float asg_sample_clearcoat(AsgFragmentIn f)
{
    return g_clearcoat_tex.Sample(g_clearcoat_sampler, f.uv).r;
}

// 清漆层粗糙度贴图采样（v8 ②c-2）：返回 **G 通道**（glTF `clearcoatRoughnessTexture`）。
// ⚠️ 同 `asg_sample_clearcoat`：返回贴图值，须与 per-draw factor 相乘。
float asg_sample_clearcoat_roughness(AsgFragmentIn f)
{
    return g_clearcoat_roughness_tex.Sample(g_clearcoat_roughness_sampler, f.uv).g;
}

// specular 强度贴图采样（v8 ②c-3）：返回 **A 通道**（glTF `specularTexture`）。
// ⚠️ 返回贴图值，须与 per-draw `specularFactor` 相乘。
float asg_sample_specular(AsgFragmentIn f)
{
    return g_specular_tex.Sample(g_specular_sampler, f.uv).a;
}

// specular **颜色**贴图采样（v8 ②c-4）：返回 **RGB**（glTF `specularColorTexture`，sRGB）。
float3 asg_sample_specular_color(AsgFragmentIn f)
{
    return g_specular_color_tex.Sample(g_specular_color_sampler, f.uv).rgb;
}

// 光照（**旧 Blinn-Phong 模型**；g_dir 为"表面→光源"）。
// ⚠️ v5 G2 起**内置材质已改为 PBR**（见下方 asg_pbr）：本函数保留不删是因 ABI core 冻结
//    （decisions.md D82），但它**不再与内置画面一致**。要与内置逐位一致请用 `asg_pbr`。
//    ——是否删除本函数属"ABI core 变更"，待专门拍板（见 `docs/decisions/decisions.md` D82/D86）。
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

// PBR 着色（v5 G2）：Cook-Torrance GGX 直接光 + 近似环境项，与内置 PS（record.hlsl）
// **逐式一致** → "T1 复刻内置"仍可用逐位对拍判定（t1_contract_abi.md §6 T1-P1）。
// 为何是**新函数**而非改 asg_light 的签名：PBR 的 diffuse/spec 权重含 F0（依赖 metallic 与
// albedo），无法表达成"albedo × 光照因子"这一乘子形态（那是 asg_light 的契约）。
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
    // ⚠️ 与内置 PS（record.hlsl / record_ps_gl.hlsl）**必须逐式一致**：改这里须同步改那两处
    //    —— 「T1 复刻内置」靠 `scene_diff --scene t1 / t1mr` 的四端 max=0 判定。
    // IBL 环境项（v5 G3）：**替换** v5 G2 的常量近似 `g_ambient × albedo`（推导见 asg_ibl.hlsli）。
    // ⚠️ 与内置 PS（record.hlsl / record_ps_gl.hlsl）**必须逐式一致** —— 「T1 复刻内置」靠
    //    `scene_diff --scene t1 / t1mr` 的四端 max=0 判定，改这里须同步改那两处。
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

// v8（2026-11-24）：**完整材质** PBR —— 在 `asg_pbr` 之上接入
//   `KHR_materials_specular` / `KHR_materials_ior` / `KHR_materials_clearcoat`。
//
// 与 `asg_pbr` 的关系：**并存，旧函数一个字不改**（D82 只允许"新增"，禁止改既有函数的签名/语义）。
// 与内置 PS（`record.hlsl` 的 PS 区）**逐式一致** ⇒ 仍可用 `scene_diff --scene t1 / t1mr` 的 max=0 判定。
//
// ⚠️ **关键前提**：`specular` / `ior` / `clearcoat` 必须是**运行时值**（由包装源
//    `asg_ps_modern.hlsl` 从 `AsgPSInput` 填入）。若传编译期常量，编译器会**单边常量折叠**
//    ⇒ 与内置的 FMA 融合方式不同 ⇒ 阴影 PCF 的深度比较差 1ulp ⇒ 对拍出现 `max=5` 的散点
//    （实测，见 `backlog.md` 2026-11-24 条）。
float3 asg_pbr_full(float3 albedo, float3 normal_ws, float3 world_pos, float2 mr,
                    float4 specular, float ior, float2 clearcoat)
{
    const float3 nrm = normalize(normal_ws);
    const float3 view_dir = normalize(g_view_pos.xyz - world_pos);

    const float metallic = saturate(mr.x);
    const float roughness = clamp(mr.y, 1e-3, 1.0);
    const float n_dot_v = max(dot(nrm, view_dir), 1e-4);
    // v8 ②a：F0 由 ior + specular 推出（规范默认 ⇒ 0.04，与 `asg_pbr` 的默认路径逐位一致）。
    const float3 f0 = asg_f0(albedo, metallic, ior, specular.yzw, specular.x);
    const float3 diffuse_color = albedo * (1.0 - metallic);
    const float alpha = roughness * roughness;
    const float alpha2 = alpha * alpha;
    const float k = alpha * 0.5;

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
        // v8 ②b：清漆层（`clearcoat.x == 0` ⇒ 该项数值恒 0，但**表达式保留** ⇒ 与内置同构）。
        shaded += (diffuse_color + spec
                   + asg_clearcoat_spec(n_dot_v, n_dot_l, n_dot_h, v_dot_h, clearcoat.x, clearcoat.y))
                  * n_dot_l * g_dir_color[i].rgb;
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
        shaded += (diffuse_color + spec
                   + asg_clearcoat_spec(n_dot_v, n_dot_l, n_dot_h, v_dot_h, clearcoat.x, clearcoat.y))
                  * n_dot_l * g_point_color[i].rgb / dist2;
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
        shaded += (diffuse_color + spec
                   + asg_clearcoat_spec(n_dot_v, n_dot_l, n_dot_h, v_dot_h, clearcoat.x, clearcoat.y))
                  * n_dot_l * g_spot_color[i].rgb * (cone * cone) / dist2;
    }
    return shaded;
}
