// record_ps.hlsl —— 像素着色器（从 texture array 按 slice 采样 × 顶点颜色）。
// 无纹理几何经全白 slice 兜底，等价于纯色输出。Texture2DArray 采样坐标为 float3(uv, slice)。
Texture2DArray g_tex;
SamplerState   g_tex_sampler;

struct PSInput
{
    float4 pos   : SV_Position;
    float2 uv    : TEXCOORD0;
    float3 color : COLOR0;
    float  slice : TEXCOORD1;
};

void main(in PSInput ps_input, out float4 out_color : SV_Target)
{
    out_color = g_tex.Sample(g_tex_sampler, float3(ps_input.uv, ps_input.slice)) * float4(ps_input.color, 1.0);
}
