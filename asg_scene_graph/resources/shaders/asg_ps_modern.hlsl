// asg_ps_modern.hlsl —— T1 契约轨的**现代化端 PS 入口**（asg 提供，用户不写）。
//
// 组装方式（见 backend/shader_loader.cpp 的 T1 分支）：
//     [用户源（含其 include 展开：asg_abi.hlsli → 本平台 ABI 实现）] + [本文件]
// 即：本文件在用户源**之后**拼接，因此可以直接调用用户实现的 `asg_material()`（HLSL 先声明后使用）。
//
// 职责：把 asg 内部的 `AsgPSInput`（VS→PS 接口）转成 ABI 的 `AsgFragmentIn`，然后调用用户函数。
// VS 不在这里——T1 首期**复用内置 VS**（`record.hlsl` 的 VS 区），与本文件配对。
//
// ⚠️ 本文件是 **asg 侧自检**对象：拼装后的整份源必须齐备契约资源名（由 asg_abi.hlsli 提供）。

#include "asg_psinput.hlsli" // 现代端实现（含 emissive；无 slice）

float4 main(in AsgPSInput ps_input, in bool is_front_face : SV_IsFrontFace) : SV_Target
{
    AsgFragmentIn f;
    f.uv        = ps_input.uv;
    f.color     = ps_input.color;
    // v7 双面材质：背面把法线翻向观察者（与内置 PS 同一条语义）。
    // ⚠️ 必须与 record.hlsl 同式，否则 T1「复刻内置」的逐位对拍会红（实测）。
    f.normal_ws = is_front_face ? ps_input.normal : -ps_input.normal;
    f.world_pos = ps_input.world;
    f.emissive  = ps_input.emissive;
    f.params    = ps_input.params;
    f.mr        = ps_input.mr;
    // v8 ②a/②b：材质扩展参数（与内置 PS 同源 —— 由 VS 经 `AsgPSInput` 传来，都是运行时值）。
    // ⚠️ 这三行是 `asg_pbr_full()` 与内置 PS「逐位一致」的前提：ABI 侧必须拿到**运行时值**
    //    （而非编译期常量），否则编译器单边常量折叠 ⇒ FMA 差异 ⇒ `t1mr` 出现 max=5 的散点。
    f.specular  = ps_input.specular;
    f.ior       = ps_input.ior;
    f.clearcoat = ps_input.clearcoat;
    // v6 批次 1（半透明 · MASK 档）：T1 的裁剪判据与内置 PS **同一定义**（glTF：主色贴图 .a ×
    // 主色系数 .a），由 asg 侧施加 —— 用户 shader 既不参与也无需感知（`asg_sample_base` 是 ABI
    // 白名单函数，见 shader_contract.md §4.1）。非 MASK ⇒ cutoff 0 ⇒ 永不触发。
    if ((asg_sample_base(f).a * ps_input.alpha_params.y - ps_input.alpha_params.x) < 0.0)
    {
        discard; // v7 `M7`：GLSL 无 `clip()`（DG 报 C7506）
    }
    return asg_material(f);
}
