// ---------------------------------------------------------------------------
// DG 资源数组 / descriptor indexing 支持度实测探针
//
// 为什么存在：`docs/reference/shader_contract.md` §13.4 把"先实测 Diligent 的
// descriptor indexing / 资源数组支持度"定为将来任何「很多纹理」路线的**唯一入口**
//（`roadmap_v4.md` §3 MD2「bindless 后置（DG 支持度再评估）」，`decisions.md` D82）。
// 在事实到手之前，所有「额外纹理」方案都只是猜测。
//
// 与 gl_minimal 同分类：独立于 asg backend、直链 DG 四后端，属"后端能力排障/验证"工具。
//
// 它测什么（5 个量级，每个都做**像素级正确性断言**，而不是"没崩就算过"）：
//   L0   单纹理（非数组）                   —— 对照项。它失败 = 探针自身故障，其余结果不可信。
//   L1   定长数组 `Texture2D g_tex[4]` + **均匀索引**（来自 cbuffer）
//   L2   定长数组 + **逐像素索引**（非均匀，但**不加** NonUniformResourceIndex）
//   L2n  定长数组 + 逐像素索引 + `NonUniformResourceIndex`（**真 descriptor indexing 语义**）
//   L3   **运行时尺寸数组** `Texture2D g_tex[]`（`PIPELINE_RESOURCE_FLAG_RUNTIME_ARRAY`
//        + `SHADER_COMPILE_FLAG_ENABLE_UNBOUNDED_ARRAYS` + 必须走 PipelineResourceSignature 路径）
//
// 判定方式：4 张 1×1 纯色纹理（红/绿/蓝/黄）绑成数组 → 全屏三角形采样 → 离屏
// RGBA8_UNORM 渲染 → 回读 → 断言采样点颜色 = 期望的那个数组元素。
// 用 UNORM（非 sRGB）保证**逐字节精确**，避免 gamma 干扰判定。
//
// 用法：
//   dg_array_probe -m d3d11|d3d12|gl|vk [--runtime-arrays] [--expect L0=ok,L1=ok,...]
//   --runtime-arrays : 显式请求 ShaderResourceRuntimeArrays（**仅 VK 需要**：DG 的 VK 工厂
//                      只在 EnabeldFeatures 里看到该特性时才启用 VK_EXT_descriptor_indexing）
//   --expect        : 断言实测结果（ok|fail）。任一不符 → 退出码 2。用于把它固化成回归用例。
//
// 退出码：0 = L0 通过且 --expect 全符；1 = L0 失败（探针自身故障）；2 = --expect 不符。
// ---------------------------------------------------------------------------

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// GLFW：仅 OpenGL 后端需要原生窗口（DG 的 GL 后端无"无窗口建设备"API）。
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

// Diligent：内部私有引用（本工具直接测 DG，不走 asg 封装）
#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/PipelineResourceSignature.h"
#include "Graphics/GraphicsEngine/interface/PipelineState.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/Sampler.h"
#include "Graphics/GraphicsEngine/interface/Shader.h"
#include "Graphics/GraphicsEngine/interface/Texture.h"
#include "Graphics/GraphicsEngine/interface/TextureView.h"
#include "Graphics/GraphicsEngineD3D11/interface/EngineFactoryD3D11.h"
#include "Graphics/GraphicsEngineD3D12/interface/EngineFactoryD3D12.h"
#include "Graphics/GraphicsEngineOpenGL/interface/EngineFactoryOpenGL.h"
#include "Graphics/GraphicsEngineVulkan/interface/EngineFactoryVk.h"
#include "Graphics/GraphicsTools/interface/MapHelper.hpp"
#include "Platforms/interface/NativeWindow.h"

