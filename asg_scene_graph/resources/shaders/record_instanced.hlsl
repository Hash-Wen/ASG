// record_instanced.hlsl —— 现代端**实例化**着色程序（v6 `V6.5` 步 2 = 路线 A；VK / D3D11 / D3D12）。
//
// 与 `record.hlsl` **逐字同源**，只换 VS 区：多三个**逐实例率**属性（槽 1，stride 40）并在 VS 里
// 合成 `M_i = T_i · R_i · S_i`（规范「Transformation Order」：实例在**内层**、节点自身在前）：
//     world = g_world · (T_i · R_i · S_i) · p        （`g_world` = 该实例组的**父级**世界矩阵）
// ⇒ **一份顶点缓冲 + 一次提交**画 N 个实例（`DrawIndexed(NumInstances = N)`）。
// PS 区**逐字不变**（两张图必须像素级可比 —— 这正是"实例化 vs 展开成 N 个 `MatrixTransform`"
// 对拍判据成立的前提）；两份文件**独立存在而不做条件编译**，与 GL 那一对
// （`record_vs_gl.hlsl` / `record_ps_gl.hlsl` vs `record.hlsl`）同一口径。
//
// ⚠️ 逐实例属性**只喂内置 VS**（`I3`）：T1 用户 shader 不参与实例化 —— 带自定义 shader 的几何
// 即使挂了 `InstancingNode` 也不会走本文件（`modern_path.cpp` fail-closed 跳过该 draw）。
// ⚠️ 旋转用**向量式**四元数旋转（不是先建 4x4）：既避开 HLSL 矩阵约定与 asg 列主序的转置歧义，
// 也与 CPU 侧 `rotate(quat)` 的算式同式。
//
// 一份源里写 VS 与 PS，用 `#pragma vertex` / `#pragma fragment` 标记入口；加载器
// （backend/shader_loader.h 的 load_shader_program）按 pragma 切成两份源：
//   公共区（第一个 pragma 之前） + VS 区（两 pragma 之间） → VS 编译单元（不含 PS 资源）
//   公共区（第一个 pragma 之前） + PS 区（第二个 pragma 之后） → PS 编译单元（不含 DrawItem）
// 两侧各自过契约校验（docs/reference/shader_contract.md §2）。
//
// 现代端形态：per-draw 数据走 uniform 槽（cbuffer DrawItem）；纹理为独立 mip 纹理 +
// per-material SRB（`UseCombinedTextureSamplers = False`）。
// 走甲（契约 §4.2）：VS 把 PS 需要的 per-draw 值全部算好并经 AsgPSInput 传给 PS
// → **PS 不声明 DrawItem**。
//
// GL 后端不使用本文件（DG GL 不按 draw 重放 per-draw 状态）——见 record_vs_gl.hlsl /
// record_ps_gl.hlsl。两份实现语义一致，**不合并成条件编译**：实测 DG 的 HLSL→GLSL 转换
// 对含条件分支的双 main 源不稳定（报 "OpenGL requires main to take no parameters"）。
//
// MVP 乘法约定：CPU 侧 mat4 为列主序，shader 用「矩阵 × 列向量」mul(g_mvp, pos)。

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

struct VSInput
{
    float3 pos    : ATTRIB0;
    float2 uv     : ATTRIB1;
    float3 color  : ATTRIB2;
    float3 normal : ATTRIB3;
    // 逐**实例**率属性（槽 1，stride 40 = T(12) + R(16) + S(12)；CPU 侧 = `ensure_instances`）。
    // 缺省的逐实例分量在 CPU 侧已写成**单位值**（t=(0,0,0) / q=(0,0,0,1) / s=(1,1,1)）⇒ 这里无需分支。
    float3 inst_t : ATTRIB4; // 平移
    float4 inst_r : ATTRIB5; // 旋转（四元数 x,y,z,w）
    float3 inst_s : ATTRIB6; // 缩放
    float3 inst_c : ATTRIB7; // 逐实例颜色（缺省 = (1,1,1) ⇒ 乘 1 退化为逐顶点色）
};

// 单位化四元数（CPU 侧写出的可能非单位 —— 口径同 `instance_matrix`：非单位先归一、零 ⇒ 单位旋转）。
// `rsqrt(0)` 是 inf ⇒ 必须先判 `len2`（GPU 上 NaN 会一路污染到像素）。
float4 asg_instance_rotation(float4 q)
{
    const float len2 = dot(q, q);
    return len2 > 1e-12 ? q * rsqrt(len2) : float4(0.0, 0.0, 0.0, 1.0);
}

