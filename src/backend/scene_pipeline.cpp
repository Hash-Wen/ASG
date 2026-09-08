// ScenePipeline 实现：统一纹理管线 PSO/SRB/MVP（见 scene_pipeline.h）。

#include "scene_pipeline.h"

#include <pls/io/logger.h>

#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/InputLayout.h"
#include "Graphics/GraphicsEngine/interface/PipelineState.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/Shader.h"
#include "Graphics/GraphicsEngine/interface/ShaderResourceBinding.h"
#include "Graphics/GraphicsEngine/interface/SwapChain.h"
#include "Graphics/GraphicsEngine/interface/TextureView.h"

namespace pls
{
namespace backend
{
namespace
{

// 顶点着色器：MVP 变换 + 透传 UV/颜色。顶点属性语义用 Diligent 约定的 ATTRIB0/1/2，
// 与 InputLayout 的 InputIndex 一一对应（position/uv/color）。
// 注：参数名避免用 input/output——Diligent HLSL→GLSL 转换会保留原名，而二者是 GLSL
// 保留字（reserved for future use），GLSLang 编译会报语法错误。
// MVP 乘法约定：CPU 侧 mat4 为列主序，shader 用「矩阵 × 列向量」mul(g_mvp, pos)。
const char* k_vertex_shader_source = R"(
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
)";

// 像素着色器：从 texture array 按 slice 采样纹理并乘顶点颜色（无纹理几何经全白
// slice 兜底，等价于纯色输出）。Texture2DArray 的采样坐标是 float3(uv, slice)。
const char* k_pixel_shader_source = R"(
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
)";

} // namespace

ScenePipeline::ScenePipeline(Diligent::IRenderDevice* device, Diligent::ISwapChain* swap_chain) :
    device_(device),
    swap_chain_(swap_chain)
{
}

ScenePipeline::~ScenePipeline() = default;

