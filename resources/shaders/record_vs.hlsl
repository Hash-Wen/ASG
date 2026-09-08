// hot
// record_vs.hlsl —— 顶点着色器（MVP 变换 + 透传 UV/颜色/slice）。
// 加载方：backend::ScenePipeline（经 pls io 读文本，勿让 DG 窄文件系统自读）。
// 注：参数名避免用 input/output（DG HLSL→GLSL 转译保留原名，而二者是 GLSL 保留字）。
// MVP 乘法约定：CPU 侧 mat4 为列主序，shader 用「矩阵 × 列向量」mul(g_mvp, pos)。
cbuffer SceneAttribs
{
    float4x4 g_mvp;
};

struct VSInput
{
    float3 pos   : ATTRIB0;
    float2 uv    : ATTRIB1;
    float3 color : ATTRIB2;
    float  slice : ATTRIB3; // texture array slice index
};

struct PSInput
{
    float4 pos   : SV_Position;
    float2 uv    : TEXCOORD0;
    float3 color : COLOR0;
    float  slice : TEXCOORD1;
};

void main(in VSInput vs_input, out PSInput ps_output)
{
    ps_output.pos   = mul(g_mvp, float4(vs_input.pos, 1.0));
    ps_output.uv    = vs_input.uv;
    ps_output.color = vs_input.color;
    ps_output.slice = vs_input.slice;
}
