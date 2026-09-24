// pls_psinput.hlsli —— VS → PS 接口结构体（**现代端**：VK / D3D11 / D3D12）。
//
// 契约载体是**成员名**，不是语义索引（见 docs/reference/shader_contract.md §4.3）：
//   GL 端有同名结构体但语义索引不同（pls_psinput_gl.hlsli），由 shader_loader 按平台
//   在 include 展开时重定向——用户 shader 只依赖成员名，两端源码完全相同。
//
// 成员语义（§4.1）：
//   uv       原始 UV
//   color    顶点色 × 材质主色（VS 已乘）
//   normal   世界空间法线（已用 world 的逆转置变换）
//   world    世界空间位置
//   emissive 自发光系数（per-draw 常量；nointerpolation → GLSL flat，不参与插值）
//   params   用户自定义参数（per-draw 常量；v4 F.4 收尾**验证实例**，见 shader_contract.md §13）
//   mr       PBR 金属度/粗糙度（per-draw 常量；x = metallic, y = roughness，v5 G2）
//
// ⚠️ 本文件由 asg 维护；用户 shader 通过 #include "pls_psinput.hlsli" 引用，
//    asg 在加载期展开（DG 不参与 include 解析）。

struct PlsPSInput
{
    float4 pos    : SV_Position;
    float2 uv     : TEXCOORD0;
    float3 color  : COLOR0;
    float3 normal : TEXCOORD1;
    float3 world  : TEXCOORD2;
    nointerpolation float3 emissive : TEXCOORD3;
    nointerpolation float4 params   : TEXCOORD4;
    nointerpolation float2 mr       : TEXCOORD5;
};
