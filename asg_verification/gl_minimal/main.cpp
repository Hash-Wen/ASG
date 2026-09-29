// 多后端最小验证示例：对照 DG 官方 Tutorial01_HelloTriangle，用「程序化三角形」验证
// Diligent 在 D3D11 / D3D12 / OpenGL / Vulkan 四后端下的最小绘制链路。
//
// 目的：独立于 asg backend，直接用 DG 官方写法建 GLFW 窗口 + 指定后端的设备/交换链，
// 用 VS 里 SV_VertexID 程序化生成的三角形（无顶点缓冲、无 MVP、无纹理）渲染。
// 若某后端下能正常显示彩色三角形，说明该 DG 后端链路本身正常，问题在 asg backend；
// 若也不显示，说明该后端或环境有更基础的问题。
//
// 用法（对齐 DG 官方 SampleBase 的 -m 命令行参数）：
//   gl_minimal                # 默认 OpenGL（保持历史行为）
//   gl_minimal -m d3d11
//   gl_minimal -m d3d12
//   gl_minimal -m gl
//   gl_minimal -m vk
//
// 对照重点：设备/交换链创建四个分支与官方 SampleApp::InitializeDiligentEngine 逐分支
// 一致；着色器/管线/顶点缓冲/绘制部分与 Tutorial01 几乎逐行一致，是最小的、
// DG 官方验证过的多后端用例。

#include <cstdio>
#include <cstring>

// GLFW
#include <GLFW/glfw3.h>
// 需要 glfwGetWin32Window 取原生 HWND（Windows）
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

// Diligent：内部私有引用（本示例直接测试 DG，不走 asg 的 DgContext 封装）
#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/PipelineState.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/Shader.h"
#include "Graphics/GraphicsEngine/interface/SwapChain.h"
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

// 顶点着色器：从顶点缓冲读取 position/uv/color（与 asg record_traversal 完全相同），
// 经 UBO 中的 MVP 变换，验证多后端三缓冲 VAO + UV 绑定。
const char* k_vs_source = R"(
cbuffer SceneAttribs
{
    float4x4 g_mvp;
};

struct VSInput
{
    float3 pos   : ATTRIB0;
    float2 uv    : ATTRIB1;
    float3 color : ATTRIB2;
};

struct PSInput
{
    float4 pos   : SV_Position;
    float2 uv    : TEXCOORD0;
    float3 color : COLOR0;
};

void main(in VSInput vs_input, out PSInput ps_output)
{
    ps_output.pos   = mul(g_mvp, float4(vs_input.pos, 1.0));
    ps_output.uv    = vs_input.uv;
    ps_output.color = vs_input.color;
}
)";

// 像素着色器：采样纹理并乘顶点颜色（与 asg record_traversal 完全相同）。
const char* k_ps_source = R"(
Texture2D    g_tex;
SamplerState g_tex_sampler;

struct PSInput
{
    float4 pos   : SV_Position;
    float2 uv    : TEXCOORD0;
    float3 color : COLOR0;
};

struct PSOutput
{
    float4 color : SV_Target;
};

void main(in PSInput ps_input, out PSOutput ps_output)
{
    ps_output.color = g_tex.Sample(g_tex_sampler, ps_input.uv) * float4(ps_input.color.rgb, 1.0);
}
)";

// 渲染后端（对齐 DG 官方 RENDER_DEVICE_TYPE，仅取四后端）。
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

// 解析命令行后端参数（对齐官方 -m d3d11/d3d12/gl/vk）。默认 OpenGL。
Backend parse_backend(int argc, const char* const* argv)
{
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::strcmp(argv[i], "-m") == 0 || std::strcmp(argv[i], "--mode") == 0)
        {
            const char* mode = argv[i + 1];
            if (std::strcmp(mode, "d3d11") == 0)
            {
                return Backend::D3D11;
            }
            if (std::strcmp(mode, "d3d12") == 0)
            {
                return Backend::D3D12;
            }
            if (std::strcmp(mode, "vk") == 0 || std::strcmp(mode, "vulkan") == 0)
            {
                return Backend::Vulkan;
            }
            // "gl" 及其他一律回退 OpenGL
            return Backend::OpenGL;
        }
    }
    return Backend::OpenGL;
}

