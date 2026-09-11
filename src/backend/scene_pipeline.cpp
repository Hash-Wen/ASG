// ScenePipeline 实现：统一纹理管线 PSO/SRB/MVP（见 scene_pipeline.h）。

#include "scene_pipeline.h"

#include <pls/io/file_system.h>
#include <pls/io/logger.h>
#include <pls/io/path.h>

#include <algorithm>
#include <cstdio>
#include <string>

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

// 顶点/像素着色器源码已外置到 resources/shaders/*.hlsl（roadmap E.2）。运行期**经
// pls io 读文本**再交给 CreateShader（宽字符 fopen，中文路径安全；勿让 DG 按其窄
// 文件系统自读，否则不进本项目的路径搜索规则且不吃中文路径）。
// 文件解析顺序（资源位置解耦——搬目录/拆工程只改搜索列表，不惊动代码）：
//   1) 环境变量 PLS_SHADER_PATH/shaders/<file>（显式覆盖）
//   2) exe 同目录 shaders/<file>（examples POST_BUILD copy_directory 产物）
//   3) 当前工作目录 shaders/<file>
pls::Path resolve_shader_file(const pls::Path& file_name)
{
    if (const auto base = pls::env("PLS_SHADER_PATH"); !base.empty())
    {
        const pls::Path p = pls::Path(base) / "shaders" / file_name;
        if (pls::file_exists(p))
        {
            return p;
        }
    }
    if (!pls::executable_file_path().empty())
    {
        const pls::Path p = pls::file_path(pls::executable_file_path()) / "shaders" / file_name;
        if (pls::file_exists(p))
        {
            return p;
        }
    }
    return pls::Path("shaders") / file_name;
}

// 读取 shader 文件全文（UTF-8 字节原样返回）。失败返回空串。
std::string load_shader_text(const pls::Path& file_name)
{
    const pls::Path full = resolve_shader_file(file_name);
    FILE* f = pls::fopen(full, "rb");
    if (f == nullptr)
    {
        return {};
    }
    std::string text;
    if (std::fseek(f, 0, SEEK_END) == 0)
    {
        const long size = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (size > 0)
        {
            text.resize(static_cast<size_t>(size));
            const size_t got = std::fread(text.data(), 1, static_cast<size_t>(size), f);
            text.resize(got);
        }
    }
    std::fclose(f);
    return text;
}

} // namespace

ScenePipeline::ScenePipeline(Diligent::IRenderDevice* device, Diligent::ISwapChain* swap_chain,
                             size_t num_srbs) :
    device_(device),
    swap_chain_(swap_chain),
    num_srbs_(std::max<size_t>(num_srbs, 1))
{
    srbs_.reserve(num_srbs_);
}

ScenePipeline::~ScenePipeline() = default;