bool ScenePipeline::create()
{
    // 幂等保护：仅当所有关键资源都创建成功才直接返回。若中途失败（pso 已建但
    // mvp_buffer 缺失），必须释放全部资源重试，否则幂等保护会因 pso 非空直接
    // return，导致 draw 用空指针崩溃或无法绘制。
    if (pso_ && mvp_buffer_)
    {
        return true;
    }
    pso_.Release();
    mvp_buffer_.Release();
    srb_.Release();

    // 全后端统一单一 HLSL 源（DG 负责转译：GL→GLSL 已实测正常；收敛注记与历史
    // GLSL 双源问题见 docs/gl_mvp_ubo_bug_log.md §8.4）。
    Diligent::ShaderCreateInfo vs_ci;
    vs_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
    vs_ci.Desc.Name = "RecordTraversal VS";
    vs_ci.Desc.ShaderType = Diligent::SHADER_TYPE_VERTEX;
    vs_ci.Desc.UseCombinedTextureSamplers = Diligent::True; // combined sampler（GL 后端要求）
    vs_ci.Source = k_vertex_shader_source;
    vs_ci.EntryPoint = "main";
    Diligent::RefCntAutoPtr<Diligent::IShader> vs;
    device_->CreateShader(vs_ci, &vs);
    if (!vs)
    {
        pls::error("[record] CreateShader(VS) failed");
        return false;
    }

    Diligent::ShaderCreateInfo ps_ci;
    ps_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
    ps_ci.Desc.Name = "RecordTraversal PS";
    ps_ci.Desc.ShaderType = Diligent::SHADER_TYPE_PIXEL;
    ps_ci.Desc.UseCombinedTextureSamplers = Diligent::True;
    ps_ci.Source = k_pixel_shader_source;
    ps_ci.EntryPoint = "main";
    Diligent::RefCntAutoPtr<Diligent::IShader> ps;
    device_->CreateShader(ps_ci, &ps);
    if (!ps)
    {
        pls::error("[record] CreateShader(PS) failed");
        return false;
    }

    // interleaved 输入布局：单 vertex buffer（BufferSlot=0）+ DG AUTO offset/stride。
    // 完全对齐 DG 官方 Tutorial03 写法（LayoutElement 只给前 5 参，offset/stride 用
    // LAYOUT_ELEMENT_AUTO_*，由 DG 按紧凑交错布局自动计算）。打包数据严格紧凑
    // （pos+uv+color+slice，无 padding，见 vertex_layout.h），AUTO 自动得 stride=36、
    // offset=0/12/20/32，与 GeometryCache 打包一致。ATTRIB3 = texture array slice。
    const Diligent::LayoutElement layout_elements[] = {
        Diligent::LayoutElement{0, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{1, 0, 2, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{2, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{3, 0, 1, Diligent::VT_FLOAT32, Diligent::False},
    };

    // 资源变量：
    //   - SceneAttribs（MVP，DYNAMIC）：每帧 Map DISCARD 更新 buffer 内容后即可，指针
    //     绑定一次（单 SRB）。此前 STATIC 在 VK 与每帧 Map 配合读不到最新内容。
    //   - g_tex（MUTABLE）：单 SRB 内一次性绑 texture array SRV，draw 间零纹理切换
    //     （绕开 DG GL 后端 per-draw 换纹理缺陷，docs/gl_mvp_ubo_bug_log.md §8.3）。
    const Diligent::ShaderResourceVariableDesc variables[] = {
        {Diligent::SHADER_TYPE_VERTEX, "SceneAttribs", Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
        {Diligent::SHADER_TYPE_PIXEL, "g_tex", Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
    };

    // 默认线性采样器：immutable，烘焙进 PSO。combined sampler 模式下
    // SamplerOrTextureName 填纹理变量名（"g_tex"），DG 自动关联 HLSL 的
    // SamplerState g_tex_sampler。
    Diligent::SamplerDesc linear_sampler_desc;
    linear_sampler_desc.MinFilter = Diligent::FILTER_TYPE_LINEAR;
    linear_sampler_desc.MagFilter = Diligent::FILTER_TYPE_LINEAR;
    linear_sampler_desc.MipFilter = Diligent::FILTER_TYPE_LINEAR;
    linear_sampler_desc.AddressU = Diligent::TEXTURE_ADDRESS_CLAMP;
    linear_sampler_desc.AddressV = Diligent::TEXTURE_ADDRESS_CLAMP;
    linear_sampler_desc.AddressW = Diligent::TEXTURE_ADDRESS_CLAMP;
    const Diligent::ImmutableSamplerDesc immutable_samplers[] = {
        {Diligent::SHADER_TYPE_PIXEL, "g_tex", linear_sampler_desc},
    };

    Diligent::GraphicsPipelineStateCreateInfo pso_ci;
    pso_ci.PSODesc.Name = "RecordTraversal PSO";
    pso_ci.PSODesc.ResourceLayout.Variables = variables;
    pso_ci.PSODesc.ResourceLayout.NumVariables = 2;
    pso_ci.PSODesc.ResourceLayout.ImmutableSamplers = immutable_samplers;
    pso_ci.PSODesc.ResourceLayout.NumImmutableSamplers = 1;
    pso_ci.GraphicsPipeline.NumRenderTargets = 1;
    pso_ci.GraphicsPipeline.RTVFormats[0] = swap_chain_->GetDesc().ColorBufferFormat;
    pso_ci.GraphicsPipeline.DSVFormat = swap_chain_->GetDesc().DepthBufferFormat;
    pso_ci.GraphicsPipeline.PrimitiveTopology = Diligent::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pso_ci.GraphicsPipeline.RasterizerDesc.CullMode = Diligent::CULL_MODE_NONE;
    // PLS 用反深度投影（near→1.0, far→0.0，见 transform.h perspective）：DepthFunc 用
    // GREATER（片段深度 > 缓冲深度通过），清除深度用 0.0（最远，见 record()）。
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = Diligent::True;
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = Diligent::True;
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthFunc = Diligent::COMPARISON_FUNC_GREATER;
    pso_ci.GraphicsPipeline.InputLayout =
        Diligent::InputLayoutDesc{layout_elements, sizeof(layout_elements) / sizeof(layout_elements[0])};
    pso_ci.pVS = vs;
    pso_ci.pPS = ps;

    Diligent::RefCntAutoPtr<Diligent::IPipelineState> new_pso;
    device_->CreateGraphicsPipelineState(pso_ci, &new_pso);
    if (!new_pso)
    {
        pls::error("[record] CreateGraphicsPipelineState failed");
        return false;
    }
    pso_ = std::move(new_pso);

    // MVP uniform 缓冲（16 个 float = 64 字节，每帧 Map DISCARD 更新）。
    Diligent::BufferDesc mvp_bd;
    mvp_bd.Name = "MVP";
    mvp_bd.Size = 16 * sizeof(float);
    mvp_bd.Usage = Diligent::USAGE_DYNAMIC;
    mvp_bd.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
    mvp_bd.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;
    device_->CreateBuffer(mvp_bd, nullptr, &mvp_buffer_);
    if (!mvp_buffer_)
    {
        return false;
    }
    return true;
}

bool ScenePipeline::bind_texture(Diligent::ITextureView* array_srv)
{
    if (array_srv == nullptr || !pso_ || !mvp_buffer_)
    {
        return false;
    }
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> new_srb;
    pso_->CreateShaderResourceBinding(&new_srb, true);
    if (!new_srb)
    {
        return false;
    }
    Diligent::IShaderResourceVariable* mvp_var =
        new_srb->GetVariableByName(Diligent::SHADER_TYPE_VERTEX, "SceneAttribs");
    Diligent::IShaderResourceVariable* tex_v =
        new_srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, "g_tex");
    if (mvp_var == nullptr || tex_v == nullptr)
    {
        return false;
    }
    mvp_var->Set(mvp_buffer_);
    tex_v->Set(array_srv);
    srb_ = std::move(new_srb);
    return true;
}

} // namespace backend
} // namespace pls
