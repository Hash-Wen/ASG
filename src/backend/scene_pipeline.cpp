// ScenePipeline 实现：统一纹理管线 PSO/SRB/MVP（见 scene_pipeline.h）。

#include "scene_pipeline.h"

#include <pls/io/logger.h>
#include <pls/io/path.h>

#include "shader_contract.h"
#include "shader_loader.h"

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

ScenePipeline::ScenePipeline(Diligent::IRenderDevice* device, const RenderTargetDesc& target_desc,
                             size_t num_srbs) :
    device_(device),
    target_desc_(target_desc),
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
    if (pso_[0] && pso_[1] && mvp_buffer_)
    {
        return true;
    }
    pso_[0].Release();
    pso_[1].Release();
    mvp_buffer_.Release();
    srbs_.clear();

    // GL 兼容变体：从 shaders/record_vs_gl.hlsl 读入（与现代变体分文件——现代端为
    // record.hlsl **单文件双入口**；DG 的 HLSL→GLSL 转换对条件编译的双 main 源不稳定，
    // 故 GL 端保持两文件，切分职责在 PLS 一侧）。
    // v4 F.4：经 load_shader 加载——GL 平台会把 `pls_psinput.hlsli` 重定向为 GL 实现
    // （成员名相同、语义索引保持现状），并做契约校验。
    const ShaderLoadResult vs_loaded = load_shader(pls::Path("record_vs_gl.hlsl"),
                                                   shader_contract::Platform::gl,
                                                   shader_contract::Stage::vertex);
    if (!vs_loaded.ok)
    {
        pls::error("[record] load record_vs_gl.hlsl failed: {}", vs_loaded.error);
        return false;
    }
    const std::string& vs_source = vs_loaded.source;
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

    // 像素着色器：同 VS，从 shaders/record_ps_gl.hlsl 读入。
    const ShaderLoadResult ps_loaded = load_shader(pls::Path("record_ps_gl.hlsl"),
                                                   shader_contract::Platform::gl,
                                                   shader_contract::Stage::pixel);
    if (!ps_loaded.ok)
    {
        pls::error("[record] load record_ps_gl.hlsl failed: {}", ps_loaded.error);
        return false;
    }
    const std::string& ps_source = ps_loaded.source;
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
    // ATTRIB3 = world normal（E.4）；ATTRIB4 = 主色 array slice；ATTRIB5 = 自发光 array slice；
    // ATTRIB6 = 自发光系数（v4 F.2b）；ATTRIB7 = 自定义参数（v4 F.4 收尾验证实例）。
    // AUTO offset 依序得 stride=80、offset=0/12/20/32/44/48/52/64，
    // 与 GeometryCache 的打包（vertex_layout.h 的 k_vertex_stride=80）严格一致。
    // **static**：PSO 模板（pso_template_）会持有指向本数组的指针，出栈后仍须有效。
    static const Diligent::LayoutElement layout_elements[] = {
        Diligent::LayoutElement{0, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{1, 0, 2, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{2, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{3, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{4, 0, 1, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{5, 0, 1, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{6, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{7, 0, 4, Diligent::VT_FLOAT32, Diligent::False},
    };

    // 资源变量：
    //   - SceneAttribs（MVP，DYNAMIC）：每帧 Map DISCARD 更新 buffer 内容后即可，指针
    //     绑定一次（单 SRB）。此前 STATIC 在 VK 与每帧 Map 配合读不到最新内容。
    //   - LightParams（DYNAMIC，E.4）：环境/平行光 + 相机位置 + spec 参数，整帧恒定，
    //     与 MVP 同机制每帧每录制 ctx Map——帧粒度 uniform，GL 安全。
    //   - g_tex（MUTABLE）：单 SRB 内一次性绑 texture array SRV，draw 间零纹理切换
    //     （绕开 DG GL 后端 per-draw 换纹理缺陷，docs/troubleshooting/gl_backend.md §8.3）。
    // **static**：同 layout_elements——被 PSO 模板引用，须在整个 ScenePipeline 生命周期内有效。
    static const Diligent::ShaderResourceVariableDesc variables[] = {
        {Diligent::SHADER_TYPE_VERTEX, shader_contract::k_scene_attribs,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_light_params,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_gl_base_tex_array,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v4 F.2b：自发光贴图 array（单 SRB 内一次性绑定，draw 间零切换）。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_emissive_tex,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
    };

    // 默认线性采样器：immutable，烘焙进 PSO。combined sampler 模式下
    // SamplerOrTextureName 填纹理变量名（"g_tex"），DG 自动关联 HLSL 的
    // SamplerState g_tex_sampler。
    static Diligent::SamplerDesc linear_sampler_desc;
    linear_sampler_desc.MinFilter = Diligent::FILTER_TYPE_LINEAR;
    linear_sampler_desc.MagFilter = Diligent::FILTER_TYPE_LINEAR;
    linear_sampler_desc.MipFilter = Diligent::FILTER_TYPE_LINEAR;
    linear_sampler_desc.AddressU = Diligent::TEXTURE_ADDRESS_CLAMP;
    linear_sampler_desc.AddressV = Diligent::TEXTURE_ADDRESS_CLAMP;
    linear_sampler_desc.AddressW = Diligent::TEXTURE_ADDRESS_CLAMP;
    static const Diligent::ImmutableSamplerDesc immutable_samplers[] = {
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_gl_base_tex_array, linear_sampler_desc},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_emissive_tex, linear_sampler_desc},
    };

    Diligent::GraphicsPipelineStateCreateInfo pso_ci;
    pso_ci.PSODesc.Name = "RecordTraversal PSO";
    pso_ci.PSODesc.ResourceLayout.Variables = variables;
    pso_ci.PSODesc.ResourceLayout.NumVariables =
        sizeof(variables) / sizeof(variables[0]); // 4: SceneAttribs/LightParams/g_tex/g_emissive_tex
    pso_ci.PSODesc.ResourceLayout.ImmutableSamplers = immutable_samplers;
    pso_ci.PSODesc.ResourceLayout.NumImmutableSamplers = 2;
    pso_ci.GraphicsPipeline.NumRenderTargets = 1;
    // RTV/DSV 格式来自渲染目标描述（F.1 起与交换链解耦）：窗口模式 = 交换链 desc 的
    // 颜色/深度格式，离屏模式 = 离屏纹理格式（见 RenderEngine::initialize_offscreen）。
    pso_ci.GraphicsPipeline.RTVFormats[0] = target_desc_.color_format;
    pso_ci.GraphicsPipeline.DSVFormat = target_desc_.depth_format;
    pso_ci.GraphicsPipeline.PrimitiveTopology = Diligent::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    // 剔除与绕序见下方"两份内置 PSO"处统一设置（FrontCounterClockwise 显式设 True）。
    pso_ci.GraphicsPipeline.RasterizerDesc.FrontCounterClockwise = Diligent::True;
    // PLS 用反深度投影（near→1.0, far→0.0，见 transform.h perspective）：DepthFunc 用
    // GREATER（片段深度 > 缓冲深度通过），清除深度用 0.0（最远，见 record()）。
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = Diligent::True;
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = Diligent::True;
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthFunc = Diligent::COMPARISON_FUNC_GREATER;
    pso_ci.GraphicsPipeline.InputLayout =
        Diligent::InputLayoutDesc{layout_elements, sizeof(layout_elements) / sizeof(layout_elements[0])};
    pso_ci.pVS = vs;
    pso_ci.pPS = ps;

    // 内置 PSO：**两份**——索引 0 = 单面（背面剔除）、1 = 双面（不剔除）。剔除是 PSO 状态
    //（`material.double_sided`），不能按 draw 改（GL 后端对同一 PSO 内的 per-draw 变化不重放）。
    // **FrontCounterClockwise 显式设 True**：D3D 默认 False（顺时针为正面）、GL 默认逆时针
    // → 不设则两端"正面"定义相反；依据 glTF 2.0 规范「正面三角形的绕序为逆时针」。
    for (unsigned i = 0; i < 2; ++i)
    {
        const bool two_sided = (i == 1);
        pso_ci.GraphicsPipeline.RasterizerDesc.CullMode =
            two_sided ? Diligent::CULL_MODE_NONE : Diligent::CULL_MODE_BACK;
        Diligent::RefCntAutoPtr<Diligent::IPipelineState> new_pso;
        device_->CreateGraphicsPipelineState(pso_ci, &new_pso);
        if (!new_pso)
        {
            pls::error("[record] CreateGraphicsPipelineState failed");
            return false;
        }
        pso_[i] = std::move(new_pso);
    }
    // 保存内置 VS 与 PSO 模板：T1 材质复用同一套布局/资源变量/immutable sampler，**只替换 PS
    // 与剔除模式**（见 t1_pso_for）。模板内的指针均指向本函数内的 static 数组与静态字符串
    // → 出栈后仍有效。
    vs_shader_ = vs;
    pso_template_ = pso_ci;
    has_pso_template_ = true;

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

Diligent::IPipelineState* ScenePipeline::t1_pso_for(const std::string& shader_file, bool double_sided,
                                                    bool create_if_missing)
{
    if (shader_file.empty())
    {
        return nullptr;
    }
    const auto cache_key = std::make_pair(shader_file, double_sided);
    if (const auto it = t1_psos_.find(cache_key); it != t1_psos_.end())
    {
        return it->second;
    }
    if (rejected_shaders_.count(shader_file) != 0)
    {
        return nullptr; // 已判定不合格：不再重复加载/报错
    }
    if (!create_if_missing)
    {
        return nullptr; // 录制期（worker）只查缓存：缓存写入集中在主线程预热
    }
    if (!has_pso_template_ || !vs_shader_)
    {
        pls::error("[gl] t1_pso_for called before create()");
        return nullptr;
    }

    // T1 轨判据在加载器内（**用户源原文**是否 include ABI 头）。非 T1（T2 a/b）→ 返回 nullptr 并记入
    // rejected（供 user_shader_state 判定），由调用方统一告警"GL 不支持 + 回退内置"。
    const ShaderProgramResult program =
        load_shader_program(pls::Path(shader_file), shader_contract::Platform::gl);
    if (!program.is_t1)
    {
        // GL **显式拒绝** T2 轨（T2 只覆盖现代三端）——必须记入 rejected，否则"被拒"与
        // "从未请求"无法区分（v4 F.4 收尾的 user_shader_state 三态）。告警仍由调用方统一发出。
        rejected_shaders_.insert(shader_file);
        return nullptr;
    }
    if (!program.ok)
    {
        rejected_shaders_.insert(shader_file);
        pls::error("[gl] T1 shader '{}' rejected by contract check: {}", shader_file, program.error);
        return nullptr;
    }

    // PS 源 = 用户源 + PLS 包装入口（GL 变体：把 slice 折进 PlsFragmentIn.pls_slices）。
    Diligent::ShaderCreateInfo ps_ci;
    ps_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
    ps_ci.Desc.Name = shader_file.c_str();
    ps_ci.Desc.ShaderType = Diligent::SHADER_TYPE_PIXEL;
    ps_ci.Desc.UseCombinedTextureSamplers = Diligent::True; // GL 后端要求（与现代端相反）
    ps_ci.Source = program.pixel_source.c_str();
    ps_ci.EntryPoint = program.pixel_entry.c_str();
    Diligent::RefCntAutoPtr<Diligent::IShader> user_ps;
    device_->CreateShader(ps_ci, &user_ps);
    if (!user_ps)
    {
        pls::error("[gl] CreateShader(PS) failed for T1 shader '{}'", shader_file);
        return nullptr;
    }

    // 复用内置 PSO 模板（布局/资源变量/immutable sampler 完全相同），只换 PS 与**剔除模式**。
    Diligent::GraphicsPipelineStateCreateInfo ci = pso_template_;
    ci.pPS = user_ps;
    ci.GraphicsPipeline.RasterizerDesc.CullMode =
        double_sided ? Diligent::CULL_MODE_NONE : Diligent::CULL_MODE_BACK;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> new_pso;
    device_->CreateGraphicsPipelineState(ci, &new_pso);
    if (!new_pso)
    {
        pls::error("[gl] CreateGraphicsPipelineState failed (T1 shader '{}')", shader_file);
        return nullptr;
    }
    auto& stored = t1_psos_[cache_key];
    stored = std::move(new_pso);
    pls::info("[gl] user shader '{}' → T1：契约 ABI（内置 GL VS + PLS 包装 PS）", shader_file);
    return stored;
}

bool ScenePipeline::bind_texture(Diligent::ITextureView* base_srv, Diligent::ITextureView* emissive_srv)
{
    if (base_srv == nullptr || emissive_srv == nullptr || !pso_ || !mvp_buffer_)
    {
        return false;
    }

    // 重建全部 SRB（texture array 层序/资源可能已变）。每路径（单线程 + 各 worker）
    // 独立绑定同一组 array SRV 与 MVP buffer——变量状态互不共享，worker 并行录制安全。
    srbs_.clear();
    for (size_t i = 0; i < num_srbs_; ++i)
    {
        Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> new_srb;
        pso_[0]->CreateShaderResourceBinding(&new_srb, true);
        if (!new_srb)
        {
            return false;
        }
        Diligent::IShaderResourceVariable* mvp_var =
            new_srb->GetVariableByName(Diligent::SHADER_TYPE_VERTEX, shader_contract::k_scene_attribs);
        Diligent::IShaderResourceVariable* light_var =
            new_srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_light_params);
        Diligent::IShaderResourceVariable* tex_v =
            new_srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_gl_base_tex_array);
        Diligent::IShaderResourceVariable* emissive_v =
            new_srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_emissive_tex);
        if (mvp_var == nullptr || light_var == nullptr || tex_v == nullptr || emissive_v == nullptr)
        {
            return false;
        }
        mvp_var->Set(mvp_buffer_);
        light_var->Set(light_buffer_);
        tex_v->Set(base_srv);
        emissive_v->Set(emissive_srv);
        srbs_.push_back(std::move(new_srb));
    }
    return true;
}

} // namespace backend
} // namespace pls
