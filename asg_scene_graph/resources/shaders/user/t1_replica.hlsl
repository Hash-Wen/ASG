// user/t1_replica.hlsl —— **T1 契约轨**样例：复刻 asg 内置材质效果（v4 F.4b-4）。
//
// 用途：作为 T1-P1 的验收用例——它逐式等价于内置 PS（record.hlsl / record_ps_gl.hlsl），
// 因此"T1 复刻内置"可以用**逐位对拍**判定（见 docs/planning/t1_contract_abi.md §6 T1-P1），
// 不需要人工判断画面好不好；任何 ABI 语义错误（world/model 空间搞反、主色未折、slice 取错）
// 都会直接表现为像素差异。
//
// 接入方式：与 T2 同一个字段 —— `geometry->material->shader = "user/t1_replica.hlsl"`；
// 轨道由文件自身判定（include 了 `asg_abi.hlsli` → T1）。
//
// 用户**不需要**做这些事（都由 asg 提供，写了会被校验器拒绝）：
//   - 不写入口 `main`（asg 的包装源提供：`asg_ps_modern.hlsl` / `asg_ps_gl.hlsl`）；
//   - 不声明任何契约资源（SceneAttribs / LightParams / 纹理与采样器）；
//   - 不碰 slice（GL 端的 array 层号藏在 ABI 内部成员里）。

#include "asg_abi.hlsli"

// 等价于内置 PS（v5 G2 起内置为 **PBR**）：
//   final = asg_pbr(albedo, normal_ws, world_pos, mr) + emissive
//   albedo   = base_tex × color（color = 顶点色 × 材质主色，VS 已乘）
//   emissive = emissive_tex × emissive 系数（无自发光贴图时绑白纹理、系数为 0）
//   mr       = (metallic, roughness)（per-draw；glTF metallicFactor/roughnessFactor）
// 另乘 `f.params.rgb`（**v4 F.4 收尾的验证实例**，见 shader_contract.md §13）：
//   params 默认为 (1,1,1,1) → `× 1.0f` 浮点精确 → 与内置**逐位一致**，故本样例的
//   「复刻内置」用途不变；把 params 改成非 1 值即可验证该参数**真的送达了 shader**。
float4 asg_material(AsgFragmentIn f)
{
    const float3 albedo = asg_sample_base(f).rgb * f.color * f.params.rgb;
    const float3 emissive = asg_sample_emissive(f).rgb * f.emissive;
    // MR = 贴图（G=roughness / B=metallic）× per-draw factor —— 与内置 PS（record.hlsl）同式。
    const float2 mr_tex = asg_sample_mr(f);
    const float2 mr = float2(f.mr.x * mr_tex.y, f.mr.y * mr_tex.x);
    // v8 ②c：清漆层强度 = factor × 贴图 R（与内置 PS 同式 ⇒ 「T1 复刻内置」仍逐位一致）。
    const float2 clearcoat = float2(f.clearcoat.x * asg_sample_clearcoat(f),
                                    f.clearcoat.y * asg_sample_clearcoat_roughness(f));
    // v8：改用 `asg_pbr_full`（完整材质：specular / ior / clearcoat），与内置 PS 逐式一致。
    // v8 ②c-3：specular 强度 = factor × 贴图 A（与内置 PS 同式）。
    const float4 specular = float4(f.specular.x * asg_sample_specular(f),
                                    f.specular.yzw * asg_sample_specular_color(f));
    return float4(asg_pbr_full(albedo, f.normal_ws, f.world_pos, mr,
                               specular, f.ior, clearcoat) + emissive, 1.0);
}
