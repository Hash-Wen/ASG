// mip_probe —— **mip 层是否真实可用** 的专用探针（v7 `M7`，2026-10-21）
//
// 为什么单独一个可执行：`dg_gl_replay_probe` 已经叠了 8 代探针（P1~P8），
// 主 shader 源里混着多代声明（`DrawItem` / `g_draw`），GL 后端会把"PSO 里没声明
// 但 shader 里出现"的资源判为 STATIC 未绑定并**中止进程** ⇒ P8 在 GL 上根本跑不到。
// 本文件**只有一个用途**：回答"这张带 mip 的纹理，GPU 采样时能不能取到第 N 层"。
//
// 用法：
//   mip_probe -m gl                 # 取 mip1（期望黑=0）
//   mip_probe -m gl --lod 0         # 取 mip0（期望白=1，作正对照）
//   mip_probe -m gl --mode auto     # 用 Sample()（自动 LOD），配合 --uv-scale 放大 uv
//
// 纹理：2×2、两层；mip0 = 全白(1.0)，mip1(1×1) = 全黑(0.0)。
//   ⇒ `SampleLevel(uv, 1)` 返回 **0** 表示 mip1 真的存在；返回 **1** 表示只拿到 mip0。

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/PipelineState.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/Shader.h"
#include "Graphics/GraphicsEngine/interface/ShaderResourceBinding.h"
#include "Graphics/GraphicsEngine/interface/SwapChain.h"
#include "Graphics/GraphicsEngine/interface/Texture.h"
#include "Graphics/GraphicsEngine/interface/TextureView.h"
#include "Graphics/GraphicsEngineD3D11/interface/EngineFactoryD3D11.h"
#include "Graphics/GraphicsEngineD3D12/interface/EngineFactoryD3D12.h"
#include "Graphics/GraphicsEngineOpenGL/interface/EngineFactoryOpenGL.h"
#include "Graphics/GraphicsEngineVulkan/interface/EngineFactoryVk.h"
#include "Platforms/interface/NativeWindow.h"

namespace
{
using namespace Diligent;

enum class Backend
{
    D3D11,
    D3D12,
    Vulkan,
    OpenGL
};

const char* backend_name(Backend backend)
{
    switch (backend)
    {
        case Backend::D3D11: return "d3d11";
        case Backend::D3D12: return "d3d12";
        case Backend::Vulkan: return "vk";
        case Backend::OpenGL: return "gl";
    }
    return "unknown";
}

// 全部 shader 源（**只有本探针用**，不含任何历史声明）。
// `ps_level` 用 `SampleLevel` 精确取某一层；`ps_auto` 用 `Sample` 走自动 LOD。
const char* k_shader_source = R"(
Texture2D    g_tex;
SamplerState g_samp;

cbuffer MipParams
{
    float g_lod;
    float g_uv_scale;
    float2 _pad;
};

struct VSOut
{
    float4 pos : SV_Position;
};

VSOut vs_main(uint vertex_id : SV_VertexID)
{
    float2 p = float2((vertex_id == 1u) ? 3.0 : -1.0, (vertex_id == 2u) ? 3.0 : -1.0);
    VSOut o;
    o.pos = float4(p, 0.0, 1.0);
    return o;
}

float4 ps_level(VSOut input) : SV_Target0
{
    // 屏幕 uv：[0,1]²，再按 g_uv_scale 缩放（放大可制造高 LOD 需求）。
    const float2 uv = (input.pos.xy * 0.5 + 0.5) * g_uv_scale;
    return float4(g_tex.SampleLevel(g_samp, uv, g_lod).rgb, 1.0);
}

float4 ps_auto(VSOut input) : SV_Target0
{
    const float2 uv = (input.pos.xy * 0.5 + 0.5) * g_uv_scale;
    return float4(g_tex.Sample(g_samp, uv).rgb, 1.0);
}
)";