namespace
{
using namespace Diligent;

//--------------------------------------------------------------------------
// 渲染目标尺寸与采样点：4 条竖带（每条 32 px），在带中心取样，避免边界插值。
//--------------------------------------------------------------------------
constexpr Uint32 k_width = 128;
constexpr Uint32 k_height = 64;
constexpr Uint32 k_sample_x[4] = {16, 48, 80, 112};
constexpr Uint32 k_sample_y = 32;

// 4 张 1×1 纹理的颜色（与数组下标一一对应）
constexpr uint8_t k_tex_color[4][4] = {
    {255, 0, 0, 255},   // [0] 红
    {0, 255, 0, 255},   // [1] 绿
    {0, 0, 255, 255},   // [2] 蓝
    {255, 255, 0, 255}, // [3] 黄
};

enum class Backend
{
    D3D11,
    D3D12,
    OpenGL,
    Vulkan,
};

const char* backend_name(Backend backend)
{
    switch (backend)
    {
        case Backend::D3D11: return "D3D11";
        case Backend::D3D12: return "D3D12";
        case Backend::OpenGL: return "OpenGL";
        case Backend::Vulkan: return "Vulkan";
    }
    return "Unknown";
}

//--------------------------------------------------------------------------
// 着色器源码
//--------------------------------------------------------------------------

// 全屏三角形：无顶点缓冲、无 MVP，uv 覆盖 [0,1]²（对照 Tutorial01 的 SV_VertexID 用法）。
const char* k_vs_source = R"(
struct PSInput
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

void main(in uint vid : SV_VertexID, out PSInput o)
{
    const float2 p = float2((vid << 1) & 2, vid & 2);
    o.uv  = p;
    o.pos = float4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

// PS 公共前后缀（拼装用；HLSL 源码在运行时编译）。
const char* k_ps_head = R"(
struct PSInput
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

struct PSOutput
{
    float4 color : SV_Target;
};
)";

// L0：单纹理（非数组）——对照项
const char* k_ps_l0 = R"(
Texture2D    g_tex;
SamplerState g_tex_sampler;
)";

const char* k_ps_l0_body = R"(
void main(in PSInput i, out PSOutput o)
{
    o.color = g_tex.Sample(g_tex_sampler, float2(0.5, 0.5));
}
)";

// L1：定长数组 + 均匀索引（cbuffer）
const char* k_ps_l1 = R"(
Texture2D    g_tex[4];
SamplerState g_tex_sampler;

cbuffer Params
{
    uint g_index;
};
)";

const char* k_ps_l1_body = R"(
void main(in PSInput i, out PSOutput o)
{
    o.color = g_tex[g_index].Sample(g_tex_sampler, float2(0.5, 0.5));
}
)";

// L2 / L2n / L3 的逐像素索引取值：uv.x ∈ [0,1) → {0,1,2,3}
const char* k_ps_band_index = R"(
uint band_index(float2 uv)
{
    return min((uint)(uv.x * 4.0), 3u);
}
)";

// L2：定长数组 + 逐像素索引（**不加** NonUniformResourceIndex）
const char* k_ps_l2 = R"(
Texture2D    g_tex[4];
SamplerState g_tex_sampler;
)";

const char* k_ps_l2_body = R"(
void main(in PSInput i, out PSOutput o)
{
    o.color = g_tex[band_index(i.uv)].Sample(g_tex_sampler, float2(0.5, 0.5));
}
)";

// L2n：定长数组 + 逐像素索引 + NonUniformResourceIndex（真 descriptor indexing 语义；需 SM 5.1）
const char* k_ps_l2n_body = R"(
void main(in PSInput i, out PSOutput o)
{
    const uint idx = NonUniformResourceIndex(band_index(i.uv));
    o.color = g_tex[idx].Sample(g_tex_sampler, float2(0.5, 0.5));
}
)";

// L3：运行时尺寸数组（无界）
const char* k_ps_l3 = R"(
Texture2D    g_tex[];
SamplerState g_tex_sampler;
)";

const char* k_ps_l3_body = R"(
void main(in PSInput i, out PSOutput o)
{
    // 刻意**不加** NonUniformResourceIndex：L3 要单独测"无界数组"这一能力，
    // 不能被"glslang 不认 NonUniformResourceIndex"（见 L2n）遮蔽。
    o.color = g_tex[band_index(i.uv)].Sample(g_tex_sampler, float2(0.5, 0.5));
}
)";

//--------------------------------------------------------------------------
// 量级描述
//--------------------------------------------------------------------------
enum class Level
{
    L0,  // 单纹理（对照）
    L1,  // 定长数组 + 均匀索引
    L2,  // 定长数组 + 逐像素索引
    L2n, // 定长数组 + 逐像素索引 + NonUniformResourceIndex
    L3,  // 运行时尺寸数组
};

