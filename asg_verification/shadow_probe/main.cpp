// ---------------------------------------------------------------------------
// shadow_probe —— 阴影（v7 `S0`）动手前的**三条前置探针**。
//
// 为什么必须先跑（`docs/planning/shadows.md` §10）：全工程**零先例**，任何一条不通，
// `S2`（depth-only pass）/`S3`（比较采样）就得换方案。
//
//   P1 **可采样深度靶 + 无颜色靶的 depth-only PSO**：`D32_FLOAT` 且
//      `BIND_DEPTH_STENCIL | BIND_SHADER_RESOURCE`，`SetRenderTargets(0, nullptr, dsv)` 四端可用？
//   P2 **`SamplerComparisonState` + `SampleCmpLevelZero`**：比较结果必须**真的随参考值变化**
//      （深度写 0.5；ref=0.6 应失败、ref=0.4 应通过）—— 只判"能采样"会假通过。
//   P3 **同一张纹理 DSV → SRV → DSV 复用**：VK/D3D12 要显式状态转换，最容易在这里炸。
//
// 用法：shadow_probe -m vk|d3d12|d3d11|gl
// 退出码：0 = 三条全 ok；1 = 有 fail（ctest 直接判）。
// ---------------------------------------------------------------------------

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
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

using namespace Diligent;

namespace
{

constexpr Uint32 k_depth_size = 64;
constexpr Uint32 k_rt_size = 4;

// 全屏三角形，深度固定写 0.5（`SV_Position.z` 落在 [0,1] 的中间）。
const char* k_depth_vs = R"(
// ⚠️ 刻意用**最简形态**（无输入结构体、无 `in` 修饰、直接返回 SV_Position）：
// 探针要测的是"深度靶 / 比较采样 / 状态转换"，不是 HLSL 语法糖；
// 越简越不容易在 glslang 上踩编译路径的坑。
float4 main(uint vid : SV_VertexID) : SV_Position
{
    float2 p = float2((vid == 2) ? 3.0 : -1.0, (vid == 1) ? 3.0 : -1.0);
    return float4(p, 0.5, 1.0); // z = 0.5 ⇒ 便于用参考值 0.4 / 0.6 判比较方向
}
)";

// depth-only：没有颜色靶，PS 什么都不写。
const char* k_depth_ps = R"(
float4 main() : SV_Target
{
    return float4(0.0, 0.0, 0.0, 0.0); // 无颜色靶 ⇒ 输出被丢弃（只为满足 DG 的 PS 必需性）
}
)";

// 采样 pass：把比较结果画成绿/红（绿 = 比较通过）。
const char* k_sample_ps = R"(
Texture2D<float> g_shadow;
SamplerComparisonState g_shadow_sampler;
cbuffer ProbeParams
{
    float2 g_size;
    float  g_ref;
};
float4 main(in float4 pos : SV_Position) : SV_Target
{
    float2 uv = pos.xy / g_size;
    float lit = g_shadow.SampleCmpLevelZero(g_shadow_sampler, uv, g_ref);
    return float4(lit, 1.0 - lit, 0.0, 1.0);
}
)";

struct ProbeParams
{
    float size[2];
    float ref;
    float pad;
};

RefCntAutoPtr<IShader> make_shader(IRenderDevice* device, const char* source, SHADER_TYPE type, const char* entry)
{
    ShaderCreateInfo ci;
    // ⚠️ 必须显式声明 HLSL：DG 默认按 GLSL 解析 ⇒ 报 `0:14 syntax error`（实测踩到）。
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    // GL 后端强制 combined sampler（与引擎 `modern_pipeline.cpp:125` 同口径）。
    ci.Desc.UseCombinedTextureSamplers = device->GetDeviceInfo().IsGLDevice() ? True : False;
    ci.Source = source;
    ci.EntryPoint = entry;
    ci.Desc.ShaderType = type;
    ci.Desc.Name = (type == SHADER_TYPE_VERTEX) ? "probe VS" : "probe PS";
    RefCntAutoPtr<IShader> shader;
    std::printf("[probe] CreateShader type=%d entry='%s' len=%zu\n", static_cast<int>(type), entry ? entry : "(null)", std::strlen(source));
    std::fflush(stdout);
    device->CreateShader(ci, &shader);
    std::printf("[probe] CreateShader returned %p\n", static_cast<void*>(shader.RawPtr()));
    std::fflush(stdout);
    return shader;
}