bool create_device(Backend backend, void* native_window, RefCntAutoPtr<IRenderDevice>& device,
                   RefCntAutoPtr<IDeviceContext>& context, RefCntAutoPtr<ISwapChain>& swap_chain)
{
    IDeviceContext* contexts[1] = {nullptr};
    switch (backend)
    {
        case Backend::D3D11:
        {
            auto* factory = GetEngineFactoryD3D11();
            if (factory == nullptr) { std::printf("[mip_probe] factory d3d11 failed\n"); return false; }
            EngineD3D11CreateInfo ci;
            factory->CreateDeviceAndContextsD3D11(ci, &device, contexts);
            break;
        }
        case Backend::D3D12:
        {
            auto* factory = GetEngineFactoryD3D12();
            if (factory == nullptr || !factory->LoadD3D12())
            {
                std::printf("[mip_probe] factory d3d12 failed\n");
                return false;
            }
            EngineD3D12CreateInfo ci;
            factory->CreateDeviceAndContextsD3D12(ci, &device, contexts);
            break;
        }
        case Backend::Vulkan:
        {
            auto* factory = GetEngineFactoryVk();
            if (factory == nullptr) { std::printf("[mip_probe] factory vk failed\n"); return false; }
            EngineVkCreateInfo ci;
            factory->CreateDeviceAndContextsVk(ci, &device, contexts);
            break;
        }
        case Backend::OpenGL:
        {
            auto* factory = GetEngineFactoryOpenGL();
            if (factory == nullptr) { std::printf("[mip_probe] factory gl failed\n"); return false; }
            if (native_window == nullptr)
            {
                std::printf("[mip_probe] OpenGL 需要原生窗口\n");
                return false;
            }
            EngineGLCreateInfo ci;
            ci.Window = NativeWindow{native_window};
            ci.Features.SeparablePrograms = DEVICE_FEATURE_STATE_ENABLED;
            ci.ZeroToOneNDZ = true;
            SwapChainDesc sc_desc;
            sc_desc.Width = 64;
            sc_desc.Height = 64;
            sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM_SRGB;
            factory->CreateDeviceAndSwapChainGL(ci, &device, &context, sc_desc, &swap_chain);
            return device && context;
        }
    }
    if (!device || contexts[0] == nullptr)
    {
        std::printf("[mip_probe] 设备创建失败（%s）\n", backend_name(backend));
        return false;
    }
    context = contexts[0];
    return true;
}

