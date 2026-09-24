// pls_ps_modern.hlsl —— T1 契约轨的**现代化端 PS 入口**（asg 提供，用户不写）。
//
// 组装方式（见 backend/shader_loader.cpp 的 T1 分支）：
//     [用户源（含其 include 展开：pls_abi.hlsli → 本平台 ABI 实现）] + [本文件]
// 即：本文件在用户源**之后**拼接，因此可以直接调用用户实现的 `pls_material()`（HLSL 先声明后使用）。
//
// 职责：把 asg 内部的 `PlsPSInput`（VS→PS 接口）转成 ABI 的 `PlsFragmentIn`，然后调用用户函数。
// VS 不在这里——T1 首期**复用内置 VS**（`record.hlsl` 的 VS 区），与本文件配对。
//
// ⚠️ 本文件是 **asg 侧自检**对象：拼装后的整份源必须齐备契约资源名（由 pls_abi.hlsli 提供）。

#include "pls_psinput.hlsli" // 现代端实现（含 emissive；无 slice）

float4 main(in PlsPSInput ps_input) : SV_Target
{
    PlsFragmentIn f;
    f.uv        = ps_input.uv;
    f.color     = ps_input.color;
    f.normal_ws = ps_input.normal;
    f.world_pos = ps_input.world;
    f.emissive  = ps_input.emissive;
    f.params    = ps_input.params;
    f.mr        = ps_input.mr;
    return pls_material(f);
}
