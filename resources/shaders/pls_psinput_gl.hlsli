// pls_psinput_gl.hlsli —— VS → PS 接口结构体（**GL 端**）。
//
// 与 pls_psinput.hlsli（现代端）**成员名相同**、语义索引不同（见
// docs/reference/shader_contract.md §4.3）：GL 端额外携带 slice / emissive_slice
// （折入的顶点属性，见 vertex_layout.h），且 emissive 沿用 TEXCOORD5（保持既有分配，
// 不改动 GL 端 shader 的语义编号）。
//
// ⚠️ GL 端的 emissive **不加 nointerpolation**：其值来自折入的顶点属性（每顶点相同），
//    普通插值结果恒定，且避免老 GL 驱动对 flat 的额外要求。现代端则从 cbuffer 取，
//    加 nointerpolation（源码已确认 DG 转换器支持 → GLSL flat）。
//
// 用户 shader 引用 pls_psinput.hlsli；加载期为 GL 平台时由 shader_loader 重定向到本文件。

struct PlsPSInput
{
    float4 pos            : SV_Position;
    float2 uv             : TEXCOORD0;
    float3 color          : COLOR0;
    float3 normal         : TEXCOORD1;
    float3 world          : TEXCOORD2;
    float  slice          : TEXCOORD3;
    float  emissive_slice : TEXCOORD4;
    float3 emissive       : TEXCOORD5;
    float4 params         : TEXCOORD6; // 自定义参数（折入顶点属性 ATTRIB7；v4 F.4 收尾验证实例）
};