int run(Backend backend, float lod, bool auto_mode, float uv_scale)
{
    GLFWwindow* window = nullptr;
    void* native_window = nullptr;
    if (backend == Backend::OpenGL)
    {
        if (glfwInit() == GLFW_FALSE)
        {
            std::printf("[mip_probe] glfwInit 失败\n");
            return 2;
        }
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        window = glfwCreateWindow(64, 64, "mip_probe", nullptr, nullptr);
        if (window == nullptr)
        {
            std::printf("[mip_probe] glfwCreateWindow 失败\n");
            return 2;
        }
        native_window = glfwGetWin32Window(window);
    }

    RefCntAutoPtr<IRenderDevice> device;
    RefCntAutoPtr<IDeviceContext> context;
    RefCntAutoPtr<ISwapChain> swap_chain;
    if (!create_device(backend, native_window, device, context, swap_chain))
    {
        return 2;
    }

    // ---------- 离屏靶（R32_FLOAT，便于读回单个标量）----------
    TextureDesc rt_desc;
    rt_desc.Name = "mip_probe RT";
    rt_desc.Type = RESOURCE_DIM_TEX_2D;
    rt_desc.Width = 64;
    rt_desc.Height = 64;
    rt_desc.Format = TEX_FORMAT_R32_FLOAT;
    rt_desc.BindFlags = BIND_RENDER_TARGET;
    RefCntAutoPtr<ITexture> rt;
    device->CreateTexture(rt_desc, nullptr, &rt);

    TextureDesc st_desc = rt_desc;
    st_desc.Name = "mip_probe staging";
    st_desc.BindFlags = BIND_NONE;
    st_desc.Usage = USAGE_STAGING;
    st_desc.CPUAccessFlags = CPU_ACCESS_READ;
    RefCntAutoPtr<ITexture> staging;
    device->CreateTexture(st_desc, nullptr, &staging);
    if (!rt || !staging)
    {
        std::printf("[mip_probe] RT/staging 创建失败\n");
        return 2;
    }
    auto* rtv = rt->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);

    // ---------- 2×2、两层：mip0 白、mip1 黑 ----------
    TextureDesc td;
    td.Name = "mip_probe tex";
    td.Type = RESOURCE_DIM_TEX_2D;
    td.Width = 2;
    td.Height = 2;
    td.MipLevels = 2;
    td.Format = TEX_FORMAT_RGBA8_UNORM;
    td.BindFlags = BIND_SHADER_RESOURCE;
    td.Usage = USAGE_IMMUTABLE;
    std::vector<Uint8> mip0(2 * 2 * 4, 255); // 白
    std::vector<Uint8> mip1(1 * 1 * 4, 0);   // 黑
    TextureSubResData subs[2] = {{mip0.data(), 2 * 4}, {mip1.data(), 1 * 4}};
    TextureData init(subs, 2);
    RefCntAutoPtr<ITexture> tex;
    device->CreateTexture(td, &init, &tex);
    if (!tex)
    {
        std::printf("[mip_probe] 纹理创建失败\n");
        return 2;
    }

    // ---------- shader ----------
    const bool combined = backend == Backend::OpenGL;
    ShaderCreateInfo vs_ci;
    vs_ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    vs_ci.Desc.Name = "mip_probe VS";
    vs_ci.Desc.ShaderType = SHADER_TYPE_VERTEX;
    vs_ci.Desc.UseCombinedTextureSamplers = combined ? True : False;
    vs_ci.Source = k_shader_source;
    vs_ci.EntryPoint = "vs_main";
    RefCntAutoPtr<IShader> vs;
    device->CreateShader(vs_ci, &vs);

    ShaderCreateInfo ps_ci;
    ps_ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ps_ci.Desc.Name = "mip_probe PS";
    ps_ci.Desc.ShaderType = SHADER_TYPE_PIXEL;
    ps_ci.Desc.UseCombinedTextureSamplers = combined ? True : False;
    ps_ci.Source = k_shader_source;
    ps_ci.EntryPoint = auto_mode ? "ps_auto" : "ps_level";
    RefCntAutoPtr<IShader> ps;
    device->CreateShader(ps_ci, &ps);
    if (!vs || !ps)
    {
        std::printf("[mip_probe][%s] shader 创建失败\n", backend_name(backend));
        return 2;
    }

    const ShaderResourceVariableDesc variables[] = {
        {SHADER_TYPE_PIXEL, "g_tex", SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {SHADER_TYPE_PIXEL, "g_samp", SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {SHADER_TYPE_PIXEL, "MipParams", SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
    };

    GraphicsPipelineStateCreateInfo pso_ci;
    pso_ci.PSODesc.Name = "mip_probe PSO";
    pso_ci.PSODesc.ResourceLayout.Variables = variables;
    pso_ci.PSODesc.ResourceLayout.NumVariables = 3;
    pso_ci.GraphicsPipeline.NumRenderTargets = 1;
    pso_ci.GraphicsPipeline.RTVFormats[0] = rt_desc.Format;
    pso_ci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    pso_ci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pso_ci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pso_ci.GraphicsPipeline.RasterizerDesc.FrontCounterClockwise = True;
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    pso_ci.GraphicsPipeline.InputLayout = InputLayoutDesc{nullptr, 0};
    pso_ci.pVS = vs;
    pso_ci.pPS = ps;
    RefCntAutoPtr<IPipelineState> pso;
    device->CreateGraphicsPipelineState(pso_ci, &pso);
    if (!pso)
    {
        std::printf("[mip_probe][%s] PSO 创建失败\n", backend_name(backend));
        return 2;
    }

    RefCntAutoPtr<IShaderResourceBinding> srb;
    pso->CreateShaderResourceBinding(&srb, true);
    if (!srb)
    {
        std::printf("[mip_probe][%s] SRB 创建失败\n", backend_name(backend));
        return 2;
    }

    // 采样器：linear + 三线性 mip（与 asg 的默认采样器一致）
    SamplerDesc sd;
    sd.MinFilter = FILTER_TYPE_LINEAR;
    sd.MagFilter = FILTER_TYPE_LINEAR;
    sd.MipFilter = FILTER_TYPE_LINEAR;
    sd.AddressU = TEXTURE_ADDRESS_CLAMP;
    sd.AddressV = TEXTURE_ADDRESS_CLAMP;
    sd.AddressW = TEXTURE_ADDRESS_CLAMP;
    RefCntAutoPtr<ISampler> samp;
    device->CreateSampler(sd, &samp);
    srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_tex")->Set(tex->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_samp")->Set(samp);

    // 参数 UBO
    struct MipParams
    {
        float lod;
        float uv_scale;
        float pad[2];
    } params{};
    params.lod = lod;
    params.uv_scale = uv_scale;

    BufferDesc bd;
    bd.Name = "mip_probe params";
    bd.Size = sizeof(MipParams);
    bd.Usage = USAGE_DEFAULT; // ⚠️ UpdateBuffer 只接受 DEFAULT
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    // ⚠️ USAGE_DEFAULT 不得设 CPUAccessFlags（否则 CreateBuffer 失败）
    RefCntAutoPtr<IBuffer> cb;
    device->CreateBuffer(bd, nullptr, &cb);
    context->UpdateBuffer(cb, 0, sizeof(MipParams), &params, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    srb->GetVariableByName(SHADER_TYPE_PIXEL, "MipParams")->Set(cb);

    // ---------- 画 + 读回 ----------
    const float clear[4] = {-1.0f, -1.0f, -1.0f, -1.0f};
    context->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    context->ClearRenderTarget(rtv, clear, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    context->SetPipelineState(pso);
    context->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    DrawAttribs draw;
    draw.NumVertices = 3;
    context->Draw(draw);

    // ⚠️ D3D12/VK 上 CopyTexture + Map 不会自动等 GPU ⇒ 必须 WaitForIdle（探针里的老坑）
    context->WaitForIdle();
    CopyTextureAttribs copy;
    copy.pSrcTexture = rt;
    copy.pDstTexture = staging;
    copy.SrcTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
    copy.DstTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
    context->CopyTexture(copy);
    MappedTextureSubresource mapped;
    context->MapTextureSubresource(staging, 0, 0, MAP_READ, MAP_FLAG_NONE, nullptr, mapped);
    const float pixel = mapped.pData != nullptr ? *static_cast<const float*>(mapped.pData) : -999.0f;
    context->UnmapTextureSubresource(staging, 0, 0);

    std::printf("[mip_probe][%s] mode=%s lod=%.1f uv_scale=%.1f -> pixel=%.4f\n",
                backend_name(backend), auto_mode ? "auto" : "level", static_cast<double>(lod),
                static_cast<double>(uv_scale), static_cast<double>(pixel));
    // 判读：
    //   level 模式、lod>=1、pixel≈0  ⇒ **mip 存在且可寻址**（读到 mip1 的黑）
    //   level 模式、lod>=1、pixel≈1  ⇒ **只有 mip0 可用**（mip 没生效）
    std::printf("[mip_probe][%s] 判读：%s\n", backend_name(backend),
                (pixel <= 0.5f) ? "取到 mip1（黑）⇒ mip 可用" : "取到 mip0（白）⇒ mip 未生效");

    if (window != nullptr)
    {
        glfwDestroyWindow(window);
        glfwTerminate();
    }
    return 0;
}

} // namespace

int main(int argc, char* argv[])
{
    Backend backend = Backend::OpenGL;
    float lod = 1.0f;
    bool auto_mode = false;
    float uv_scale = 1.0f;

    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "-m" && i + 1 < argc)
        {
            const std::string name = argv[++i];
            if (name == "gl") { backend = Backend::OpenGL; }
            else if (name == "vk") { backend = Backend::Vulkan; }
            else if (name == "d3d11") { backend = Backend::D3D11; }
            else if (name == "d3d12") { backend = Backend::D3D12; }
            else { std::printf("[mip_probe] 未知后端：%s\n", name.c_str()); return 1; }
        }
        else if (arg == "--lod" && i + 1 < argc)
        {
            lod = std::strtof(argv[++i], nullptr);
        }
        else if (arg == "--uv-scale" && i + 1 < argc)
        {
            uv_scale = std::strtof(argv[++i], nullptr);
        }
        else if (arg == "--mode" && i + 1 < argc)
        {
            auto_mode = std::string(argv[++i]) == "auto";
        }
    }

    return run(backend, lod, auto_mode, uv_scale);
}
