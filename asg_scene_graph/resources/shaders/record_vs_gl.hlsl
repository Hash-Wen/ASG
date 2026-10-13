// record_vs_gl.hlsl —— GL 兼容变体顶点着色器（v4 F.2 分叉的「第二实现」，仅 DG GL 后端使用）。
//
// 与 record_vs.hlsl（现代变体）语义相同、送达方式不同：DG GL 后端不按 draw 重放任何
// per-draw 变化（换 SRB/纹理、per-draw uniform、inline constants 均失效，见
// docs/troubleshooting/gl_backend.md §8.3/§8.5），故 world 矩阵 / 法线矩阵 / 材质主色 /
// slice / 自发光系数全部由 CPU 折进顶点属性（GlCompatPath + GeometryCache）。
//
// v4 F.4：VS→PS 接口结构体改由 asg 提供的 include 给出——`asg_psinput.hlsli` 在 GL 平台
// 展开为 `asg_psinput_gl.hlsli`（成员名相同、语义索引保持 GL 既有分配），
// 因此用户侧只需依赖成员名（契约文档 §4.3）。
//
// 加载方：backend::ScenePipeline（经 asg io 读文本 + shader_loader 展开 include）。
// MVP 乘法约定：CPU 侧 mat4 为列主序，shader 用「矩阵 × 列向量」mul(g_mvp, pos)。

#include "asg_psinput.hlsli"

cbuffer SceneAttribs
{
    float4x4 g_mvp;
};

struct VSInput
{
    float3 pos            : ATTRIB0;
    float2 uv             : ATTRIB1;
    float3 color          : ATTRIB2;
    float3 normal         : ATTRIB3; // 法线（world，未归一化也可，PS normalize）
    float  slice          : ATTRIB4; // 主色 texture array slice index
    float  emissive_slice : ATTRIB5; // 自发光 texture array slice index（v4 F.2b）
    float3 emissive       : ATTRIB6; // 自发光系数（v4 F.2b；逐几何常量折入）
    float4 params         : ATTRIB7; // 自定义参数（v4 F.4 收尾验证实例；逐几何常量折入）
    float2 mr             : ATTRIB8; // PBR metallic/roughness（v5 G2；逐几何常量折入）
    float  mr_slice       : ATTRIB9; // MR 贴图 texture array slice index（v5 G2 收尾）
    float3 alpha_params   : ATTRIB10; // 半透明参数（v6 批次 1：x = 有效 alpha cutoff，y = 主色系数 a，
                                  // z = BLEND 开关 ⇒ PS 据此输出真 alpha）
    float2 occlusion      : ATTRIB11; // 遮蔽（v6 批次 3 步 1：x = occlusion array slice，y = 遮蔽强度；
                                  // 两值合并为一个 float2 属性，见 vertex_layout.h）
    float2 normal_params  : ATTRIB12; // 法线（v6 批次 3 步 2：x = normal array slice，y = **有效**
                                  // 法线强度（无贴图 ⇒ 0）；同款两值合并，见 vertex_layout.h）
};

AsgPSInput main(in VSInput vs_input)
{
    AsgPSInput ps_output;
    ps_output.pos            = mul(g_mvp, float4(vs_input.pos, 1.0));
    ps_output.uv             = vs_input.uv;
    ps_output.color          = vs_input.color;
    ps_output.normal         = vs_input.normal;
    ps_output.world          = vs_input.pos;
    ps_output.slice          = vs_input.slice;
    ps_output.emissive_slice = vs_input.emissive_slice;
    ps_output.emissive       = vs_input.emissive;
    ps_output.params         = vs_input.params;
    ps_output.mr             = vs_input.mr;
    ps_output.mr_slice       = vs_input.mr_slice;
    ps_output.alpha_params   = vs_input.alpha_params;
    ps_output.occlusion      = vs_input.occlusion;
    ps_output.normal_params  = vs_input.normal_params;
    return ps_output;
}
