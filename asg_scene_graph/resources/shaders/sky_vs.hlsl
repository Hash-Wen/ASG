// sky_vs.hlsl —— IBL **天空盒背景**的顶点着色器（全屏三角形，v5 G3）
//
// ---------------------------------------------------------------------------
// 为什么与 PS 分两个文件
// ---------------------------------------------------------------------------
// 同 `record_vs_gl.hlsl` / `record_ps_gl.hlsl` 的先例：DG 的 HLSL→GLSL 转换对
// **条件编译的双 main 源**不稳定，故 GL 端保持"一阶段一文件"。天空盒两端统一走两文件形态
// ⇒ 一份源四端通用，不需要 GL 特供变体（本文件不触碰任何 GL 能力边界）。
//
// ---------------------------------------------------------------------------
// 职责
// ---------------------------------------------------------------------------
// 不做几何变换：用 `SV_VertexID` 生成覆盖全屏的三角形，再把 NDC 经 `g_InvViewProj` 反算成
// **世界空间射线**插值给 PS。**背景必须跟随相机**，所以每帧的逆矩阵由 CPU 写入 `SkyParams`
//（布局真源 `backend/sky_params.h`；`InvViewProj` 来自 `FrameInput::view_proj` 求逆）。
//
// 深度：本遍**关闭深度测试**且画在**清屏之后、物体之前**（见两端 Path）⇒ `pos.z` 不参与比较，
// 取 0（反深度约定下 0 = 远平面，语义直观）。

cbuffer SkyParams
{
    float4x4 g_InvViewProj; // 逆(视图 × 投影)：NDC → 世界
};

struct SkyVSOut
{
    float4 pos    : SV_Position;
    float3 ray_ws : TEXCOORD0; // 世界空间射线（未归一化，插值到 PS）
};

SkyVSOut main(uint vertex_id : SV_VertexID)
{
    // 全屏三角形：id 0/1/2 → uv (0,0)/(2,0)/(0,2) → NDC (-1,-1)/(3,-1)/(-1,3)。
    // 比"两个三角形的 quad"少一次对角线插值、且没有接缝。
    const float2 uv = float2(float((vertex_id << 1) & 2u), float(vertex_id & 2u));
    const float2 ndc = uv * 2.0 - 1.0;

    SkyVSOut o;
    o.pos = float4(ndc, 0.0, 1.0);

    // NDC → 世界：w 分量做透视除法。取远平面上的点，归一化后即"相机 → 该像素"的方向。
    const float4 world = mul(g_InvViewProj, float4(ndc, 0.0, 1.0));
    o.ray_ws = world.xyz / world.w;
    return o;
}
