#include "shadow_map.h"

// 不用 MapHelper：直接 `context->MapBuffer`（少一个头依赖）。
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/Shader.h"

#include <cstring>

namespace asg
{
namespace backend
{

namespace
{

using namespace Diligent;

// 顶点步长与属性位置必须与主路径一致（`vertex_layout.h`：位置在 ATTRIB0、stride 52）。
constexpr Uint32 k_vertex_stride = 52;

// ⚠️ 三条经验（都是 `shadow_probe` 里实测踩出来的）：
//   1. `SourceLanguage` 必须显式 HLSL（否则 DG 按 GLSL 解析 ⇒ `syntax error`）；
//   2. HLSL 保持一致的最简形态（无输入结构体、直接返回 `SV_Position`）；
//   3. depth-only ⇒ `NumRenderTargets = 0`，PS 输出被丢弃但仍需存在。
const char* k_shadow_vs = R"(
cbuffer ShadowParams
{
    float4x4 g_light_vp;
    float    g_depth_bias;
    float    g_normal_bias;
    float2   g_pad;
};
float4 main(float3 pos : ATTRIB0) : SV_Position
{
    return mul(g_light_vp, float4(pos, 1.0));
}
)";

const char* k_shadow_ps = R"(
float4 main() : SV_Target
{
    return float4(0.0, 0.0, 0.0, 0.0); // 无颜色靶 ⇒ 丢弃
}
)";

RefCntAutoPtr<IShader> make_shader(IRenderDevice* device, const char* source, SHADER_TYPE type)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Desc.ShaderType = type;
    ci.Desc.Name = (type == SHADER_TYPE_VERTEX) ? "shadow depth VS" : "shadow depth PS";
    ci.Desc.UseCombinedTextureSamplers = device->GetDeviceInfo().IsGLDevice() ? True : False;
    ci.Source = source;
    ci.EntryPoint = "main";
    RefCntAutoPtr<IShader> shader;
    device->CreateShader(ci, &shader);
    return shader;
}

} // namespace

bool ShadowMap::initialize(IRenderDevice* device, std::uint32_t size)
{
    if (device == nullptr || size == 0u)
    {
        return false; // 关闭档：不建任何资源（零扰动）
    }
    size_ = size;

    TextureDesc td;
    td.Name = "asg.shadow.map";
    td.Type = RESOURCE_DIM_TEX_2D;
    td.Width = size;
    td.Height = size;
    td.MipLevels = 1;
    td.Format = TEX_FORMAT_D32_FLOAT;
    // 可采样：主 pass 要把它当 SRV 读（四端可用性见 shadow_probe P1）。
    td.BindFlags = BIND_DEPTH_STENCIL | BIND_SHADER_RESOURCE;
    device->CreateTexture(td, nullptr, &texture_);
    if (texture_ == nullptr)
    {
        size_ = 0;
        return false;
    }
    dsv_ = texture_->GetDefaultView(TEXTURE_VIEW_DEPTH_STENCIL);
    srv_ = texture_->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);

    BufferDesc bd;
    bd.Name = "asg.shadow.params";
    bd.Size = sizeof(ShadowParams);
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    device->CreateBuffer(bd, nullptr, &params_);

    auto vs = make_shader(device, k_shadow_vs, SHADER_TYPE_VERTEX);
    auto ps = make_shader(device, k_shadow_ps, SHADER_TYPE_PIXEL);
    if (vs == nullptr || ps == nullptr || params_ == nullptr)
    {
        return false;
    }

    GraphicsPipelineStateCreateInfo ci;
    ci.PSODesc.Name = "asg.shadow.depth-only PSO";
    ci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
    ci.pVS = vs;
    ci.pPS = ps;
    ci.GraphicsPipeline.NumRenderTargets = 0; // 关键：没有颜色靶
    ci.GraphicsPipeline.DSVFormat = TEX_FORMAT_D32_FLOAT;
    ci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = True;
    ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = True;
    ci.GraphicsPipeline.DepthStencilDesc.DepthFunc = COMPARISON_FUNC_LESS;
    ci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_BACK;

    LayoutElement layout[] = {{0, 0, 3, VT_FLOAT32, False}}; // ATTRIB0 = float3 位置
    ci.GraphicsPipeline.InputLayout.LayoutElements = layout;
    ci.GraphicsPipeline.InputLayout.NumElements = _countof(layout);

    device->CreateGraphicsPipelineState(ci, &pso_);
    if (pso_ == nullptr)
    {
        return false;
    }
    pso_->CreateShaderResourceBinding(&srb_, true);
    if (srb_ != nullptr)
    {
        if (auto* var = srb_->GetVariableByName(SHADER_TYPE_VERTEX, "ShadowParams"))
        {
            var->Set(params_);
        }
    }
    return valid();
}

void ShadowMap::update_params(IDeviceContext* context, const ShadowParams& params)
{
    if (context == nullptr || params_ == nullptr)
    {
        return;
    }
    void* mapped = nullptr;
    context->MapBuffer(params_, MAP_WRITE, MAP_FLAG_DISCARD, mapped);
    if (mapped != nullptr)
    {
        std::memcpy(mapped, &params, sizeof(params));
        context->UnmapBuffer(params_, MAP_WRITE);
    }
}

} // namespace backend
} // namespace asg
