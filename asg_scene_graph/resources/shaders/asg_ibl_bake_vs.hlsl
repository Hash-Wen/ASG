// asg_ibl_bake_vs.hlsl —— IBL 烘焙的顶点阶段：**全屏三角形**（无顶点缓冲、无相机）。
//
// 与 sky_vs.hlsl 同一手法（`SV_VertexID` 生成覆盖全屏的三角形），差别只有两点：
//   - 不带相机：烘焙不需要视图/投影，NDC 直接透传给 PS；
//   - 方向由 PS 按「面索引（cbuffer）+ NDC」重建（见 asg_ibl_bake.hlsli 的
//     `DirectionFromCubeFace`）—— 一条 PSO 复用于 6 个面，只改 cbuffer。
//
// ⚠️ 一条 PSO 打所有面/所有 mip 是刻意的：DG 的 cube RTV 视图按「面 + mip」切片，
//    每次只换渲染目标与 cbuffer，避免为 6×9 个 mip 各建一条 PSO。

struct IblBakeVSOut
{
    float4 pos : SV_Position;
    float2 ndc : TEXCOORD0; // NDC 坐标（y 向上），PS 据此重建方向
};

IblBakeVSOut main(uint vertex_id : SV_VertexID)
{
    // 全屏三角形：id 0/1/2 → uv (0,0)/(2,0)/(0,2) → NDC (-1,-1)/(3,-1)/(-1,3)。
    const float2 uv = float2(float((vertex_id << 1) & 2u), float(vertex_id & 2u));
    const float2 ndc = uv * 2.0 - 1.0;

    IblBakeVSOut o;
    o.pos = float4(ndc, 0.0, 1.0);
    o.ndc = ndc;
    return o;
}
