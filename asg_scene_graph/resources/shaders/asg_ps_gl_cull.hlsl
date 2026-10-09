// asg_ps_gl_cull.hlsl —— T1 契约轨的 **GL 端 PS 入口【单面材质版，背面剔除】**（asg 提供，用户不写）
//
// 与 `asg_ps_gl.hlsl` 的**唯一**差别：入口多收 `SV_IsFrontFace` 并在首行 `discard` 背面像素。
// 为什么 GL 端必须在着色器层剔除：DG 的 GL 后端**不应用 PSO 的 `CullMode`**
//（`docs/troubleshooting/gl_backend.md` §8.10 实测）⇒ 单面材质的薄壳几何背面暴露且法线朝外 ⇒ 发黑。
//
// ⚠️ **用户源对此完全不可见**：用户仍只写 `asg_material()`，两端用户代码逐字相同 —— 这是 T1
//   「同一份用户源四端通用」不受本变体影响的**结构性保证**（T1 承诺见 planning/t1_contract_abi.md）。
// 变体选择：`ScenePipeline::t1_pso_for(shader, double_sided, …)` 按 `double_sided` 选本文件或
//   `asg_ps_gl.hlsl`（复用已有的 PSO 变体维度，**不新增数据通道/缓存键**）。
//
// 另一处差别（与 asg_ps_gl.hlsl 相同、非本文件独有）：GL 端的 `AsgPSInput`（asg_psinput_gl.hlsli）
// 多带 `slice` / `emissive_slice` / `mr_slice`（asg 的 GL VS 从 ATTRIB4/5/9 转发），必须折进
// `AsgFragmentIn.asg_slices` 才能让 `asg_sample_*()` 采到正确的 array 层。
//
// VS 不在这里——T1 复用内置 GL VS（`record_vs_gl.hlsl`），与本文件配对。
// 与内置程序（record_ps_gl_cull.hlsl）**并存但互斥使用**：内置材质用内置程序，T1 材质用本文件。

#include "asg_psinput.hlsli" // GL 平台展开为 asg_psinput_gl.hlsli（含 slice/emissive_slice）

float4 main(in AsgPSInput ps_input, in bool is_front_face : SV_IsFrontFace) : SV_Target
{
    // 单面材质：背面不画（对齐现代三端的管线级剔除；见文件头"为什么"）。
    if (!is_front_face)
    {
        discard;
    }

    AsgFragmentIn f;
    f.uv         = ps_input.uv;
    f.color      = ps_input.color;
    f.normal_ws  = ps_input.normal;
    f.world_pos  = ps_input.world;
    f.emissive   = ps_input.emissive;
    f.asg_slices = float3(ps_input.slice, ps_input.emissive_slice, ps_input.mr_slice);
    f.params     = ps_input.params;
    f.mr         = ps_input.mr;
    // v6 批次 1（半透明 · MASK 档）：与 asg_ps_gl.hlsl / asg_ps_modern.hlsl / 内置 PS 同一判据
    //（见 asg_ps_modern.hlsl 同处注释）；非 MASK ⇒ cutoff 0 ⇒ 永不触发。
    // ⚠️ GLSL 无 `clip()`（C7506）⇒ `discard`。
    if (asg_sample_base(f).a * ps_input.alpha_params.y - ps_input.alpha_params.x < 0.0)
        discard;
    return asg_material(f);
}