Diligent::IShaderResourceBinding* ScenePipeline::srb(size_t index) const noexcept
{
    return (index < srbs_.size()) ? srbs_[index] : nullptr;
}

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
    srbs_.clear();

    // 全后端统一单一 HLSL 源，运行期从 shaders/record_vs.hlsl 读入（E.2 外置；DG 负责
    // 转译 GL→GLSL。读取经 pls io——宽字符 fopen 中文路径安全、路径解析见 load_shader_text）。
    const std::string vs_source = load_shader_text(pls::Path("record_vs.hlsl"));
    if (vs_source.empty())
    {
        pls::error("[record] load shaders/record_vs.hlsl failed "
                   "(check cwd / exe dir / PLS_SHADER_PATH)");
        return false;
    }
    Diligent::ShaderCreateInfo vs_ci;
    vs_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
    vs_ci.Desc.Name = "RecordTraversal VS";
    vs_ci.Desc.ShaderType = Diligent::SHADER_TYPE_VERTEX;
    vs_ci.Desc.UseCombinedTextureSamplers = Diligent::True; // combined sampler（GL 后端要求）
    vs_ci.Source = vs_source.c_str();
    vs_ci.EntryPoint = "main";
    Diligent::RefCntAutoPtr<Diligent::IShader> vs;
    device_->CreateShader(vs_ci, &vs);
    if (!vs)
    {
        pls::error("[record] CreateShader(VS) failed");
        return false;
    }

    // 像素着色器：同 VS，从 shaders/record_ps.hlsl 读入。
    const std::string ps_source = load_shader_text(pls::Path("record_ps.hlsl"));
    if (ps_source.empty())
    {
        pls::error("[record] load shaders/record_ps.hlsl failed "
                   "(check cwd / exe dir / PLS_SHADER_PATH)");
        return false;
    }
    Diligent::ShaderCreateInfo ps_ci;
    ps_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
    ps_ci.Desc.Name = "RecordTraversal PS";
    ps_ci.Desc.ShaderType = Diligent::SHADER_TYPE_PIXEL;
    ps_ci.Desc.UseCombinedTextureSamplers = Diligent::True;
    ps_ci.Source = ps_source.c_str();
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
    // （pos+uv+color+normal+slice，无 padding，见 vertex_layout.h），AUTO 自动得
    // stride=48、offset=0/12/20/32/44，与 GeometryCache 打包一致。
    // ATTRIB3 = world normal（E.4）；ATTRIB4 = texture array slice。
    const Diligent::LayoutElement layout_elements[] = {
        Diligent::LayoutElement{0, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{1, 0, 2, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{2, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{3, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{4, 0, 1, Diligent::VT_FLOAT32, Diligent::False},
    };

    // 资源变量：
    //   - SceneAttribs（MVP，DYNAMIC）：每帧 Map DISCARD 更新 buffer 内容后即可，指针
    //     绑定一次（单 SRB）。此前 STATIC 在 VK 与每帧 Map 配合读不到最新内容。
    //   - LightParams（DYNAMIC，E.4）：环境/平行光 + 相机位置 + spec 参数，整帧恒定，
    //     与 MVP 同机制每帧每录制 ctx Map——帧粒度 uniform，GL 安全。
    //   - g_tex（MUTABLE）：单 SRB 内一次性绑 texture array SRV，draw 间零纹理切换
    //     （绕开 DG GL 后端 per-draw 换纹理缺陷，docs/troubleshooting/gl_backend.md §8.3）。
    const Diligent::ShaderResourceVariableDesc variables[] = {
        {Diligent::SHADER_TYPE_VERTEX, "SceneAttribs", Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
        {Diligent::SHADER_TYPE_PIXEL, "LightParams", Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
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
    pso_ci.PSODesc.ResourceLayout.NumVariables =
        sizeof(variables) / sizeof(variables[0]); // 3: SceneAttribs/LightParams/g_tex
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

    // E.4 灯光参数 uniform（cbuffer LightParams，20 floats = 80B；对齐 record_ps.hlsl
    // 的 LightParams 声明，不得漂移）。与 MVP 同 DYNAMIC + 每帧 Map DISCARD。
    Diligent::BufferDesc light_bd;
    light_bd.Name = "LightParams";
    light_bd.Size = 20 * sizeof(float);
    light_bd.Usage = Diligent::USAGE_DYNAMIC;
    light_bd.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
    light_bd.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;
    device_->CreateBuffer(light_bd, nullptr, &light_buffer_);
    if (!light_buffer_)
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

    // 重建全部 SRB（texture array 层序/资源可能已变）。每路径（单线程 + 各 worker）
    // 独立绑定同一 array SRV 与 MVP buffer——变量状态互不共享，worker 并行录制安全。
    srbs_.clear();
    for (size_t i = 0; i < num_srbs_; ++i)
    {
        Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> new_srb;
        pso_->CreateShaderResourceBinding(&new_srb, true);
        if (!new_srb)
        {
            return false;
        }
        Diligent::IShaderResourceVariable* mvp_var =
            new_srb->GetVariableByName(Diligent::SHADER_TYPE_VERTEX, "SceneAttribs");
        Diligent::IShaderResourceVariable* light_var =
            new_srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, "LightParams");
        Diligent::IShaderResourceVariable* tex_v =
            new_srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, "g_tex");
        if (mvp_var == nullptr || light_var == nullptr || tex_v == nullptr)
        {
            return false;
        }
        mvp_var->Set(mvp_buffer_);
        light_var->Set(light_buffer_);
        tex_v->Set(array_srv);
        srbs_.push_back(std::move(new_srb));
    }
    return true;
}

} // namespace backend
} // namespace pls
