// pls_ps_gl.hlsl —— T1 契约轨的 **GL 端 PS 入口**（PLS 提供，用户不写）。
//
// 与 `pls_ps_modern.hlsl` 的唯一差别：GL 端的 `PlsPSInput`（pls_psinput_gl.hlsli）多带
// `slice` / `emissive_slice` / `mr_slice`（由 PLS 的 GL VS 从 ATTRIB4/5/9 转发而来），必须折进
// `PlsFragmentIn.pls_slices` 才能让 `pls_sample_*()` 采到正确的 array 层。
// 用户源对此**不可见**（两端用户代码逐字相同）。
//
// VS 不在这里——T1 复用内置 GL VS（`record_vs_gl.hlsl`），与本文件配对。
// 与内置程序（record_ps_gl.hlsl）**并存但互斥使用**：内置材质用内置程序，T1 材质用本文件。

#include "pls_psinput.hlsli" // GL 平台展开为 pls_psinput_gl.hlsli（含 slice/emissive_slice）

float4 main(in PlsPSInput ps_input) : SV_Target
{
    PlsFragmentIn f;
    f.uv         = ps_input.uv;
    f.color      = ps_input.color;
    f.normal_ws  = ps_input.normal;
    f.world_pos  = ps_input.world;
    f.emissive   = ps_input.emissive;
    f.pls_slices = float3(ps_input.slice, ps_input.emissive_slice, ps_input.mr_slice);
    f.params     = ps_input.params;
    f.mr         = ps_input.mr;
    return pls_material(f);
}