bool create_device(const std::string& backend, GLFWwindow* window, RefCntAutoPtr<IRenderDevice>& device,
                   RefCntAutoPtr<IDeviceContext>& context)
{
    IDeviceContext* raw = nullptr;
    if (backend == "d3d11")
    {
        auto* factory = GetEngineFactoryD3D11();
        EngineD3D11CreateInfo ci;
        factory->CreateDeviceAndContextsD3D11(ci, &device, &raw);
    }
    else if (backend == "d3d12")
    {
        auto* factory = GetEngineFactoryD3D12();
        if (factory == nullptr || !factory->LoadD3D12())
        {
            return false;
        }
        EngineD3D12CreateInfo ci;
        factory->CreateDeviceAndContextsD3D12(ci, &device, &raw);
    }
    else if (backend == "gl")
    {
        auto* factory = GetEngineFactoryOpenGL();
        EngineGLCreateInfo ci;
        ci.Window = NativeWindow{glfwGetWin32Window(window)};
        ci.Features.SeparablePrograms = DEVICE_FEATURE_STATE_ENABLED;
        SwapChainDesc sc;
        sc.Width = 64;
        sc.Height = 64;
        sc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM_SRGB;
        RefCntAutoPtr<ISwapChain> swap_chain;
        factory->CreateDeviceAndSwapChainGL(ci, &device, &context, sc, &swap_chain);
        return device != nullptr && context != nullptr;
    }
    else
    {
        auto* factory = GetEngineFactoryVk();
        EngineVkCreateInfo ci;
        factory->CreateDeviceAndContextsVk(ci, &device, &raw);
    }
    if (!device || raw == nullptr)
    {
        return false;
    }
    context = raw;
    return true;
}

// 读回 RGBA8 的 (0,0) 像素：返回 r 通道（0/255 两种期望值）。
int read_pixel(IDeviceContext* context, ITexture* rt, ITexture* staging)
{
    CopyTextureAttribs copy;
    copy.pSrcTexture = rt;
    copy.pDstTexture = staging;
    copy.SrcTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
    copy.DstTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
    context->CopyTexture(copy);
    context->WaitForIdle();

    MappedTextureSubresource mapped;
    context->MapTextureSubresource(staging, 0, 0, MAP_READ, MAP_FLAG_NONE, nullptr, mapped);
    if (mapped.pData == nullptr)
    {
        return -1;
    }
    const auto* row = static_cast<const Uint8*>(mapped.pData);
    const int red = row[0];
    context->UnmapTextureSubresource(staging, 0, 0);
    return red;
}

} // namespace

