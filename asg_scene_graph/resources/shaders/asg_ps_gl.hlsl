// asg_ps_gl.hlsl —— T1 契约轨的 **GL 端 PS 入口**（asg 提供，用户不写）。
//
// 与 `asg_ps_modern.hlsl` 的唯一差别：GL 端的 `AsgPSInput`（asg_psinput_gl.hlsli）多带
// `slice` / `emissive_slice` / `mr_slice`（由 asg 的 GL VS 从 ATTRIB4/5/9 转发而来），必须折进
// `AsgFragmentIn.asg_slices` 才能让 `asg_sample_*()` 采到正确的 array 层。
// 用户源对此**不可见**（两端用户代码逐字相同）。
//
// VS 不在这里——T1 复用内置 GL VS（`record_vs_gl.hlsl`），与本文件配对。
// 与内置程序（record_ps_gl.hlsl）**并存但互斥使用**：内置材质用内置程序，T1 材质用本文件。

#include "asg_psinput.hlsli" // GL 平台展开为 asg_psinput_gl.hlsli（含 slice/emissive_slice）

float4 main(in AsgPSInput ps_input, in bool is_front_face : SV_IsFrontFace) : SV_Target
{
    AsgFragmentIn f;
    f.uv         = ps_input.uv;
    f.color      = ps_input.color;
    // v7 双面材质：背面把法线翻向观察者（与内置 PS 同一条语义）。
    // ⚠️ 已验证：GL 的 `SV_IsFrontFace` 与 D3D/VK **语义一致**（取反反而更糟，已回退）。
    f.normal_ws  = is_front_face ? ps_input.normal : -ps_input.normal;
    f.world_pos  = ps_input.world;
    f.emissive   = ps_input.emissive;
    f.asg_slices = float3(ps_input.slice, ps_input.emissive_slice, ps_input.mr_slice);
    f.params     = ps_input.params;
    f.mr         = ps_input.mr;
    // v6 批次 1（半透明 · MASK 档）：与 asg_ps_modern.hlsl / 内置 PS 同一判据（见其注释）。
    // ⚠️ GLSL 无 `clip()`（C7506）⇒ `discard`。
    if (asg_sample_base(f).a * ps_input.alpha_params.y - ps_input.alpha_params.x < 0.0)
        discard;
    return asg_material(f);
}