// 创建指定后端的 DG 设备/上下文/交换链。
// 四个分支与官方 SampleApp::InitializeDiligentEngine 逐分支一致（仅精简适配器选择）。
bool create_device_and_swap_chain(Backend backend, void* native_window, int width, int height,
                                  RefCntAutoPtr<IRenderDevice>& device, RefCntAutoPtr<IDeviceContext>& context,
                                  RefCntAutoPtr<ISwapChain>& swap_chain)
{
    SwapChainDesc sc_desc;
    sc_desc.Width = static_cast<Uint32>(width);
    sc_desc.Height = static_cast<Uint32>(height);
    // 跨四后端用 sRGB 表面（2026-09 背景色一致化修复）：与 asg render_engine 同步，
    // 保证 GL 与 D3D/VK 显示路径一致。详情见 docs/troubleshooting/gl_backend.md §8.2。
    sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM_SRGB;

    NativeWindow native_window_wrapper{native_window};

    switch (backend)
    {
        case Backend::D3D11:
        {
            auto* factory = GetEngineFactoryD3D11();
            if (factory == nullptr)
            {
                std::printf("[gl_minimal] GetEngineFactoryD3D11 failed\n");
                return false;
            }

            EngineD3D11CreateInfo engine_ci;
            engine_ci.GraphicsAPIVersion = {11, 0}; // 对齐官方：指定 feature level 11

            factory->CreateDeviceAndContextsD3D11(engine_ci, &device, &context);
            if (!device || !context)
            {
                std::printf("[gl_minimal] CreateDeviceAndContextsD3D11 failed\n");
                return false;
            }

            factory->CreateSwapChainD3D11(device, context, sc_desc, FullScreenModeDesc{}, native_window_wrapper, &swap_chain);
            return swap_chain != nullptr;
        }

        case Backend::D3D12:
        {
            auto* factory = GetEngineFactoryD3D12();
            if (factory == nullptr)
            {
                std::printf("[gl_minimal] GetEngineFactoryD3D12 failed\n");
                return false;
            }
            // 对齐官方：显式加载 D3D12 运行时
            if (!factory->LoadD3D12())
            {
                std::printf("[gl_minimal] LoadD3D12 failed\n");
                return false;
            }

            EngineD3D12CreateInfo engine_ci;
            engine_ci.GraphicsAPIVersion = {11, 0}; // 对齐官方：指定 feature level 11

            factory->CreateDeviceAndContextsD3D12(engine_ci, &device, &context);
            if (!device || !context)
            {
                std::printf("[gl_minimal] CreateDeviceAndContextsD3D12 failed\n");
                return false;
            }

            factory->CreateSwapChainD3D12(device, context, sc_desc, FullScreenModeDesc{}, native_window_wrapper, &swap_chain);
            return swap_chain != nullptr;
        }

        case Backend::OpenGL:
        {
            auto* factory = GetEngineFactoryOpenGL();
            if (factory == nullptr)
            {
                std::printf("[gl_minimal] GetEngineFactoryOpenGL failed\n");
                return false;
            }

            EngineGLCreateInfo engine_ci;
            engine_ci.Window = native_window_wrapper;
            // 启用 separable shader objects：native GLSL 的 UBO 反射与绑定依赖此特性。
            engine_ci.Features.SeparablePrograms = DEVICE_FEATURE_STATE_ENABLED;

            factory->CreateDeviceAndSwapChainGL(engine_ci, &device, &context, sc_desc, &swap_chain);
            return device && context && swap_chain;
        }

        case Backend::Vulkan:
        {
            auto* factory = GetEngineFactoryVk();
            if (factory == nullptr)
            {
                std::printf("[gl_minimal] GetEngineFactoryVk failed\n");
                return false;
            }

            EngineVkCreateInfo engine_ci;

            factory->CreateDeviceAndContextsVk(engine_ci, &device, &context);
            if (!device || !context)
            {
                std::printf("[gl_minimal] CreateDeviceAndContextsVk failed\n");
                return false;
            }

            // Vulkan 交换链签名无 FullScreenModeDesc（对齐官方）
            factory->CreateSwapChainVk(device, context, sc_desc, native_window_wrapper, &swap_chain);
            return swap_chain != nullptr;
        }
    }
    return false;
}

} // namespace