int main(int argc, char* argv[])
{
    std::string backend = "vk";
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "-m") == 0 && i + 1 < argc)
        {
            backend = argv[++i];
        }
    }

    if (!glfwInit())
    {
        std::printf("[probe] glfwInit failed\n");
        return 1;
    }
    // GL 后端需要**真实窗口上下文**（隐藏窗口建不出 GL context，实测踩到）。
    glfwWindowHint(GLFW_VISIBLE, (backend == "gl") ? GLFW_TRUE : GLFW_FALSE);
    // GL 需要 4.5 上下文：**hint 必须在 CreateWindow 之前**设（创建后再设无效，实测踩到）。
    if (backend == "gl")
    {
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    }
    GLFWwindow* window = glfwCreateWindow(64, 64, "shadow_probe", nullptr, nullptr);
    if (window == nullptr)
    {
        std::printf("[probe] glfwCreateWindow failed\n");
        return 1;
    }

    if (backend == "gl")
    {
        // GL 后端依赖**当前 GL 上下文**（DG 会在传入的 native window 上建/复用上下文，
        // 但 Windows 上必须先让 GLFW 把 context 建出来并 make current —— 否则
        // `CreateDeviceAndSwapChainGL` 直接返回空，实测踩到）。
        glfwMakeContextCurrent(window);
    }

    RefCntAutoPtr<IRenderDevice> device;
    RefCntAutoPtr<IDeviceContext> context;
    if (!create_device(backend, window, device, context))
    {
        std::printf("[probe][%s] device creation failed\n", backend.c_str());
        return 1;
    }

    std::printf("[probe] device ready\n");
    std::fflush(stdout);

    // ---- 深度靶：同时作 DSV 与 SRV（P1 的核心）----
    TextureDesc depth_desc;
    depth_desc.Name = "probe shadow depth";
    depth_desc.Type = RESOURCE_DIM_TEX_2D;
    depth_desc.Width = k_depth_size;
    depth_desc.Height = k_depth_size;
    depth_desc.MipLevels = 1;
    depth_desc.Format = TEX_FORMAT_D32_FLOAT;
    depth_desc.BindFlags = BIND_DEPTH_STENCIL | BIND_SHADER_RESOURCE;
    RefCntAutoPtr<ITexture> depth;
    device->CreateTexture(depth_desc, nullptr, &depth);
    const bool p1_created = depth != nullptr;
    if (!p1_created)
    {
        std::printf("[probe] P1 depth+SRV: fail（纹理创建失败）\n");
        return 1;
    }

    // ---- depth-only PSO（无颜色靶）----
    std::printf("[probe] depth texture ready\n");
    std::fflush(stdout);
    auto depth_vs = make_shader(device, k_depth_vs, SHADER_TYPE_VERTEX, "main");
    auto depth_ps = make_shader(device, k_depth_ps, SHADER_TYPE_PIXEL, "main");
    GraphicsPipelineStateCreateInfo depth_ci;
    depth_ci.PSODesc.Name = "probe depth-only PSO";
    depth_ci.pVS = depth_vs;
    depth_ci.pPS = depth_ps;
    depth_ci.GraphicsPipeline.NumRenderTargets = 0; // 关键：没有颜色靶
    depth_ci.GraphicsPipeline.DSVFormat = TEX_FORMAT_D32_FLOAT;
    depth_ci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    depth_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = True;
    depth_ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = True;
    depth_ci.GraphicsPipeline.DepthStencilDesc.DepthFunc = COMPARISON_FUNC_LESS;
    depth_ci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    RefCntAutoPtr<IPipelineState> depth_pso;
    device->CreateGraphicsPipelineState(depth_ci, &depth_pso);
    const bool p1_pso = depth_pso != nullptr;

    bool p1_ok = false;
    if (p1_pso)
    {
        auto* dsv = depth->GetDefaultView(TEXTURE_VIEW_DEPTH_STENCIL);
        context->SetRenderTargets(0, nullptr, dsv, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        context->ClearDepthStencil(dsv, CLEAR_DEPTH_FLAG, 1.0f, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        context->SetPipelineState(depth_pso);
        DrawAttribs draw;
        draw.NumVertices = 3;
        draw.Flags = DRAW_FLAG_VERIFY_ALL;
        context->Draw(draw);
        context->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        context->WaitForIdle();
        p1_ok = true;
    }
    std::printf("[probe] P1 depth-only(无颜色靶) + 可采样深度靶: %s\n", p1_ok ? "ok" : "fail");

    // ---- 采样 pass：把比较结果画到 4x4 的 RGBA8 ----
    TextureDesc rt_desc;
    rt_desc.Name = "probe compare RT";
    rt_desc.Type = RESOURCE_DIM_TEX_2D;
    rt_desc.Width = k_rt_size;
    rt_desc.Height = k_rt_size;
    rt_desc.MipLevels = 1;
    rt_desc.Format = TEX_FORMAT_RGBA8_UNORM;
    rt_desc.BindFlags = BIND_RENDER_TARGET;
    RefCntAutoPtr<ITexture> rt;
    device->CreateTexture(rt_desc, nullptr, &rt);

    TextureDesc staging_desc = rt_desc;
    staging_desc.BindFlags = BIND_NONE;
    staging_desc.Usage = USAGE_STAGING;
    staging_desc.CPUAccessFlags = CPU_ACCESS_READ;
    RefCntAutoPtr<ITexture> staging;
    device->CreateTexture(staging_desc, nullptr, &staging);

    BufferDesc cb_desc;
    cb_desc.Name = "probe params";
    cb_desc.Size = sizeof(ProbeParams);
    cb_desc.Usage = USAGE_DYNAMIC;
    cb_desc.BindFlags = BIND_UNIFORM_BUFFER;
    cb_desc.CPUAccessFlags = CPU_ACCESS_WRITE;
    RefCntAutoPtr<IBuffer> cb;
    device->CreateBuffer(cb_desc, nullptr, &cb);

    // 比较采样器：`LESS`（与 D3D/VK 的阴影惯例一致）；过滤必须是 COMPARISON_* 之一。
    SamplerDesc cmp_desc;
    cmp_desc.MinFilter = FILTER_TYPE_COMPARISON_LINEAR;
    cmp_desc.MagFilter = FILTER_TYPE_COMPARISON_LINEAR;
    cmp_desc.MipFilter = FILTER_TYPE_COMPARISON_LINEAR;
    cmp_desc.AddressU = TEXTURE_ADDRESS_CLAMP;
    cmp_desc.AddressV = TEXTURE_ADDRESS_CLAMP;
    cmp_desc.AddressW = TEXTURE_ADDRESS_CLAMP;
    cmp_desc.ComparisonFunc = COMPARISON_FUNC_LESS;
    RefCntAutoPtr<ISampler> cmp_sampler;
    device->CreateSampler(cmp_desc, &cmp_sampler);

    auto sample_ps = make_shader(device, k_sample_ps, SHADER_TYPE_PIXEL, "main");
    GraphicsPipelineStateCreateInfo sample_ci;
    sample_ci.PSODesc.Name = "probe compare sample PSO";
    // ⚠️ 必须**先存成具名变量**：`pVS = make_shader(...)` 会让临时 `RefCntAutoPtr` 在语句结束时析构，
    // PSO 拿到的是**悬垂指针** ⇒ CreateGraphicsPipelineState 直接 AV（探针实测踩到）。
    auto sample_vs = make_shader(device, k_depth_vs, SHADER_TYPE_VERTEX, "main");
    sample_ci.pVS = sample_vs;
    sample_ci.pPS = sample_ps;
    sample_ci.GraphicsPipeline.NumRenderTargets = 1;
    sample_ci.GraphicsPipeline.RTVFormats[0] = TEX_FORMAT_RGBA8_UNORM;
    sample_ci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    sample_ci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    sample_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    sample_ci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;

    // ⚠️ DG 会把"没在 layout 里声明"的资源判成**静态资源**，静态资源**不在 SRB 里**
    // （`GetVariableByName` 返回 null —— 探针实测踩到）。显式声明成 MUTABLE 才能逐帧绑定。
    // 采样器更省的做法是 **immutable**（烘焙进 PSO）：连绑定都省了，且与"阴影图 sampler 帧级固定"
    // 的设计一致（评估页 §5-2：GL 端 comparison sampler 本来就不受材质控制）。
    ShaderResourceVariableDesc sample_vars[] = {
        {SHADER_TYPE_PIXEL, "ProbeParams", SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {SHADER_TYPE_PIXEL, "g_shadow", SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
    };
    ImmutableSamplerDesc sample_samplers[] = {
        {SHADER_TYPE_PIXEL, "g_shadow_sampler", cmp_desc},
    };
    sample_ci.PSODesc.ResourceLayout.Variables = sample_vars;
    sample_ci.PSODesc.ResourceLayout.NumVariables = _countof(sample_vars);
    sample_ci.PSODesc.ResourceLayout.ImmutableSamplers = sample_samplers;
    sample_ci.PSODesc.ResourceLayout.NumImmutableSamplers = _countof(sample_samplers);
    RefCntAutoPtr<IPipelineState> sample_pso;
    device->CreateGraphicsPipelineState(sample_ci, &sample_pso);

    RefCntAutoPtr<IShaderResourceBinding> srb;
    if (sample_pso)
    {
        sample_pso->CreateShaderResourceBinding(&srb, true);
        // 逐项判空：DG 里变量名写错/被优化掉时 `GetVariableByName` 返回 null，
        // 直接 `->Set` 就是 AV（探针自己先炸，测不到要测的东西）。
        const auto set_var = [&](const char* name, IDeviceObject* object) -> bool {
            auto* var = srb->GetVariableByName(SHADER_TYPE_PIXEL, name);
            if (var == nullptr || object == nullptr)
            {
                std::printf("[probe] !! 绑定失败：%s（var=%p, obj=%p）\n", name,
                            static_cast<void*>(var), static_cast<void*>(object));
                return false;
            }
            var->Set(object);
            return true;
        };
        if (!set_var("g_shadow", depth->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE))
            || !set_var("ProbeParams", cb))
        {
            sample_ci.PSODesc.Name = "probe compare sample PSO (SRB 绑定不完整)";
        }
    }

    const auto render_with_ref = [&](float ref) -> int {
        ProbeParams params{{static_cast<float>(k_rt_size), static_cast<float>(k_rt_size)}, ref, 0.0f};
        void* mapped = nullptr;
        context->MapBuffer(cb, MAP_WRITE, MAP_FLAG_DISCARD, mapped);
        if (mapped != nullptr)
        {
            std::memcpy(mapped, &params, sizeof(params));
            context->UnmapBuffer(cb, MAP_WRITE);
        }
        auto* rtv = rt->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
        context->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        context->SetPipelineState(sample_pso);
        context->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        DrawAttribs draw;
        draw.NumVertices = 3;
        draw.Flags = DRAW_FLAG_VERIFY_ALL;
        context->Draw(draw);
        context->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        return read_pixel(context, rt, staging);
    };

    // ---- P2：比较必须**随参考值变化**（深度 0.5；LESS ⇒ ref=0.6 失败、ref=0.4 通过）----
    const int red_fail = render_with_ref(0.6f); // 期望 0（比较失败 ⇒ r=0）
    const int red_pass = render_with_ref(0.4f); // 期望 255（比较通过 ⇒ r=255）
    const bool p2_ok = (red_fail == 0 && red_pass == 255);
    std::printf("[probe] P2 比较采样器（depth=0.5, LESS）: %s（ref=0.6 -> r=%d，ref=0.4 -> r=%d）\n",
                p2_ok ? "ok" : "fail", red_fail, red_pass);

    // ---- P3：DSV → SRV → 再作 DSV（VK/D3D12 的状态转换）----
    bool p3_ok = false;
    if (p1_ok && p2_ok)
    {
        auto* dsv = depth->GetDefaultView(TEXTURE_VIEW_DEPTH_STENCIL);
        context->SetRenderTargets(0, nullptr, dsv, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        context->ClearDepthStencil(dsv, CLEAR_DEPTH_FLAG, 1.0f, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        context->SetPipelineState(depth_pso);
        DrawAttribs draw;
        draw.NumVertices = 3;
        draw.Flags = DRAW_FLAG_VERIFY_ALL;
        context->Draw(draw);
        context->SetRenderTargets(0, nullptr, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        const int again = render_with_ref(0.4f);
        p3_ok = (again == 255);
    }
    std::printf("[probe] P3 深度靶 DSV->SRV->DSV 复用: %s\n", p3_ok ? "ok" : "fail");

    context->WaitForIdle();
    glfwDestroyWindow(window);
    glfwTerminate();

    const bool all_ok = p1_ok && p2_ok && p3_ok;
    std::printf("[probe] 结论：%s\n", all_ok ? "all ok" : "有 fail");
    return all_ok ? 0 : 1;
}
