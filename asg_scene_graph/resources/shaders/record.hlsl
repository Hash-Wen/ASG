// record.hlsl —— 现代端着色程序（**单文件双入口**，v4 F.4b P1 形态；VK / D3D11 / D3D12 使用）。
//
// 一份源里写 VS 与 PS，用 `#pragma vertex` / `#pragma fragment` 标记入口；加载器
// （backend/shader_loader.h 的 load_shader_program）按 pragma 切成两份源：
//   公共区（第一个 pragma 之前） + VS 区（两 pragma 之间） → VS 编译单元（不含 PS 资源）
//   公共区（第一个 pragma 之前） + PS 区（第二个 pragma 之后） → PS 编译单元（不含 DrawItem）
// 两侧各自过契约校验（docs/reference/shader_contract.md §2）。
//
// 本文件的结构亦即**外部 shader 的书写样板**（契约文档 §7 / §11）。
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
};

AsgPSInput vs_main(in VSInput vs_input)
{
    AsgPSInput ps_output;
    const float4 world_pos = mul(g_world, float4(vs_input.pos, 1.0));
    ps_output.pos = mul(g_mvp, world_pos);
    ps_output.uv  = vs_input.uv;
    // 材质主色在 shader 内与顶点色相乘（GL 变体在 CPU 侧折入；因系数为逐几何常量，
    // 与插值可交换：lerp(c×f) == lerp(c)×f）。
    ps_output.color  = vs_input.color * g_base_color.rgb;
    // v7 `M7`：**不用 `(float3x3)` 转换**（GLSL 不允许 C 风格转换，DG 转译会失败）。
    // 逐行点积等价于 `mul((float3x3)g_normal, n)`，四端一致。
    // 2026-11-11：`g_normal` 拆成 3 列（payload 240B）⇒ 显式列线性组合。
    // 与 `mul(mat4, float4(n, 0))` 数学等价（列主序，第 4 列 × 0），四端逐位一致。
    ps_output.normal = g_normal0.xyz * vs_input.normal.x
                     + g_normal1.xyz * vs_input.normal.y
                     + g_normal2.xyz * vs_input.normal.z;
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
// v8 ②c-5：清漆层**独立法线**贴图（RGB，线性；只影响清漆层，不叠加基材法线）。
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
// v7 阴影 `S3`：帧级参数（**PS 读**，与 `LightArray` 同款：不进 `DrawItem` 槽）。
// `g_shadow_params.x` = 1/阴影图边长，`.y` = 深度偏移，`.z` = 开关（0 ⇒ 整段 no-op）。
// ⚠️ **拆成两个 cbuffer**（各自 64B / 16B，CPU 侧用 `SetBufferRange` 绑到同一块缓冲的不同区间）。
// 为什么不用一个 80B 的块：实测同一块里的 `float4` 读到的值与 CPU 写入不符（w 对、y/z 不对），
// 属打包/偏移歧义；拆开后每个 cbuffer 只含**一种**对齐单位，歧义消失。
cbuffer AsgShadowMatrix
{
    // CPU 侧 `asg::mat4` 是列主序（`value[列][行]`），与 HLSL cbuffer 的默认列主序一致。
    // ⚠️ **不要加 `column_major` 限定词**：GL 后端的 HLSL→GLSL 转换器不认它（`error C0502`）。
    float4x4 g_light_view_proj;
};

cbuffer AsgShadowParams
{
    float4   g_shadow_params; // x = 1/边长, y = bias, z = 开关, w = 调试
    // 深度换算：GL 的 NDC z ∈ [-1,1]（存进深度缓冲是 (z+1)/2），其它后端是 [0,1]。
    float4   g_shadow_depth;  // x = z_scale, y = z_offset, z = 世界宽度(2r), w = V 翻转
};

// ---------------------------------------------------------------------------
// v7 `V7.10` 色调映射：`x` = 算子(0 关/1 ACES/2 Reinhard)，`y` = 曝光，`z` = 白点。
// ⚠️ 与 `include/asg/render/tonemap.h` **逐式一致**（那边有单测；改一处必须改另一处）。
// ⚠️ 关闭档**逐位原样返回**：这是"默认档零扰动"的构造性保证。
// ---------------------------------------------------------------------------
cbuffer AsgToneMap
{
    float4 g_tonemap;
};

float3 asg_tonemap_aces(float3 x)
{
    const float3 num = x * (2.51 * x + 0.03);
    const float3 den = x * (2.43 * x + 0.59) + 0.14;
    return saturate(num / max(den, 1e-6));
}

float3 asg_tonemap_reinhard(float3 x, float white_point)
{
    const float w = max(white_point, 1e-4);
    const float inv_w2 = 1.0 / (w * w);
    return saturate(x * (1.0 + x * inv_w2) / max(1.0 + x, 1e-6));
}

float3 asg_tonemap_apply(float3 linear_color)
{
    if (g_tonemap.x < 0.5)
    {
        return linear_color; // 关闭：逐位原样（不做任何算术）
    }
    const float3 exposed = linear_color * g_tonemap.y;
    if (g_tonemap.x < 1.5)
    {
        return asg_tonemap_aces(exposed);
    }
    return asg_tonemap_reinhard(exposed, g_tonemap.z);
}

Texture2D              g_shadow_map;
// ⚠️ 采样器名必须满足 DG 的 **combined sampler** 约定（GL 端强制）：`<纹理名>_sampler`。
// 换别的名字 GL 会拒绝把 HLSL 转 GLSL（实测：`Failed to compile shader 'Modern PS'`）。
#ifdef ASG_IS_GL
// ⚠️ **GL 用手写比较**：GL 的 `SampleCmp` 路径实测"比较结果与参考值无关"——
// k 扫描（cmp(uv,k)，k=0.45/0.50/0.55）在阴影区给出**同一个常数**，而在受光区又与三端逐值相同。
// 因此 GL 改成"用普通采样器读深度 + 自己做 <= 比较"，绕开那条路径。
SamplerState           g_shadow_map_sampler;
#else
SamplerComparisonState g_shadow_map_sampler;
#endif

// 统一的"深度比较"入口：非 GL 走硬件 shadow sampler；GL 走手写比较。
// `cmp(uv, ref)` 语义：返回 1 表示**受光**（ref <= 记录的深度）。
float asg_shadow_cmp(float2 uv, float ref_depth)
{
#ifdef ASG_IS_GL
    const float tex_depth = g_shadow_map.SampleLevel(g_shadow_map_sampler, uv, 0).r;
    return (ref_depth <= tex_depth) ? 1.0 : 0.0;
#else
    return g_shadow_map.SampleCmpLevelZero(g_shadow_map_sampler, uv, ref_depth);
#endif
}
// （调试只读"有没有几何"，用比较采样器即可 —— 深度图不能用普通 SampleLevel/Load，
//  Vulkan 上会返回 0，见 `asg_shadow_factor` 的注释。）

// 3x3 PCF：返回该点的受光系数（0 = 完全在阴影里，1 = 全亮）。
// ⚠️ `g_shadow_params.z == 0` 时**必须**直接返回 1 —— 保证"关阴影"路径与加入本函数之前
//    逐位一致（构造性零扰动，不依赖浮点）。
float asg_shadow_factor(float3 world_pos, float3 normal)
{
    if (g_shadow_params.z < 0.5)
    {
        return 1.0;
    }

    // 法线方向偏移：沿法线推**约 1.5 个纹素的世界距离**，压掉自阴影（acne）。
    // 为什么按纹素算而不是按 bias 算：bias 是"归一化深度"单位，量级随视锥大小变化，
    // 在掠射角表面（如立方体侧面）根本压不住；而"一个纹素的宽度"是几何量，各场景通用。
    const float texel_world = g_shadow_params.x * g_shadow_depth.z; // (1/size) × 2r
    const float3 biased_pos = world_pos + normal * (texel_world * 1.5);
    const float4 light_clip = mul(g_light_view_proj, float4(biased_pos, 1.0));
    const float3 ndc = light_clip.xyz / light_clip.w;
    // ⚠️ V 轴翻转：我们自己造的正交投影**没有**做 API 适配（DG 的 `MatrixOrthoOffCenter*` 会在
    // Vulkan 上翻转 `proj[1][1]`）。阴影图渲染与采样虽然用同一个矩阵，但纹理的 V 轴方向由 API 决定，
    // 两个方向不一致时表现为"整片都在阴影里"（实测：车体全黑）。
    // ⚠️ **V 轴方向按后端取值**（`g_shadow_depth.w`：1 = 翻，0 = 不翻）。
    // CPU 对账实测：受光地板点的 ndc_z 在 VK/D3D 上与阴影图 `size-1-row` 行**精确相等**
    //（0.5674 vs 0.5672），而在 GL 上与 `row` 行相等 —— 两端**方向相反**（纹理原点不同）。
    // 同一个公式硬套会在其中一端采到镜像行：VK 上是整片假阴影、GL 上是影子几乎消失。
    const float2 uv = float2(ndc.x * 0.5 + 0.5,
                             lerp(ndc.y * 0.5 + 0.5, 0.5 - ndc.y * 0.5, g_shadow_depth.w));
    if (ndc.z <= 0.0 || ndc.z >= 1.0
        || uv.x <= 0.0 || uv.x >= 1.0 || uv.y <= 0.0 || uv.y >= 1.0)
    {
        return 1.0; // 视锥外 ⇒ 视为受光（否则边缘会出现一圈假阴影）
    }
    const float3 uv_depth = float3(uv, ndc.z * g_shadow_depth.x + g_shadow_depth.y);
    const float texel = g_shadow_params.x;

    // ---- slope-scaled bias（照 DG `Shadows.fxh::ComputeReceiverPlaneDepthBias`）----
    // 为什么必须这么做：常量 bias 对"倾斜接收面"完全不适用 —— 相邻纹素的深度差随斜率线性增大，
    // 用 0.02 这种一刀切大值虽然能压住 acne，但会让影子**脱离物体**（peter-panning）。
    // DG/Unity 的做法是：由屏幕空间导数求出该像素处"每纹素深度变化量"，按实际斜率给 bias。
    // 变量名**不能**叫 ddx/ddy：那会遮蔽同名内建函数（实测 d3d12/gl 直接编译失败）。
    const float3 dpx = ddx(uv_depth);
    const float3 dpy = ddy(uv_depth);
    const float det = dpx.x * dpy.y - dpx.y * dpy.x;
    const float inv_det = 1.0 / (sign(det) * max(abs(det), 1e-10));
    const float2 slope = float2(dpy.y * dpx.z - dpx.y * dpy.z,
                                -dpy.x * dpx.z + dpx.x * dpy.z) * inv_det;
    // 每纹素换算 + 取绝对值（保守：±1 纹素邻域的 PCF 采样都落在斜率包络内）
    const float slope_scaled_bias = (abs(slope.x) + abs(slope.y)) * texel;

    const float depth = uv_depth.z - g_shadow_params.y - slope_scaled_bias;
    float sum = 0.0;
    [unroll] for (int dy = -1; dy <= 1; ++dy)
    {
        [unroll] for (int dx = -1; dx <= 1; ++dx)
        {
            const float2 offset = float2(dx, dy) * texel;
            sum += asg_shadow_cmp(uv + offset, depth);
        }
    }
    return sum / 9.0;
}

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
float4 ps_main(in AsgPSInput ps_input, in bool is_front_face : SV_IsFrontFace) : SV_Target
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
    // v7 双面材质（`double_sided`）：**背面把法线翻向观察者**。
    // 为什么需要：单面材质背面被剔除，PS 永远看不到 ⇒ 这里对它们无影响；
    // 而双面材质（如判据场景的地板）若不做翻转，正反两面会**共用同一个法线**，
    // 于是"从下方看被上方照亮的板子"仍然吃到直射光 ⇒ 底面也会显出影子（物理上不该有）。
    // 翻转后 `n_dot_l < 0` ⇒ 只剩环境光 ⇒ 底面暗、无影子，符合直觉（同 three.js / glTF 双面语义）。
    // ⚠️ 必须在调用 `asg_pbr`（T1 ABI）之前完成，否则两侧逐位一致性无从谈起。
    // ⚠️ 试过"GL 端 `SV_IsFrontFace` 判定相反 ⇒ 这里取反"：**结果更糟**
    //（立方体整体变暗、影子面积变大）⇒ GL 的 `is_front_face` 语义与 D3D/VK **一致**，已回退。
    // GL 端的明暗/影子差异另有成因（见 planning/shadows.md 的已知问题条目）。
    const float3 raw_normal = normalize(ps_input.normal);
    const float3 geo_normal = is_front_face ? raw_normal : -raw_normal;
    const float3 tangent_normal = g_normal_tex.Sample(g_normal_sampler, ps_input.uv).xyz * 2.0 - 1.0;
    const float3 nrm = asg_normal_map(geo_normal, ps_input.world, ps_input.uv, tangent_normal,
                                      ps_input.normal_params);
    // v8 ②c-5：清漆层**自己的**微表面法线（**不叠加**基材法线，规范语义）。
    // ⚠️ 无清漆法线贴图 ⇒ `clearcoat_normal_params == 0` ⇒ `asg_normal_map` 首行返回 `geo_normal`
    //    （几何法线，而非基材扰动后的 `nrm`）—— 这正是"清漆层独立于基材微表面"的表达。
    //    `t1mr` 场景会中性化法线贴图 ⇒ `geo_normal == nrm` ⇒ 清漆层无变化（判据安全）。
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
    // v8 ②c-5：清漆层用它自己的法线算 N·V（基材用 `n_dot_v`）。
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

    // v7 M4：`KHR_materials_sheen`（**因子档**；两张 sheen 贴图通道尚未接入）。
    // 近似取值：掠射角 Fresnel 权重的光泽项 `sheenColor · (1−NdotV)^5 · (1−roughness)` ——
    // 规范里 sheen 就是"掠射角处的丝绒光泽"，方向性由 Fresnel 主导，这一项足以体现。
    // ⚠️ 规范默认 `sheenColorFactor = (0,0,0)` ⇒ 表达式恒 0 ⇒ **既有场景逐位不变**（构造性）。
    // ⚠️ 必须**先判定再相乘**：若某个 VS 没填 `sheen_color`（未初始化 ⇒ 可能是 NaN），
    // `NaN * 0` 仍是 NaN，会污染整条着色链（实测：`t1mr` 与基线出现 1.8% 差异）。
    // 用比较做闸门 ⇒ NaN 走 false 分支 ⇒ 严格 0（构造性零扰动，不依赖调用方填值）。
    const float sheen_amount = ps_input.sheen_color.r + ps_input.sheen_color.g
                             + ps_input.sheen_color.b;
    const float3 sheen_term = (sheen_amount > 0.0)
                                  ? ps_input.sheen_color * pow(saturate(1.0 - n_dot_v), 5.0)
                                        * (1.0 - saturate(ps_input.sheen_roughness))
                                  : float3(0.0, 0.0, 0.0);
    const float alpha = roughness * roughness;
    const float alpha2 = alpha * alpha;
    const float k = alpha * 0.5;
    // v8 ②b：清漆层参数（per-draw **运行时值**；规范默认 0 ⇒ 该项数值为 0）。
    // ⚠️ 必须是运行时值：ABI 侧的 `asg_pbr_full` 拿同样的值，两边才同构（否则 FMA 差异）。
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

    // v7 阴影：**只衰减直射项**（环境/IBL 不该被遮住 —— 现实里影子里的天空光仍在）。
    // 做法是把系数乘进**每一盏直射光**的累加项里，而**不**在最后整体乘 `shaded`：
    //   · 关闭档下 `asg_shadow_factor()` 恒返回 **1.0**，浮点上 `x * 1.0 == x` 逐位相等
    //     ⇒ `t1`/`t1mr` 的 ABI 逐位对拍不受影响（整体改累加顺序则**会**破坏逐位一致）；
    //   · 之前"最后整体乘"的表现是**影子纯黑**（连环境项一起乘掉），观感不自然（用户实测反馈）。
    const float shadow_factor = asg_shadow_factor(ps_input.world, nrm);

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
        // v8 ②c-5：清漆层用**它自己的法线**算半程向量与 N·L（基材仍用 `nrm`）。
        const float cc_ndl = max(dot(cc_nrm, light_dir), 0.0);
        const float3 cc_half = normalize(light_dir + view_dir);
        const float cc_ndh = max(dot(cc_nrm, cc_half), 0.0);
        const float cc_vdh = max(dot(view_dir, cc_half), 0.0);
        shaded += (diffuse_color + spec + sheen_term
                   + asg_clearcoat_spec(cc_ndv, cc_ndl, cc_ndh, cc_vdh, cc_factor, cc_roughness))
                  * n_dot_l * g_dir_color[i].rgb * shadow_factor;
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
        // v8 ②c-5：清漆层用**它自己的法线**算半程向量与 N·L（基材仍用 `nrm`）。
        const float cc_ndl = max(dot(cc_nrm, light_dir), 0.0);
        const float3 cc_half = normalize(light_dir + view_dir);
        const float cc_ndh = max(dot(cc_nrm, cc_half), 0.0);
        const float cc_vdh = max(dot(view_dir, cc_half), 0.0);
        shaded += (diffuse_color + spec + sheen_term
                   + asg_clearcoat_spec(cc_ndv, cc_ndl, cc_ndh, cc_vdh, cc_factor, cc_roughness))
                  * n_dot_l * g_point_color[i].rgb / dist2 * shadow_factor;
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
        // v8 ②c-5：清漆层用**它自己的法线**算半程向量与 N·L（基材仍用 `nrm`）。
        const float cc_ndl = max(dot(cc_nrm, light_dir), 0.0);
        const float3 cc_half = normalize(light_dir + view_dir);
        const float cc_ndh = max(dot(cc_nrm, cc_half), 0.0);
        const float cc_vdh = max(dot(view_dir, cc_half), 0.0);
        shaded += (diffuse_color + spec + sheen_term
                   + asg_clearcoat_spec(cc_ndv, cc_ndl, cc_ndh, cc_vdh, cc_factor, cc_roughness))
                  * n_dot_l * g_spot_color[i].rgb * (cone * cone) / dist2 * shadow_factor;
    }
    // 自发光是加项（不参与光照，与 glTF emissive 语义一致）。
    // v6 批次 1 步骤 2（BLEND 档）：**仅** `alphaMode = BLEND`（z = 1）时输出真 alpha
    // `albedo.a × 系数.a`（供 PSO 的 SrcAlpha/InvSrcAlpha 混合）；其余（OPAQUE / MASK / 无材质）
    // 恒 1.0 ⇒ 既有场景**逐位不变**（混合关闭时输出 alpha 本就无去处，不该动它）。
    const float out_alpha = (ps_input.alpha_params.z > 0.5)
                                ? base_sample.a * ps_input.alpha_params.y
                                : 1.0;
    // v7 M3：KHR_materials_unlit —— 只输出主色（顶点色/贴图/主色系数已在 lbedo 里），
    // 不算直光、不算 IBL、不加 emissive（规范：unlit 语义 = 自发光式着色）。
    if (ps_input.unlit > 0.5)
    {
        return float4(albedo, out_alpha);
    }
    // v7 阴影 `S3`：直射项按阴影系数衰减（**已知近似**：IBL 环境项也会被一起乘暗；
    // 要精确只衰减直射项，需要把环境项与直射项分开累加，留作后续优化）。
    // 调试可视化（`ASG_SHADOW_DEBUG=1`）：
    //   R = ref（片元光空间深度，已减 bias）
    //   G = 该处**是否有几何**（比较采样 1 = 深度 < 0.99）
    //   B = 生产路径算出的阴影系数
    // 用途：R 异常 ⇒ 矩阵/UV 错；G=1 但 B=0 ⇒ 深度比较方向/bias 有问题。
    if (g_shadow_params.w > 0.5)
    {
        // 三点读数（**全部用与生产路径相同的列向量形式**）：
        //   R = 生产路径的阴影系数（PCF 9 tap）      G = 单点 cmp(uv, ref)
        //   B = 单点 cmp(uv, ref - 0.02)            （B=1 而 G=0 ⇒ 差值 < 0.02，bias 可解）
        const float3 biased = ps_input.world + nrm * (g_shadow_params.y * 4.0);
        const float4 clip = mul(g_light_view_proj, float4(biased, 1.0));
        const float3 ndc = clip.xyz / clip.w;
        // V 轴方向同生产分支（按后端取 `g_shadow_depth.w`）。
    const float2 uv = float2(ndc.x * 0.5 + 0.5,
                             lerp(ndc.y * 0.5 + 0.5, 0.5 - ndc.y * 0.5, g_shadow_depth.w));
        // 只用比较采样器（GL 的 sampler2DShadow 不支持 SampleLevel）：
        //   R = 生产路径的 PCF 结果      G = 单点 cmp(uv, ref)      B = cmp(uv, 0.5)（判别 tex 是否 ≥ 0.5）
        const float ref_depth = ndc.z * g_shadow_depth.x + g_shadow_depth.y - g_shadow_params.y;
        // 三点读数（只用比较采样器 —— GL 的 sampler2DShadow 不支持 SampleLevel）：
        //   R = 生产路径的 PCF      G = 单点 cmp(uv, ref)      B = cmp(uv, 0.5)
        const float factor = asg_shadow_factor(ps_input.world, nrm);
        const float single = asg_shadow_cmp(uv, ref_depth);
        const float half_probe = asg_shadow_cmp(uv, 0.5);
        return float4(factor, single, half_probe, 1.0);
    }

    // v7 阴影：**只衰减直射项**（把系数乘进每盏直射光的累加项，见上），
    // 因此这里不再整体乘 `shaded`（否则环境/IBL 也会被一起乘暗 ⇒ 影子纯黑）。
    // v7 `V7.10` 色调映射：在**写线性值给 sRGB 靶之前**做（sRGB 编码由靶格式的硬件完成）。
    // 关闭档 `asg_tonemap_apply` 逐位原样返回 ⇒ 既有画面零扰动。
    return float4(asg_tonemap_apply(shaded + emissive), out_alpha);
}