int main(int argc, char* argv[])
{
    const auto backend = parse_backend(argc, argv);

    // 1) GLFW 窗口（各后端均需原生窗口句柄）。
    if (!glfwInit())
    {
        std::printf("[gl_minimal] glfwInit failed\n");
        return 1;
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE); // 先隐藏，渲染首帧后再显示
    // 关键：各后端（含 OpenGL）都由 DG 自己管理像素格式/surface，窗口必须用
    // GLFW_NO_API 创建（不带 GL 上下文），否则 DC 已被 GLFW 设置过像素格式，
    // DG 的 SetPixelFormat 失败。D3D11/12/Vulkan 同理，DG 自己建 surface。
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    GLFWwindow* window = glfwCreateWindow(1280, 720, "GL Minimal (Tutorial01)", nullptr, nullptr);
    if (!window)
    {
        std::printf("[gl_minimal] glfwCreateWindow failed\n");
        glfwTerminate();
        return 1;
    }

    // 2) 创建指定后端的 DG 设备与交换链（对照 render_engine.cpp 各 create_*）。
    // 关键：DG 的 NativeWindow 需要原生 HWND，必须用 glfwGetWin32Window 从
    // GLFWwindow* 取得，不能直接传 GLFWwindow*（否则 ChoosePixelFormat 失败
    // → "Invalid Pixel Format"）。
    RefCntAutoPtr<IRenderDevice> device;
    RefCntAutoPtr<IDeviceContext> context;
    RefCntAutoPtr<ISwapChain> swap_chain;

    if (!create_device_and_swap_chain(backend, glfwGetWin32Window(window), 1280, 720, device, context, swap_chain))
    {
        std::printf("[gl_minimal] create device/swap chain failed for backend=%s\n", backend_name(backend));
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }
    std::printf("[gl_minimal] device created OK (backend=%s)\n", backend_name(backend));

    // 3) 创建 PSO（Tutorial01 无资源变量，纯程序化三角形）。
    GraphicsPipelineStateCreateInfo pso_ci;
    pso_ci.PSODesc.Name = "GL Minimal triangle PSO";
    pso_ci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pso_ci.GraphicsPipeline.NumRenderTargets = 1;
    pso_ci.GraphicsPipeline.RTVFormats[0] = swap_chain->GetDesc().ColorBufferFormat;
    pso_ci.GraphicsPipeline.DSVFormat = swap_chain->GetDesc().DepthBufferFormat;
    pso_ci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    pso_ci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;

    // 输入布局：ATTRIB0 position（slot0）/ ATTRIB1 uv（slot1）/ ATTRIB2 color（slot2），
    // 三独立缓冲，与 asg record_traversal 完全相同。
    const LayoutElement layout[] = {
        LayoutElement{0, 0, 3, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, LAYOUT_ELEMENT_AUTO_STRIDE},
        LayoutElement{1, 1, 2, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, LAYOUT_ELEMENT_AUTO_STRIDE},
        LayoutElement{2, 2, 3, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, LAYOUT_ELEMENT_AUTO_STRIDE},
    };
    pso_ci.GraphicsPipeline.InputLayout =
        InputLayoutDesc{layout, sizeof(layout) / sizeof(layout[0])};

    ShaderCreateInfo shader_ci;
    shader_ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    shader_ci.Desc.UseCombinedTextureSamplers = true; // GL 后端要求

    shader_ci.Desc.ShaderType = SHADER_TYPE_VERTEX;
    shader_ci.Desc.Name = "GL minimal VS";
    shader_ci.EntryPoint = "main";
    shader_ci.Source = k_vs_source;
    RefCntAutoPtr<IShader> vs;
    device->CreateShader(shader_ci, &vs);
    if (!vs)
    {
        std::printf("[gl_minimal] CreateShader VS failed\n");
        return 1;
    }

    shader_ci.Desc.ShaderType = SHADER_TYPE_PIXEL;
    shader_ci.Desc.Name = "GL minimal PS";
    shader_ci.Source = k_ps_source;
    RefCntAutoPtr<IShader> ps;
    device->CreateShader(shader_ci, &ps);
    if (!ps)
    {
        std::printf("[gl_minimal] CreateShader PS failed\n");
        return 1;
    }

    // 资源变量：MVP（DYNAMIC）+ 纹理（MUTABLE，与 asg record_traversal 相同）。
    const ShaderResourceVariableDesc variables[] = {
        {SHADER_TYPE_VERTEX, "SceneAttribs", SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
        {SHADER_TYPE_PIXEL, "g_tex", SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
    };
    // 默认线性采样器：immutable，combined sampler 下 SamplerOrTextureName 填纹理名。
    SamplerDesc linear_sampler_desc;
    linear_sampler_desc.MinFilter = FILTER_TYPE_LINEAR;
    linear_sampler_desc.MagFilter = FILTER_TYPE_LINEAR;
    linear_sampler_desc.MipFilter = FILTER_TYPE_LINEAR;
    linear_sampler_desc.AddressU = TEXTURE_ADDRESS_CLAMP;
    linear_sampler_desc.AddressV = TEXTURE_ADDRESS_CLAMP;
    linear_sampler_desc.AddressW = TEXTURE_ADDRESS_CLAMP;
    const ImmutableSamplerDesc immutable_samplers[] = {
        {SHADER_TYPE_PIXEL, "g_tex", linear_sampler_desc},
    };
    pso_ci.PSODesc.ResourceLayout.Variables = variables;
    pso_ci.PSODesc.ResourceLayout.NumVariables = 2;
    pso_ci.PSODesc.ResourceLayout.ImmutableSamplers = immutable_samplers;
    pso_ci.PSODesc.ResourceLayout.NumImmutableSamplers = 1;

    pso_ci.pVS = vs;
    pso_ci.pPS = ps;
    RefCntAutoPtr<IPipelineState> pso;
    device->CreateGraphicsPipelineState(pso_ci, &pso);
    if (!pso)
    {
        std::printf("[gl_minimal] CreateGraphicsPipelineState failed\n");
        return 1;
    }
    std::printf("[gl_minimal] PSO created OK\n");

    // 创建 MVP UBO（16 float，DYNAMIC 每帧 Map 更新）+ SRB 绑定。
    BufferDesc mvp_bd;
    mvp_bd.Name = "GL Minimal MVP";
    mvp_bd.Size = 16 * sizeof(float);
    mvp_bd.Usage = USAGE_DYNAMIC;
    mvp_bd.BindFlags = BIND_UNIFORM_BUFFER;
    mvp_bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    RefCntAutoPtr<IBuffer> mvp_buffer;
    device->CreateBuffer(mvp_bd, nullptr, &mvp_buffer);
    if (!mvp_buffer)
    {
        std::printf("[gl_minimal] CreateBuffer MVP failed\n");
        return 1;
    }

    RefCntAutoPtr<IShaderResourceBinding> srb;
    pso->CreateShaderResourceBinding(&srb, true);
    if (!srb)
    {
        std::printf("[gl_minimal] CreateSRB failed\n");
        return 1;
    }
    auto* mvp_var = srb->GetVariableByName(SHADER_TYPE_VERTEX, "SceneAttribs");
    if (!mvp_var)
    {
        std::printf("[gl_minimal] GetVariableByName SceneAttribs failed\n");
        return 1;
    }
    mvp_var->Set(mvp_buffer);
    std::printf("[gl_minimal] MVP buffer + SRB created OK\n");

    // 创建白色 1×1 兜底纹理 + SRV，绑定到 g_tex（与 asg record_traversal 相同）。
    const uint8_t white_pixel[4] = {255, 255, 255, 255};
    TextureDesc tex_desc;
    tex_desc.Name = "GL Minimal WhiteTexture";
    tex_desc.Type = RESOURCE_DIM_TEX_2D;
    tex_desc.Width = 1;
    tex_desc.Height = 1;
    tex_desc.ArraySize = 1;
    tex_desc.Format = TEX_FORMAT_RGBA8_UNORM;
    tex_desc.BindFlags = BIND_SHADER_RESOURCE;
    TextureData tex_data;
    TextureSubResData sub_res;
    sub_res.pData = white_pixel;
    sub_res.Stride = 4;
    tex_data.NumSubresources = 1;
    tex_data.pSubResources = &sub_res;
    RefCntAutoPtr<ITexture> white_tex;
    device->CreateTexture(tex_desc, &tex_data, &white_tex);
    if (!white_tex)
    {
        std::printf("[gl_minimal] CreateTexture white failed\n");
        return 1;
    }
    RefCntAutoPtr<ITextureView> white_srv(white_tex->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
    if (!white_srv)
    {
        std::printf("[gl_minimal] GetDefaultView white SRV failed\n");
        return 1;
    }
    auto* tex_var = srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_tex");
    if (!tex_var)
    {
        std::printf("[gl_minimal] GetVariableByName g_tex failed\n");
        return 1;
    }
    tex_var->Set(white_srv);
    std::printf("[gl_minimal] white texture + g_tex bound OK\n");

    // 3.5) 创建顶点缓冲（position/color 分离，USAGE_IMMUTABLE 一次上传）。
    // 顶点坐标与颜色与之前程序化版一致，验证顶点属性绑定。
    const float positions[] = {
        -0.5f, -0.5f, 0.0f,
         0.0f,  0.5f, 0.0f,
         0.5f, -0.5f, 0.0f,
    };
    const float colors[] = {
        1.0f, 0.0f, 0.0f, // red
        0.0f, 1.0f, 0.0f, // green
        0.0f, 0.0f, 1.0f, // blue
    };
    // UV：全 0（模拟 asg 无 UV 几何用 zero_uv_buffer 兜底）。
    const float uvs[] = {
        0.0f, 0.0f,
        0.0f, 0.0f,
        0.0f, 0.0f,
    };

    BufferDesc pos_bd;
    pos_bd.Name = "GL Minimal PositionBuffer";
    pos_bd.Size = sizeof(positions);
    pos_bd.Usage = USAGE_IMMUTABLE;
    pos_bd.BindFlags = BIND_VERTEX_BUFFER;
    BufferData pos_data;
    pos_data.pData = positions;
    pos_data.DataSize = sizeof(positions);
    RefCntAutoPtr<IBuffer> pos_buffer;
    device->CreateBuffer(pos_bd, &pos_data, &pos_buffer);
    if (!pos_buffer)
    {
        std::printf("[gl_minimal] CreateBuffer position failed\n");
        return 1;
    }

    BufferDesc col_bd;
    col_bd.Name = "GL Minimal ColorBuffer";
    col_bd.Size = sizeof(colors);
    col_bd.Usage = USAGE_IMMUTABLE;
    col_bd.BindFlags = BIND_VERTEX_BUFFER;
    BufferData col_data;
    col_data.pData = colors;
    col_data.DataSize = sizeof(colors);
    RefCntAutoPtr<IBuffer> col_buffer;
    device->CreateBuffer(col_bd, &col_data, &col_buffer);
    if (!col_buffer)
    {
        std::printf("[gl_minimal] CreateBuffer color failed\n");
        return 1;
    }

    BufferDesc uv_bd;
    uv_bd.Name = "GL Minimal UvBuffer";
    uv_bd.Size = sizeof(uvs);
    uv_bd.Usage = USAGE_IMMUTABLE;
    uv_bd.BindFlags = BIND_VERTEX_BUFFER;
    BufferData uv_data;
    uv_data.pData = uvs;
    uv_data.DataSize = sizeof(uvs);
    RefCntAutoPtr<IBuffer> uv_buffer;
    device->CreateBuffer(uv_bd, &uv_data, &uv_buffer);
    if (!uv_buffer)
    {
        std::printf("[gl_minimal] CreateBuffer uv failed\n");
        return 1;
    }
    std::printf("[gl_minimal] vertex buffers created OK\n");

    glfwShowWindow(window); // GLFW_VISIBLE=FALSE 创建，初始化完成后显示

    // 4) 渲染循环（对照 Tutorial01::Render）。
    int frame = 0;
    while (!glfwWindowShouldClose(window))
    {
        glfwPollEvents();

        // 各后端都要求：Clear/Draw 前必须先绑定渲染目标（对照 asg record_traversal
        // 里 SetRenderTargets 的做法）。Tutorial01 的 SampleBase 在基类统一处理了这步。
        // 注意：PSO 声明的 DSVFormat 取交换链 DepthBufferFormat（D32_FLOAT），Vulkan
        // 要求绑定 DSV 与 PSO 深度格式严格精确匹配，故此处必须绑定交换链的 DSV 而非
        // nullptr——绑定空 DSV 会让 Vulkan 报 "Active render pass is incompatible with PSO"。
        auto* rtv = swap_chain->GetCurrentBackBufferRTV();
        auto* dsv = swap_chain->GetDepthBufferDSV();
        context->SetRenderTargets(1, &rtv, dsv, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        const float clear_color[] = {0.35f, 0.35f, 0.35f, 1.0f};
        context->ClearRenderTarget(rtv, clear_color, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

        context->SetPipelineState(pso);

        // 更新 MVP：使用与 asg 完全相同的「真实透视 MVP」= perspective × lookAt
        //（列主序，反深度，Y 不翻转 +f）。对照 asg record_traversal.cpp 的
        // Camera 提取逻辑：
        //   - projection: perspective(60°, 16/9, 0.1, 100)（反深度，Y 不翻转 +f）
        //   - view:       lookAt(eye=(0,0,2), center=(0,0,0), up=(0,1,0))
        //   - MVP = projection * view（mat4 列主序乘法）
        // 顶点 z=0，相机在 (0,0,2) 看原点，三角形应在视野中心、尖端朝上。
        {
            // 数学常量（与 maths/transform.h 的 perspective/lookAt 逐项一致）。
            const float fovy = 3.14159265f / 3.0f; // 60°
            const float aspect = 16.0f / 9.0f;
            const float z_near = 0.1f;
            const float z_far = 100.0f;
            const float f = 1.0f / std::tan(fovy * 0.5f);
            const float r = 1.0f / (z_far - z_near);

            // 投影矩阵（列主序，反深度，Y 不翻转 +f）。
            const float proj[16] = {
                f / aspect, 0.0f, 0.0f, 0.0f,          // col0
                0.0f, f, 0.0f, 0.0f,                    // col1
                0.0f, 0.0f, z_near * r, -1.0f,          // col2
                0.0f, 0.0f, (z_far * z_near) * r, 0.0f, // col3
            };

            // lookAt(eye=(0,0,2), center=(0,0,0), up=(0,1,0))。
            // forward=normalize(center-eye)=(0,0,-1)，side=cross(fwd,up)=(1,0,0)，
            // u=cross(side,fwd)=(0,1,0)，故旋转部分为单位矩阵，仅平移 (-0,-0,-2)。
            // 列主序：平移量在「第3列」的 0/1/2 行，即 view[12]=tx, view[13]=ty, view[14]=tz。
            const float view[16] = {
                1.0f, 0.0f, 0.0f, 0.0f, // col0
                0.0f, 1.0f, 0.0f, 0.0f, // col1
                0.0f, 0.0f, 1.0f, 0.0f, // col2
                0.0f, 0.0f, -2.0f, 1.0f, // col3（tx=0, ty=0, tz=-2, 末行为1）
            };

            // MVP = proj * view（列主序：new[c][r] = Σ_k proj[k][r] * view[c][k]）。
            float mvp[16] = {};
            for (int c = 0; c < 4; ++c)
            {
                for (int rr = 0; rr < 4; ++rr)
                {
                    mvp[c * 4 + rr] = proj[0 * 4 + rr] * view[c * 4 + 0] +
                                      proj[1 * 4 + rr] * view[c * 4 + 1] +
                                      proj[2 * 4 + rr] * view[c * 4 + 2] +
                                      proj[3 * 4 + rr] * view[c * 4 + 3];
                }
            }

            MapHelper<float> mvp_map(context, mvp_buffer, MAP_WRITE, MAP_FLAG_DISCARD);
            if (mvp_map)
            {
                std::memcpy(mvp_map, mvp, sizeof(mvp));
            }
        }

        // 绑定纹理（MUTABLE 每次 Draw 前 Set，与 asg record_traversal 相同）。
        tex_var->Set(white_srv);

        // 提交着色器资源（MVP + 纹理）。
        context->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

        // 绑定顶点缓冲：slot0 position / slot1 uv / slot2 color（与输入布局对应）。
        IBuffer* vbs[] = {pos_buffer, uv_buffer, col_buffer};
        const Uint64 offsets[] = {0, 0, 0};
        context->SetVertexBuffers(0, 3, vbs, offsets, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                                  SET_VERTEX_BUFFERS_FLAG_NONE);

        DrawAttribs draw_attrs;
        draw_attrs.NumVertices = 3;
        context->Draw(draw_attrs);

        context->Flush();
        swap_chain->Present();

        // 渲染若干帧后打印一次（确认绘制已执行），避免刷屏。
        if (frame == 5)
        {
            std::printf("[gl_minimal] rendered frames OK (backend=%s)\n", backend_name(backend));
            std::fflush(stdout);
        }
        ++frame;
    }

    std::printf("[gl_minimal] exit (backend=%s)\n", backend_name(backend));
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