struct LevelDesc
{
    Level level;
    const char* tag;
    std::string source;      // 完整 PS 源码
    Uint32 bind_count;       // 绑定的 SRV 个数（1 = 非数组，4 = 数组）
    bool uniform_index;      // 是否需要 cbuffer 里的统一索引
    Uint32 uniform_index_value;
    bool runtime_array;      // 是否走 PipelineResourceSignature 路径
    uint8_t expect[4][4];    // 4 个采样点的期望颜色
};

// L0：全部采到 [0] 红
// L1：g_index=2 → 全部蓝
// L2/L2n/L3：逐像素 → 红/绿/蓝/黄
void build_levels(std::vector<LevelDesc>& levels)
{
    const std::string head = k_ps_head;

    auto add = [&](Level level, const char* tag, const char* decls, const char* body,
                   Uint32 bind_count, bool uniform_index, Uint32 uniform_value,
                   bool runtime_array, bool banded) {
        LevelDesc d;
        d.level = level;
        d.tag = tag;
        d.source = head + decls + (level == Level::L2 || level == Level::L2n || level == Level::L3
                                       ? std::string(k_ps_band_index)
                                       : std::string()) +
                   body;
        d.bind_count = bind_count;
        d.uniform_index = uniform_index;
        d.uniform_index_value = uniform_value;
        d.runtime_array = runtime_array;
        for (int i = 0; i < 4; ++i)
        {
            const int src = banded ? i : (uniform_index ? static_cast<int>(uniform_value) : 0);
            std::memcpy(d.expect[i], k_tex_color[src], 4);
        }
        levels.push_back(d);
    };

    add(Level::L0, "L0-single", k_ps_l0, k_ps_l0_body, 1, false, 0, false, false);
    add(Level::L1, "L1-static-uniform", k_ps_l1, k_ps_l1_body, 4, true, 2, false, false);
    add(Level::L2, "L2-static-perpixel", k_ps_l2, k_ps_l2_body, 4, false, 0, false, true);
    add(Level::L2n, "L2n-static-nonuniform", k_ps_l2, k_ps_l2n_body, 4, false, 0, false, true);
    add(Level::L3, "L3-runtime-sized", k_ps_l3, k_ps_l3_body, 4, false, 0, true, true);
}

//--------------------------------------------------------------------------
// 设备创建（建立参数逐项照抄 src/backend/render_engine.cpp 的 create_*）
//--------------------------------------------------------------------------
bool create_device(Backend backend, bool request_runtime_arrays, void* native_window,
                   RefCntAutoPtr<IRenderDevice>& device, RefCntAutoPtr<IDeviceContext>& context)
{
    IDeviceContext* contexts[1] = {nullptr};

    switch (backend)
    {
        case Backend::D3D11:
        {
            auto* factory = GetEngineFactoryD3D11();
            if (factory == nullptr)
            {
                std::printf("[probe] GetEngineFactoryD3D11 failed\n");
                return false;
            }
            EngineD3D11CreateInfo ci;
            factory->CreateDeviceAndContextsD3D11(ci, &device, contexts);
            break;
        }
        case Backend::D3D12:
        {
            auto* factory = GetEngineFactoryD3D12();
            if (factory == nullptr)
            {
                std::printf("[probe] GetEngineFactoryD3D12 failed\n");
                return false;
            }
            if (!factory->LoadD3D12())
            {
                std::printf("[probe] LoadD3D12 failed\n");
                return false;
            }
            EngineD3D12CreateInfo ci;
            factory->CreateDeviceAndContextsD3D12(ci, &device, contexts);
            break;
        }
        case Backend::Vulkan:
        {
            auto* factory = GetEngineFactoryVk();
            if (factory == nullptr)
            {
                std::printf("[probe] GetEngineFactoryVk failed\n");
                return false;
            }
            EngineVkCreateInfo ci;
            // 关键：DG 的 VK 工厂只在 EnabledFeatures 里看到该特性时才启用
            // VK_EXT_descriptor_indexing（见 EngineFactoryVk.cpp）；不显式请求 = 能力恒关。
            if (request_runtime_arrays)
            {
                ci.Features.ShaderResourceRuntimeArrays = DEVICE_FEATURE_STATE_ENABLED;
            }
            factory->CreateDeviceAndContextsVk(ci, &device, contexts);
            break;
        }
        case Backend::OpenGL:
        {
            auto* factory = GetEngineFactoryOpenGL();
            if (factory == nullptr)
            {
                std::printf("[probe] GetEngineFactoryOpenGL failed\n");
                return false;
            }
            if (native_window == nullptr)
            {
                std::printf("[probe] OpenGL backend needs a native window handle\n");
                return false;
            }
            EngineGLCreateInfo ci;
            ci.Window = NativeWindow{native_window};
            ci.Features.SeparablePrograms = DEVICE_FEATURE_STATE_ENABLED;
            ci.ZeroToOneNDZ = true;
            RefCntAutoPtr<ISwapChain> sc; // GL 后端只能"连窗口一起建"；交换链本身不用
            SwapChainDesc sc_desc;
            sc_desc.Width = k_width;
            sc_desc.Height = k_height;
            sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM_SRGB;
            factory->CreateDeviceAndSwapChainGL(ci, &device, &context, sc_desc, &sc);
            return device && context;
        }
    }

    if (!device || !contexts[0])
    {
        return false;
    }
    context = contexts[0];
    return true;
}

