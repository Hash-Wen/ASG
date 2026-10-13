// asg_tbn.hlsli —— 「由屏幕导数推切线空间基（TBN）」的**单点实现**（法线贴图 `B` 路线；多点共用）。
//
// 为什么走屏幕导数（rather than 读 glTF `TANGENT`）：零顶点带宽、不读额外顶点属性、不吃 GL 的
// 属性余量；代价是硬边 / UV 接缝 / 大 UV 处退化（评估见 docs/planning/normal_ao.md §3）。
//
// ⚠️ **前置条件**：include 本文件**之前**必须定义 `ASG_DDY(v)` —— 四端的 `ddy` 符号约定**不一致**：
//     - 现代三端（D3D11 / D3D12 / Vulkan）：`#define ASG_DDY(v) ddy(v)`
//     - GL 端：`#define ASG_DDY(v) (-(ddy(v)))`
//       理由：GL 窗口 y 向上，DG 未对导数做符号补偿 ⇒ `ddy` 整体取反，由它推出的 T / B
//       **同时反向** ⇒ 切线空间扰动镜像。**实测与处置**见 docs/verification/ddx_convention.md。
//   ⚠️ 这两处（现代 / GL 各自的 `#define`）是**一对**：改一处必须改另一处（回归断言 `gpu_ddx_*`
//      会在 GL 行为变化时报警）。
//
// 引用实现：Christian Schüler, "Normal Mapping Without Precomputed Tangents"（屏幕导数解
// dp/duv 的 2×2 线性系统；不预计算、不插值切线）。

#ifndef ASG_DDY
#error "asg_tbn.hlsli 需要先定义 ASG_DDY(v)：现代端 = ddy(v)，GL 端 = (-(ddy(v)))"
#endif

// 把**切线空间扰动法线**作用到几何法线上，返回世界空间扰动法线（已归一化）。
//   geo_normal_ws ：世界空间几何法线（**须已归一化**，与顶点法线同一空间）
//   world_pos     ：世界空间位置（插值后；与 uv 一起用于解 T/B）
//   uv            ：UV（TEXCOORD_0）
//   tangent_normal：法线贴图采样值**解包后**的切线空间法线（`2·tex − 1`，**未**乘强度）
//   scale         ：**有效**法线强度（`material_util.h::effective_normal_scale`）
//
// ⚠️ **零扰动是构造性保证**（同 `effective_alpha_cutoff` 的手法）：无法线贴图 ⇒ `scale == 0`
//     ⇒ 首行直接返回 `geo_normal_ws`，**不进入**任何扰动算术 ⇒ 与改造前**逐位一致**
//    （若改成"乘 0 后仍走一遍 normalize"，`normalize(normalize(N))` 可能差 1 ulp，T1 逐位对拍会红）。
//     另：glTF `normalTexture.scale = 0` 的语义本就是"不扰动" ⇒ 这里走同一条路径，不冲突。
float3 asg_normal_map(float3 geo_normal_ws, float3 world_pos, float2 uv, float3 tangent_normal,
                      float scale)
{
    if (scale == 0.0f)
    {
        return geo_normal_ws; // 无贴图 / 强度 0：逐位不变的构造性支点（见上）
    }

    // 强度**只作用在切平面内**（z 不变）—— glTF `normalTexture.scale` 语义。
    const float3 tn = float3(tangent_normal.xy * scale, tangent_normal.z);

    // 屏幕导数推 T / B（Schüler）：解 `[dp1 dp2] = [T B] · [duv1 duv2]` 的 2×2 线性系统。
    const float3 dp1 = ddx(world_pos);
    const float3 dp2 = ASG_DDY(world_pos);
    const float2 duv1 = ddx(uv);
    const float2 duv2 = ASG_DDY(uv);

    const float3 dp2perp = cross(dp2, geo_normal_ws);
    const float3 dp1perp = cross(geo_normal_ws, dp1);
    float3 tangent = dp2perp * duv1.x + dp1perp * duv2.x;
    float3 bitangent = dp2perp * duv1.y + dp1perp * duv2.y;

    // 归一化：**T、B 各自归一**（= `ddx_probe` 的参考形态 `derive_tbn`、其断言 `P2-tbn-orthonormal`；
    // 亦与 glTF 的「T / B / N 正交归一」约定一致）。
    // ⚠️ **不要**退回"共享 `invmax` + 幅值下限"那种写法（本文件曾如此）：
    //    |T| = |B| ∝ |ddx(world)| · |ddx(uv)| —— **放大观察时两者同时变小**，且按放大倍数**平方**衰减
    //    ⇒ 任何 ~1e-12 量级的幅值下限都会在「物体占屏 ≳1k px」被触发、把 T/B 钳成**亚单位**，
    //      而未同步缩小的 `geo_normal_ws * tn.z` 项占优 ⇒ **近看凹凸被压平**（实测扰动角：
    //      1.2k px 时 45°→35°、3.6k px 时 →4°，即"越近越平"；复现 `.ai_scratch/tbn_zoom_repro.ps1`）。
    //    故下限只许挡**真退化**（UV 常量 / 退化面 / 大 UV 处 T、B 近零）。
    const float tl2 = dot(tangent, tangent);
    const float bl2 = dot(bitangent, bitangent);
    if (tl2 <= 1e-24f || bl2 <= 1e-24f)
    {
        return geo_normal_ws; // 真退化 ⇒ 无从扰动（与 scale == 0 同一条"直接返回几何法线"的路）
    }
    tangent = tangent * rsqrt(tl2);
    bitangent = bitangent * rsqrt(bl2);

    return normalize(tangent * tn.x + bitangent * tn.y + geo_normal_ws * tn.z);
}