// 绕四元数旋转向量（GLM/VSG 同式：v' = v + 2·cross(q.xyz, cross(q.xyz, v) + q.w·v)）。
// 与 CPU 侧 `rotate(quat)` 数学等价 —— ⚠️ 浮点运算次序不同（矩阵式 vs 向量式），故与"展开成 N 个
// `MatrixTransform`"的对拍是**容差档**而不是逐位档（见 `planning/instancing.md` §7-② 的注）。
float3 asg_rotate_by_quat(float3 v, float4 q)
{
    const float3 t = cross(q.xyz, v) + q.w * v;
    return v + 2.0 * cross(q.xyz, t);
}

AsgPSInput vs_main(in VSInput vs_input)
{
    AsgPSInput ps_output;
    const float4 rotation = asg_instance_rotation(vs_input.inst_r);
    // 逐实例变换在**内层**：先 S → R → T，再乘父级 `g_world`（= 展开档的 `world = P · M_i`）。
    const float3 instance_pos = asg_rotate_by_quat(vs_input.pos * vs_input.inst_s, rotation) + vs_input.inst_t;
    const float4 world_pos = mul(g_world, float4(instance_pos, 1.0));
    ps_output.pos = mul(g_mvp, world_pos);
    ps_output.uv  = vs_input.uv;
    // 材质主色在 shader 内与顶点色相乘（GL 变体在 CPU 侧折入；因系数为逐几何常量，
    // 与插值可交换：lerp(c×f) == lerp(c)×f）。
    // 逐实例颜色乘在中间：`inst_c` 缺省 (1,1,1) ⇒ `x*1` 逐位不变 ⇒ 无 colors 数组时对拍回归不破。
    ps_output.color  = vs_input.color * vs_input.inst_c * g_base_color.rgb;
    // 法线：逐实例的**逆缩放 + 旋转**（`M_i⁻ᵀ` 的方向部分 = R · S⁻¹），再乘父级的 `g_normal`（逆转置）。
    // v7 `M7`：同 `record.hlsl` —— 逐行点积替代 `(float3x3)` 转换（GLSL 不允许 C 风格转换）。
    const float3 n_ls = asg_rotate_by_quat(vs_input.normal / vs_input.inst_s, rotation);
    // 2026-11-11：`g_normal` 拆成 3 列（payload 240B）⇒ 显式列线性组合（与 `mul(mat4, v)` 等价）。
    ps_output.normal = g_normal0.xyz * n_ls.x + g_normal1.xyz * n_ls.y + g_normal2.xyz * n_ls.z;
    ps_output.world  = world_pos.xyz;
    // 走甲：自发光系数随接口传给 PS（nointerpolation → GLSL flat，不参与插值）。
    ps_output.emissive = g_emissive.rgb;
    // v4 F.4 收尾（验证实例）：自定义参数随接口传给 PS（nointerpolation = per-draw 常量语义）。
    ps_output.params = g_params;
    // v5 G2：PBR 金属度/粗糙度随接口传给 PS（同上，per-draw 常量语义）。
    ps_output.mr = g_pbr.xy;
    // v6 批次 1：半透明参数（有效 cutoff + 主色系数 alpha + BLEND 开关）随接口传给 PS（同 走甲 惯例）。
    ps_output.alpha_params = g_alpha.xyz;
    // v6 批次 3 步 1：遮蔽强度（per-draw 常量）随接口传给 PS（同 走甲 惯例）。
    ps_output.occlusion = g_surface.x;
    // v6 批次 3 步 2：**有效**法线强度（per-draw 常量；无贴图 ⇒ 0）随接口传给 PS（同 走甲 惯例）。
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

// =============================== PS 区 ===============================
#pragma fragment ps_main

Texture2D    g_base_tex;
SamplerState g_base_sampler;
Texture2D    g_emissive_tex;
SamplerState g_emissive_sampler;
// v5 G2 收尾：MR 贴图（线性数据，非 sRGB）——G = roughness，B = metallic。
Texture2D    g_mr_tex;
SamplerState g_mr_sampler;
// v6 批次 3 步 1：遮蔽贴图（线性数据，非 sRGB）—— **R 通道**为遮蔽因子（无贴图绑白纹理）。
Texture2D    g_occlusion_tex;
SamplerState g_occlusion_sampler;
// v6 批次 3 步 2：法线贴图（线性数据，非 sRGB）—— **RGB 通道**为切线空间扰动法线（`2·rgb − 1`）；
// 无贴图绑白纹理（那时强度为 0 ⇒ 扰动被短路，采样值不参与结果）。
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

// 「屏幕导数推 TBN」的单点实现（`B` 路线）。⚠️ 本 include 之前必须定义 `ASG_DDY`：现代三端
// （D3D11/D3D12/VK）的 `ddy` 与 HLSL 语义一致 ⇒ 直接 `ddy`；GL 端窗口 y 向上、DG 未补偿
// ⇒ 那里取反（见 record_ps_gl.hlsl 与 docs/verification/ddx_convention.md）。
#ifdef ASG_IS_GL
// GL：窗口 y 向上且 DG 未对导数补偿 ⇒ ddy 必须整体取反（见 asg_tbn.hlsli 头注释）。
#define ASG_DDY(v) (-(ddy(v)))
#else
#define ASG_DDY(v) ddy(v)
#endif
#include "asg_tbn.hlsli"

// 整帧灯参（每帧每录制 ctx Map，cbuffer 20 floats，与 backend/light_params.h 对齐）。
// ⚠️ **ABI 冻结面**：asg_light() 与 T1 用户源按名读这 5 个字段 —— 不得追加/重排（D82/D86）。
cbuffer LightParams
{
    float4 g_ambient;
    float4 g_directional;
    float4 g_dir;
    float4 g_view_pos;
    float4 g_spec;
};

// 多光源数组（v5 G2 收尾；布局真源 = backend/light_array.h，两处逐字对齐）。
// 与 LightParams **并列**：后者冻结、只承载"环境 + 第一盏平行光"（供 asg_light），本组承载
// 全部灯（供 asg_pbr 的多灯循环）。上限 dir 4 / point 8 / spot 4。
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

// v5 G3：IBL 三张预计算图 + 采样公式（**单点实现**，四份 PS 共用同一文件 → 公式漂移在结构上被排除）。
#include "asg_ibl.hlsli"

//   PBR（v5 G2：glTF metallicRoughness + Cook-Torrance GGX 直接光）：
//     albedo   = g_base_tex × color（color = 顶点色 × 材质主色，VS 已乘）
//     metallic / roughness = per-draw（glTF factor；MR 贴图采样见后续切片）
//     final    = 环境(近似) + 直接光[(kD·albedo + spec)·NdotL·light] + emissive
//   ⚠️ 本式与 T1 ABI（`asg_abi.hlsli` 的 `asg_pbr`）**必须逐式一致**——"T1 复刻内置"靠
//      逐位对拍判定；改这里必须同步改 ABI 实现与 `user/t1_replica.hlsl`。
float4 ps_main(in AsgPSInput ps_input) : SV_Target
{
    // v6 批次 1（半透明 · MASK 档）：取**完整 RGBA** 采样（下面仍只取 .rgb ⇒ 既有算式逐字不变），
    // 再按 MASK 判据二值裁剪。glTF 语义：alpha = 主色贴图 .a × 主色系数 .a（系数由 VS 经
    // `g_alpha.y` 送达）。⚠️ 非 MASK 材质 `x == 0` ⇒ `clip(alpha - 0)` **永不触发**（alpha ≥ 0）
    // ⇒ 既有不透明场景**逐位不变**是构造性保证（见 docs/planning/alpha_blending.md §2）。
    const float4 base_sample = g_base_tex.Sample(g_base_sampler, ps_input.uv);
    if ((base_sample.a * ps_input.alpha_params.y - ps_input.alpha_params.x) < 0.0)
    {
        discard; // v7 `M7`：GLSL 无 `clip()`（DG 报 C7506）
    }
    const float3 albedo = base_sample.rgb * ps_input.color;
    const float3 emissive =
        g_emissive_tex.Sample(g_emissive_sampler, ps_input.uv).rgb * ps_input.emissive;

    // v6 批次 3 步 2（法线 / glTF `normalTexture`）：切线空间扰动法线（TBN `B` 路线，屏幕导数解算，
    // 见 asg_tbn.hlsli）。无贴图 ⇒ `ps_input.normal_params == 0` ⇒ 直接返回几何法线 ⇒ **既有场景
    // 逐位不变**（构造性）。
    // ⚠️ 与 T1 ABI（`asg_abi.hlsli::asg_pbr`，直接用 `f.normal_ws`）的**逐式一致**仅在"无法线贴图"
    //    时成立 —— T1 不暴露法线贴图（决策 N4 / D82）⇒ 带法线贴图的资产只在内置材质下生效，
    //    这也是 `scene_diff --scene t1mr` 在构建期**中性化法线贴图**的原因（同遮蔽的处理）。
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

    // glTF metallicRoughnessTexture（v5 G2 收尾）：G = roughness，B = metallic，与 per-draw
    // factor（ps_input.mr）**相乘**。无 MR 贴图时绑白色纹理 → 采样 (1,1) → factor × 1.0f
    // 浮点精确 → 与"只吃 factor"的旧画面**逐位一致**（既有场景零扰动，已验证）。
    const float2 mr_tex = g_mr_tex.Sample(g_mr_sampler, ps_input.uv).gb;
    const float metallic = saturate(ps_input.mr.x * mr_tex.y);
    const float roughness = clamp(ps_input.mr.y * mr_tex.x, 1e-3, 1.0);

    // 多光源（v5 G2 收尾）：**所有灯共用同一个 BRDF**，逐盏累加；环境项仍来自 LightParams。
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

    // IBL 环境项（v5 G3）：**替换** v5 G2 的常量近似 `g_ambient × albedo` —— 常量意味着
    // "四面八方一样亮"，而环境光本质是**有方向性的半球积分**（推导见 asg_ibl.hlsli）。
    // ⚠️ 与 asg_abi.hlsli::asg_pbr / record_ps_gl.hlsl **必须逐式一致**（T1 复刻靠逐位对拍）。
    // v6 批次 3 步 1（遮蔽 / glTF `occlusionTexture`）：**只乘环境 / 间接光项**（直接光不乘，
    // glTF 语义）。无贴图绑白纹理 ⇒ `.r = 1` ⇒ `mix(1, 1, s) == 1`（浮点精确）⇒ 既有画面逐位不变。
    // ⚠️ 与 `asg_abi.hlsli::asg_pbr` 的**逐式一致**仅在"无 AO 贴图"时成立（那时乘 1）——
    //     T1 不暴露遮蔽贴图（决策 N4 / D82），故 ABI 侧**不**加这一乘：带 AO 贴图的资产只在内置
    //     材质下生效。
    // ⚠️ 由此，**带 AO 贴图的资产不能直接进 `t1` / `t1mr` 逐位对拍**（内置乘、复刻不乘 ⇒ 必不同）：
    //     ToyCar 的 glTF **自带** `occlusionTexture`（`ToyCar.gltf:526`），故 `scene_diff --scene t1mr`
    //     在**构建期**把遮蔽贴图中性化（`clear_occlusion_rec`，见 tools/scene_diff/main.cpp）——
    //     两侧都不乘（`.r = 1`）⇒ 逐位对拍只测 MR 真贴图那**一个**变量。遮蔽自身的整链判据在
    //     `--scene ao` / `aobase`（配 `--expect-replica differ`）。
    const float occlusion_sample = g_occlusion_tex.Sample(g_occlusion_sampler, ps_input.uv).r;
    // ⚠️ HLSL 里是 `lerp`（`mix` 是 GLSL 名 —— HLSL 编译器直接报 `no matching overloaded function`）。
    float3 shaded = asg_ibl_ambient(nrm, view_dir, f0, diffuse_color, roughness, n_dot_v, g_ambient.xyz)
                    * lerp(1.0, occlusion_sample, ps_input.occlusion);

    // ⚠️ 下列三段与 T1 ABI（`asg_abi.hlsli::asg_pbr`）**必须逐式一致** —— 「T1 复刻内置」靠
    //    逐位对拍判定（`scene_diff --scene t1 / t1mr`，四端 max=0）。改这里须同步改 ABI 两处实现。
    //    单盏平行光时与本文件旧版（直接 g_dir/g_directional）逐位相同：同一归一化方向值、
    //    同一表达式顺序、`ambient + 贡献` 一次加法。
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
    // 点光：衰减 1/max(d², radius²)（约定见 light_array.h）。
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
    // 聚光：点光衰减 × 锥形衰减（cosθ 在 cos(outer)→cos(inner) 间线性过渡后平方）。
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
    // 自发光是加项（不参与光照，与 glTF emissive 语义一致）。
    // v6 批次 1 步骤 2（BLEND 档）：**仅** `alphaMode = BLEND`（z = 1）时输出真 alpha
    // `albedo.a × 系数.a`（供 PSO 的 SrcAlpha/InvSrcAlpha 混合）；其余（OPAQUE / MASK / 无材质）
    // 恒 1.0 ⇒ 既有场景**逐位不变**（混合关闭时输出 alpha 本就无去处，不该动它）。
    const float out_alpha = (ps_input.alpha_params.z > 0.5)
                                ? base_sample.a * ps_input.alpha_params.y
                                : 1.0;
    return float4(shaded + emissive, out_alpha);
}