const char* feature_state(DEVICE_FEATURE_STATE state)
{
    switch (state)
    {
        case DEVICE_FEATURE_STATE_DISABLED: return "DISABLED";
        case DEVICE_FEATURE_STATE_ENABLED: return "ENABLED";
        case DEVICE_FEATURE_STATE_OPTIONAL: return "OPTIONAL";
    }
    return "?";
}

//--------------------------------------------------------------------------
// 单量级执行：建 shader/PSO/SRB → 渲染 → 回读 → 断言 4 个采样点
//--------------------------------------------------------------------------
struct LevelOutcome
{
    bool ok = false;
    std::string note;
};

LevelOutcome run_level(const LevelDesc& desc, IRenderDevice* device, IDeviceContext* context,
                       ITextureView* const* srvs, Uint32 srv_count, ITexture* target_rtv_tex,
                       ITextureView* target_rtv, ITexture* staging, bool combined_samplers)
{
    LevelOutcome outcome;

    ShaderCreateInfo shader_ci;
    shader_ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    // GL 后端要求 combined sampler；其余后端走分离采样器（动态索引纹理数组在 D3D11 上与
    // combined sampler 不兼容，见下方资源布局注释）。
    shader_ci.Desc.UseCombinedTextureSamplers = combined_samplers;
    shader_ci.EntryPoint = "main";

    RefCntAutoPtr<IShader> vs;
    RefCntAutoPtr<IShader> ps;
    shader_ci.Desc.ShaderType = SHADER_TYPE_VERTEX;
    shader_ci.Desc.Name = "probe VS";
    shader_ci.Source = k_vs_source;
    device->CreateShader(shader_ci, &vs);
    if (!vs)
    {
        outcome.note = "CreateShader(VS) failed";
        return outcome;
    }

    shader_ci.Desc.ShaderType = SHADER_TYPE_PIXEL;
    shader_ci.Desc.Name = desc.tag;
    shader_ci.Source = desc.source.c_str();
    if (desc.runtime_array)
    {
        // 无界数组必须显式开编译标志（见 Shader.h：SHADER_COMPILE_FLAG_ENABLE_UNBOUNDED_ARRAYS）。
        shader_ci.CompileFlags = SHADER_COMPILE_FLAG_ENABLE_UNBOUNDED_ARRAYS;
    }
    device->CreateShader(shader_ci, &ps);
    if (!ps)
    {
        outcome.note = "CreateShader(PS) failed";
        return outcome;
    }

    GraphicsPipelineStateCreateInfo pso_ci;
    pso_ci.PSODesc.Name = desc.tag;
    pso_ci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pso_ci.GraphicsPipeline.NumRenderTargets = 1;
    pso_ci.GraphicsPipeline.RTVFormats[0] = TEX_FORMAT_RGBA8_UNORM;
    pso_ci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pso_ci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pso_ci.pVS = vs;
    pso_ci.pPS = ps;

    SamplerDesc sampler_desc;
    sampler_desc.MinFilter = FILTER_TYPE_POINT;
    sampler_desc.MagFilter = FILTER_TYPE_POINT;
    sampler_desc.MipFilter = FILTER_TYPE_POINT;
    sampler_desc.AddressU = TEXTURE_ADDRESS_CLAMP;
    sampler_desc.AddressV = TEXTURE_ADDRESS_CLAMP;
    sampler_desc.AddressW = TEXTURE_ADDRESS_CLAMP;

    // ⚠️ 变量描述数组必须**活到 CreateGraphicsPipelineState 之后**：pso_ci 里只存裸指针。
    //    第一版把它放在 else 作用域内 → 悬垂 → 报 "ShaderStages must not be UNKNOWN"，
    //    严重时直接访问违例（0xC0000005）。留此注释以免复现。
    std::vector<ShaderResourceVariableDesc> variables;
    const ImmutableSamplerDesc immutable_sampler{SHADER_TYPE_PIXEL, "g_tex", sampler_desc};
    RefCntAutoPtr<IPipelineResourceSignature> signature;
    if (desc.runtime_array)
    {
        // 运行时尺寸数组**只能**走 PipelineResourceSignature 路径。
        // 注意 ArraySize 必须 ≥1（签名侧校验 .ArraySize must not be 0），"运行时尺寸"由
        // PIPELINE_RESOURCE_FLAG_RUNTIME_ARRAY 标志表达；着色器侧才是写 `g_tex[]`。
        const PipelineResourceDesc res{
            SHADER_TYPE_PIXEL, "g_tex", 1 /*占位；真正无界由下面的 RUNTIME_ARRAY 标志表达*/,
            SHADER_RESOURCE_TYPE_TEXTURE_SRV, SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE,
            PIPELINE_RESOURCE_FLAG_RUNTIME_ARRAY};
        const PipelineResourceDesc res_sampler{
            SHADER_TYPE_PIXEL, "g_tex_sampler", 1, SHADER_RESOURCE_TYPE_SAMPLER,
            SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE, PIPELINE_RESOURCE_FLAG_NONE};
        const PipelineResourceDesc resources[2] = {res, res_sampler};
        PipelineResourceSignatureDesc sig_desc;
        sig_desc.Name = "probe runtime-array signature";
        sig_desc.Resources = resources;
        sig_desc.NumResources = combined_samplers ? 1u : 2u;
        if (combined_samplers)
        {
            sig_desc.ImmutableSamplers = &immutable_sampler;
            sig_desc.NumImmutableSamplers = 1;
        }
        sig_desc.UseCombinedTextureSamplers = combined_samplers;
        device->CreatePipelineResourceSignature(sig_desc, &signature);
        if (!signature)
        {
            outcome.note = "CreatePipelineResourceSignature failed";
            return outcome;
        }
        pso_ci.ppResourceSignatures = &signature;
        pso_ci.ResourceSignaturesCount = 1;
    }
    else
    {
        variables.push_back({SHADER_TYPE_PIXEL, "g_tex", SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE});
        if (combined_samplers)
        {
            pso_ci.PSODesc.ResourceLayout.ImmutableSamplers = &immutable_sampler;
            pso_ci.PSODesc.ResourceLayout.NumImmutableSamplers = 1;
        }
        else
        {
            // 分离采样器：D3D11 上 combined sampler 与"动态索引纹理数组"不兼容
            //（FXC: "sampler array index must be a literal expression"），故现代端走分离式。
            variables.push_back(
                {SHADER_TYPE_PIXEL, "g_tex_sampler", SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE});
        }
        if (desc.uniform_index)
        {
            // 注意：cbuffer Params 声明在**像素着色器**里（见 k_ps_l1），故此处必须是 PIXEL。
            variables.push_back({SHADER_TYPE_PIXEL, "Params", SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC});
        }
        pso_ci.PSODesc.ResourceLayout.Variables = variables.data();
        pso_ci.PSODesc.ResourceLayout.NumVariables = static_cast<Uint32>(variables.size());
    }

    RefCntAutoPtr<IPipelineState> pso;
    device->CreateGraphicsPipelineState(pso_ci, &pso);
    if (!pso)
    {
        outcome.note = "CreateGraphicsPipelineState failed";
        return outcome;
    }

    RefCntAutoPtr<IShaderResourceBinding> srb;
    pso->CreateShaderResourceBinding(&srb, true);
    if (!srb)
    {
        outcome.note = "CreateShaderResourceBinding failed";
        return outcome;
    }

    // 绑定纹理数组（L0 为单元素）
    auto* tex_var = srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_tex");
    if (tex_var == nullptr)
    {
        outcome.note = "GetVariableByName(g_tex) failed";
        return outcome;
    }
    if (srv_count > 1)
    {
        IDeviceObject* objs[4] = {};
        for (Uint32 i = 0; i < srv_count && i < 4; ++i)
        {
            objs[i] = srvs[i]; // ITextureView* → IDeviceObject*（隐式向上转换，安全）
        }
        tex_var->SetArray(objs, 0, srv_count, SET_SHADER_RESOURCE_FLAG_NONE);
    }
    else
    {
        tex_var->Set(srvs[0]);
    }

    // 分离采样器模式：显式建采样器并绑到 g_tex_sampler（combined 模式下由 SRV 自动带出）。
    if (!combined_samplers)
    {
        RefCntAutoPtr<ISampler> sampler;
        device->CreateSampler(sampler_desc, &sampler);
        if (sampler)
        {
            auto* sampler_var = srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_tex_sampler");
            if (sampler_var != nullptr)
            {
                sampler_var->Set(sampler);
            }
        }
    }

    // L1 的统一索引 cbuffer
    RefCntAutoPtr<IBuffer> params_buffer;
    if (desc.uniform_index)
    {
        BufferDesc bd;
        bd.Name = "probe Params";
        bd.Size = 16; // cbuffer 最小 16B
        bd.Usage = USAGE_DYNAMIC;
        bd.BindFlags = BIND_UNIFORM_BUFFER;
        bd.CPUAccessFlags = CPU_ACCESS_WRITE;
        device->CreateBuffer(bd, nullptr, &params_buffer);
        auto* params_var = srb->GetVariableByName(SHADER_TYPE_PIXEL, "Params");
        if (params_buffer && params_var)
        {
            params_var->Set(params_buffer);
        }
    }

    // 渲染一帧到离屏目标
    context->SetRenderTargets(1, &target_rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    const float clear[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    context->ClearRenderTarget(target_rtv, clear, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    context->SetPipelineState(pso);
    if (params_buffer)
    {
        MapHelper<Uint32> idx_map(context, params_buffer, MAP_WRITE, MAP_FLAG_DISCARD);
        if (idx_map)
        {
            *idx_map = desc.uniform_index_value;
        }
    }
    context->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs draw;
    draw.NumVertices = 3;
    context->Draw(draw);

    // 回读到 staging（暴力 WaitForIdle：探针不追求性能，只求确定）
    CopyTextureAttribs copy(target_rtv_tex, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, staging,
                            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    context->CopyTexture(copy);
    context->WaitForIdle();

    {
        // 注意：MapHelper 只覆盖 buffer；纹理子资源必须走 MapTextureSubresource（见 DeviceContext.h）。
        MappedTextureSubresource mapped;
        context->MapTextureSubresource(staging, 0, 0, MAP_READ, MAP_FLAG_NONE, nullptr, mapped);
        if (mapped.pData == nullptr)
        {
            outcome.note = "map staging failed";
            return outcome;
        }
        const Uint8* base = static_cast<const Uint8*>(mapped.pData);
        const size_t stride = static_cast<size_t>(mapped.Stride);
        for (int i = 0; i < 4; ++i)
        {
            const Uint8* px = base + k_sample_y * stride + k_sample_x[i] * 4;
            if (std::memcmp(px, desc.expect[i], 4) != 0)
            {
                char buf[160];
                std::snprintf(buf, sizeof(buf),
                              "sample#%d(x=%u) got(%u,%u,%u,%u) want(%u,%u,%u,%u)", i, k_sample_x[i],
                              px[0], px[1], px[2], px[3], desc.expect[i][0], desc.expect[i][1],
                              desc.expect[i][2], desc.expect[i][3]);
                outcome.note = buf;
                break;
            }
        }
        context->UnmapTextureSubresource(staging, 0, 0);
    }

    if (!outcome.note.empty())
    {
        return outcome;
    }
    outcome.ok = true;
    return outcome;
}

//--------------------------------------------------------------------------
// 命令行
//--------------------------------------------------------------------------
bool parse_args(int argc, char* argv[], Backend& backend, bool& request_runtime_arrays,
                std::string& expect)
{
    backend = Backend::Vulkan;
    request_runtime_arrays = false;
    for (int i = 1; i < argc; ++i)
    {
        const char* a = argv[i];
        if ((std::strcmp(a, "-m") == 0 || std::strcmp(a, "--mode") == 0) && i + 1 < argc)
        {
            const char* m = argv[++i];
            if (std::strcmp(m, "d3d11") == 0)
            {
                backend = Backend::D3D11;
            }
            else if (std::strcmp(m, "d3d12") == 0)
            {
                backend = Backend::D3D12;
            }
            else if (std::strcmp(m, "gl") == 0)
            {
                backend = Backend::OpenGL;
            }
            else if (std::strcmp(m, "vk") == 0 || std::strcmp(m, "vulkan") == 0)
            {
                backend = Backend::Vulkan;
            }
            else
            {
                std::printf("[probe] unknown backend '%s'\n", m);
                return false;
            }
        }
        else if (std::strcmp(a, "--runtime-arrays") == 0)
        {
            request_runtime_arrays = true;
        }
        else if (std::strcmp(a, "--expect") == 0 && i + 1 < argc)
        {
            expect = argv[++i];
        }
    }
    return true;
}

// 解析 `L0=ok,L1=fail` 并与实测比对；返回不符条数。
int check_expect(const std::string& spec, const std::vector<std::pair<std::string, bool>>& measured)
{
    if (spec.empty())
    {
        return 0;
    }
    int mismatches = 0;
    size_t pos = 0;
    while (pos <= spec.size())
    {
        const size_t comma = spec.find(',', pos);
        const std::string item = spec.substr(pos, comma == std::string::npos ? std::string::npos
                                                                            : comma - pos);
        pos = (comma == std::string::npos) ? spec.size() + 1 : comma + 1;
        if (item.empty())
        {
            continue;
        }
        const size_t eq = item.find('=');
        if (eq == std::string::npos)
        {
            std::printf("[probe] bad --expect item '%s' (want LEVEL=ok|fail)\n", item.c_str());
            ++mismatches;
            continue;
        }
        const std::string key = item.substr(0, eq);
        const bool want_ok = item.substr(eq + 1) == "ok";
        bool found = false;
        for (const auto& m : measured)
        {
            if (m.first == key)
            {
                found = true;
                if (m.second != want_ok)
                {
                    std::printf("[probe] ASSERT FAIL %s: measured=%s expected=%s\n", key.c_str(),
                                m.second ? "ok" : "fail", want_ok ? "ok" : "fail");
                    ++mismatches;
                }
                break;
            }
        }
        if (!found)
        {
            std::printf("[probe] ASSERT FAIL %s: no such level\n", key.c_str());
            ++mismatches;
        }
    }
    return mismatches;
}

} // namespace

int main(int argc, char* argv[])
{
    // 探针要在崩溃时也能看到进度：stdout 走管道时是全缓冲，崩了会整段丢；这里改为无缓冲。
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("[probe] start\n");

    Backend backend = Backend::Vulkan;
    bool request_runtime_arrays = false;
    std::string expect;
    if (!parse_args(argc, argv, backend, request_runtime_arrays, expect))
    {
        return 1;
    }

    // 仅 OpenGL 需要窗口
    GLFWwindow* window = nullptr;
    if (backend == Backend::OpenGL)
    {
        if (!glfwInit())
        {
            std::printf("[probe] glfwInit failed\n");
            return 1;
        }
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        window = glfwCreateWindow(static_cast<int>(k_width), static_cast<int>(k_height),
                                  "DG Array Probe", nullptr, nullptr);
        if (window == nullptr)
        {
            std::printf("[probe] glfwCreateWindow failed\n");
            glfwTerminate();
            return 1;
        }
    }

    RefCntAutoPtr<IRenderDevice> device;
    RefCntAutoPtr<IDeviceContext> context;
    const bool created = create_device(backend, request_runtime_arrays,
                                       window ? glfwGetWin32Window(window) : nullptr, device, context);
    if (!created || !device || !context)
    {
        std::printf("[probe] backend=%s device creation FAILED\n", backend_name(backend));
        if (window)
        {
            glfwDestroyWindow(window);
            glfwTerminate();
        }
        return 1;
    }

    const auto& caps = device->GetDeviceInfo();
    std::printf("[probe] backend=%s requested_runtime_arrays=%d\n", backend_name(backend),
                request_runtime_arrays ? 1 : 0);
    std::printf("[probe] caps StaticArrays=%s RuntimeArrays=%s BindlessResources=%s\n",
                feature_state(caps.Features.ShaderResourceStaticArrays),
                feature_state(caps.Features.ShaderResourceRuntimeArrays),
                feature_state(caps.Features.BindlessResources));

    std::printf("[probe] device ready; creating textures\n");

    // 4 张 1×1 纯色纹理 + SRV
    RefCntAutoPtr<ITexture> textures[4];
    ITextureView* srvs[4] = {};
    for (int i = 0; i < 4; ++i)
    {
        TextureDesc td;
        td.Name = "probe color";
        td.Type = RESOURCE_DIM_TEX_2D;
        td.Width = 1;
        td.Height = 1;
        td.ArraySize = 1;
        td.Format = TEX_FORMAT_RGBA8_UNORM; // UNORM（非 sRGB）：保证回读逐字节精确
        td.BindFlags = BIND_SHADER_RESOURCE;
        TextureData data;
        TextureSubResData sub;
        sub.pData = k_tex_color[i];
        sub.Stride = 4;
        data.NumSubresources = 1;
        data.pSubResources = &sub;
        device->CreateTexture(td, &data, &textures[i]);
        if (!textures[i])
        {
            std::printf("[probe] CreateTexture(%d) failed\n", i);
            if (window)
            {
                glfwDestroyWindow(window);
                glfwTerminate();
            }
            return 1;
        }
        srvs[i] = textures[i]->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
    }
    std::printf("[probe] textures+views ready\n");

    // 离屏颜色目标 + 回读 staging
    TextureDesc rt_desc;
    rt_desc.Name = "probe target";
    rt_desc.Type = RESOURCE_DIM_TEX_2D;
    rt_desc.Width = k_width;
    rt_desc.Height = k_height;
    rt_desc.Format = TEX_FORMAT_RGBA8_UNORM;
    rt_desc.BindFlags = BIND_RENDER_TARGET;
    rt_desc.Usage = USAGE_DEFAULT;
    RefCntAutoPtr<ITexture> target;
    device->CreateTexture(rt_desc, nullptr, &target);
    if (!target)
    {
        std::printf("[probe] CreateTexture(target) failed\n");
        return 1;
    }
    auto* target_rtv = target->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);

    TextureDesc st_desc = rt_desc;
    st_desc.Name = "probe staging";
    st_desc.BindFlags = BIND_NONE;
    st_desc.Usage = USAGE_STAGING;
    st_desc.CPUAccessFlags = CPU_ACCESS_READ;
    RefCntAutoPtr<ITexture> staging;
    device->CreateTexture(st_desc, nullptr, &staging);
    if (!staging)
    {
        std::printf("[probe] CreateTexture(staging) failed\n");
        return 1;
    }

    std::printf("[probe] offscreen targets ready\n");

    std::vector<LevelDesc> levels;
    build_levels(levels);
    std::printf("[probe] levels built: %zu\n", levels.size());

    std::vector<std::pair<std::string, bool>> measured;
    int summary_ok = 0;
    for (const auto& lv : levels)
    {
        const LevelOutcome outcome =
            run_level(lv, device, context, srvs, lv.bind_count, target, target_rtv, staging,
                      backend == Backend::OpenGL);
        measured.emplace_back(lv.tag, outcome.ok);
        std::printf("[probe] %-22s : %s%s%s\n", lv.tag, outcome.ok ? "ok" : "FAIL",
                    outcome.ok ? "" : " — ", outcome.ok ? "" : outcome.note.c_str());
        if (outcome.ok)
        {
            ++summary_ok;
        }
    }
    std::printf("[probe] summary backend=%s ok=%d/%zu\n", backend_name(backend), summary_ok,
                levels.size());

    if (window)
    {
        glfwDestroyWindow(window);
        glfwTerminate();
    }

    // L0 是探针自身的健全性检查：它失败则其余结果不可信。
    const bool l0_ok = !measured.empty() && measured.front().second;
    if (!l0_ok)
    {
        std::printf("[probe] L0 (对照项) failed — 探针管线自身故障，其余结果不可信\n");
        return 1;
    }

    const int mismatches = check_expect(expect, measured);
    if (mismatches != 0)
    {
        std::printf("[probe] --expect 不符 %d 处\n", mismatches);
        return 2;
    }
    return 0;
}
