// user/common.hlsli —— 用户 shader 的**同级共享头**（v4 F.4b-2 样例）。
//
// 放在 shaders/user/ 子目录，用来验证 include 解析规则（见 shader_loader::resolve_include）：
//   `#include "common.hlsli"` → **优先相对 includer 目录**（shaders/user/）→ 命中本文件。
// 若回退到 shaders/ 根解析，这里会找不到（该目录下没有同名文件）。

// 双段 toon 阶梯：与内置 Blinn-Phong 明显不同，便于确认自定义 PS 真的生效。
float3 asg_toon_ramp(float ndl)
{
    return ndl > 0.5 ? float3(1.0, 1.0, 1.0) : float3(0.35, 0.35, 0.35);
}
