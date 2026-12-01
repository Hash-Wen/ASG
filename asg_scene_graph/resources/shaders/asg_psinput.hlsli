// asg_psinput.hlsli —— VS → PS 接口结构体（**现代端**：VK / D3D11 / D3D12）。
//
// 契约载体是**成员名**，不是语义索引（见 docs/reference/shader_contract.md §4.3）：
//   GL 端有同名结构体但语义索引不同（asg_psinput_gl.hlsli），由 shader_loader 按平台
//   在 include 展开时重定向——用户 shader 只依赖成员名，两端源码完全相同。
//
// 成员语义（§4.1）：
//   uv       材质级 UV（`KHR_texture_transform` 已折入；不一致 / 多 UV 集时 = 原始 UV）
//   color    顶点色 × 材质主色（VS 已乘）
//   normal   世界空间法线（已用 world 的逆转置变换）
//   world    世界空间位置
//   emissive 自发光系数（per-draw 常量；nointerpolation → GLSL flat，不参与插值）
//   params   用户自定义参数（per-draw 常量；v4 F.4 收尾**验证实例**，见 shader_contract.md §13）
//   mr       PBR 金属度/粗糙度（per-draw 常量；x = metallic, y = roughness，v5 G2）
//   alpha_params  半透明参数（per-draw 常量；x = **有效** alpha 裁剪阈值 = 非 MASK 时 0，
//                 y = 主色系数 alpha，z = BLEND 开关（1 = 输出真 alpha 供 PSO 混合），
//                 v6 批次 1）—— 裁剪 / 混合判据见 shader_contract.md §4.1
//
// ⚠️ 本文件由 asg 维护；用户 shader 通过 #include "asg_psinput.hlsli" 引用，
//    asg 在加载期展开（DG 不参与 include 解析）。

struct AsgPSInput
{
    float4 pos    : SV_Position;
    float2 uv     : TEXCOORD0;
    float3 color  : COLOR0;
    float3 normal : TEXCOORD1;
    float3 world  : TEXCOORD2;
    nointerpolation float3 emissive : TEXCOORD3;
    nointerpolation float4 params   : TEXCOORD4;
    nointerpolation float2 mr       : TEXCOORD5;
    // v6 批次 1（半透明 · MASK 档）：per-draw 常量（现代端来自槽 g_alpha.xy；GL 端来自折入的
    // ATTRIB10）。判定在 PS 的 `clip(albedo.a * alpha_params.y - alpha_params.x)`：
    //   非 MASK 材质 ⇒ x = 0 ⇒ **永不触发**（albedo.a ≥ 0）⇒ 既有画面逐位不变（构造性）；
    //   MASK 材质 ⇒ x = alphaCutoff。
    // ⚠️ 由 asg 的 VS 填充（T1 用户只写 PS，不产本结构体）；自定义 VS（T2 轨）须一并填充。
    nointerpolation float3 alpha_params : TEXCOORD6;
    // v6 批次 3 步 1（遮蔽 / glTF `occlusionTexture.strength`）：per-draw 常量（现代端来自槽
    // `g_occlusion.x`；GL 端来自折入的顶点属性）。PS 用法：**环境 / 间接光项** 乘
    // `mix(1, occlusion_tex.r, occlusion)`（直接光不乘）。
    //   无贴图 ⇒ 绑白纹理 `.r = 1` ⇒ `mix(1,1,s) == 1` ⇒ **既有场景逐位不变**（构造性）；
    //   强度 1.0（规范默认）⇒ 直接用贴图值。
    // ⚠️ 由 asg 的 VS 填充（T1 用户只写 PS，不产本结构体）；自定义 VS（T2 轨）须一并填充。
    nointerpolation float occlusion : TEXCOORD7;
    // v6 批次 3 步 2（法线 / glTF `normalTexture.scale`）：**有效**法线强度（现代端来自槽
    // `g_surface.y`；GL 端来自折入的顶点属性，且那边是 `float2`——多带一个 array slice）。
    //   无贴图 ⇒ **0** ⇒ `asg_tbn.hlsli::asg_normal_map` 首行直接返回几何法线 ⇒ **既有场景
    //   逐位不变**（构造性）；有贴图 ⇒ 取 `Material::normal_scale`（**负值合法**，翻转扰动方向）。
    // ⚠️ 由 asg 的 VS 填充（T1 用户只写 PS，不产本结构体）；自定义 VS（T2 轨）须一并填充。
    nointerpolation float normal_params : TEXCOORD8;
    // v7 M3（材质着色）：`unlit` 开关（1 = `KHR_materials_unlit`，只输出主色）。
    // ⚠️ PS **不读** `cbuffer DrawItem`（per-draw 常量一律由 VS 折进本结构再插值过来）
    //    ⇒ 新增 per-draw 常量必须①在本结构加字段 ②在**每个** VS 尾部赋值（4 个变体）。
    nointerpolation float unlit : TEXCOORD9;
    // v7 M4：KHR_materials_sheen 的因子档（g_material_flags.yzw + g_surface.z）。
    nointerpolation float3 sheen_color : TEXCOORD10;
    nointerpolation float sheen_roughness : TEXCOORD11;
    // v8 ②a（材质着色线）：KHR_materials_specular + KHR_materials_ior。
    //   specular.x = specular factor，specular.yzw = specular color；
    //   ior = 折射率（规范默认 1.5）。
    // 规范默认 (1, (1,1,1), 1.5) ⇒ 电介质 F0 = ((1.5-1)/(1.5+1))² ≈ 0.04，
    //   与既有的 `lerp(0.04, albedo, metallic)` **数值相同** ⇒ 现有资产**逐位不变**（构造性）。
    // ⚠️ 由 asg 的 VS 填充（4 个变体都要）；T1 用户只写 PS，不产本结构体。
    nointerpolation float4 specular : TEXCOORD12;
    nointerpolation float ior : TEXCOORD13;
    // v8 ②b（KHR_materials_clearcoat）：清漆层（x = 强度，y = 粗糙度）。
    //   规范默认 0 / 0 ⇒ **无清漆层** ⇒ 现有资产逐位不变（构造性）。
    // ⚠️ 由 asg 的 VS 填充（5 个变体都要）；T1 用户只写 PS，不产本结构体。
    nointerpolation float2 clearcoat : TEXCOORD14;
    // v8 ②c-5：清漆层法线贴图的**有效强度**（`clearcoatNormalTexture.scale`；无贴图 ⇒ 0）。
    // ⚠️ 与基材 `normal_params` 同一手法：0 ⇒ `asg_normal_map` 首行短路 ⇒ 逐位不变。
    nointerpolation float clearcoat_normal_params : TEXCOORD15;
};
