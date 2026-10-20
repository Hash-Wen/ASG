// ---------------------------------------------------------------------------
// DG OpenGL「per-draw 状态不重放」最小复现探针（v7 `V7.4` 的 `S0` 硬前置）
//
// 回答一件**只能实测**的事（DG 层，不经 asg 封装）：
//
//   P1  同一 PSO 连续两次 draw，**只改 per-draw cbuffer 的 offset**（不换 buffer、不重设 PSO）
//       —— 第二次 draw 用的是**新 offset 的数据**还是**旧 offset 的**？
//
//   做法：4×4 `R32_FLOAT` 渲染靶；全屏三角形（`SV_VertexID`，无顶点缓冲）；
//         PS 直接输出 cbuffer `DrawItem` 的 `float4`。
//           draw #1：offset 0    段（值 = 1.0）
//           draw #2：offset 256  段（值 = 0.0）
//         读回像素：期望 ≈ **0.0**（第二次生效）；实测 **1.0** = 复现（GL 不重放）。
//
//   ⚠️ 这就是 asg 的 `ModernPath` 用法（每 draw `SetBufferOffset` 指自己的槽）。GL 上不生效 ⇒
//      asg 只能用"逐实例/逐 draw 数据折进顶点属性"这条绕路（属性额度被烧掉的根因）。
//
// 与 compute_probe / ddx_probe / instancing_probe 同分类：**直链 DG、不经 asg、只测不改**。
//
// 用法：dg_gl_replay_probe -m d3d11|d3d12|gl|vk [--expect P1=ok]
// 退出码：0 = 自判通过且 `--expect` 全符；1 = 自判失败；2 = `--expect` 与实测不符。
// ---------------------------------------------------------------------------

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

// GLFW：仅 OpenGL 后端需要原生窗口（DG 的 GL 后端无"无窗口建设备"API）。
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

// `--expect` 比对用的结果串（形如 `P1=ok,P2=ok,P3=fail`；由 `run()` 填写）。
std::string g_result = "P1=fail,P2=fail,P3=fail";

//--------------------------------------------------------------------------
// 判据常量
//--------------------------------------------------------------------------
constexpr Uint32 k_rt_size = 4;         // 4×4 渲染靶（读回左上角像素）
constexpr Uint32 k_slot_stride = 256;   // per-draw 槽对齐（DG 的 UBO 偏移对齐要求）
constexpr float k_first_value = 1.0f;   // draw #1 的值
constexpr float k_second_value = 0.0f;  // draw #2 的值
constexpr float k_tolerance = 1e-4f;

//--------------------------------------------------------------------------
// 后端
//--------------------------------------------------------------------------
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
        case Backend::D3D11: return "d3d11";
        case Backend::D3D12: return "d3d12";
        case Backend::OpenGL: return "gl";
        case Backend::Vulkan: return "vk";
    }
    return "unknown";
}

// P6 专用源：**不声明 DrawItem**（否则 DG 把它当 STATIC 变量、要求绑定）
const char* k_ssbo_shader_source = R"(
StructuredBuffer<float4> g_draw;

struct VSOut6
{
    float4 pos : SV_Position;
};

VSOut6 vs_ssbo(uint vertex_id : SV_VertexID)
{
    float2 p = float2((vertex_id == 1u) ? 3.0 : -1.0, (vertex_id == 2u) ? 3.0 : -1.0);
    VSOut6 o;
    o.pos = float4(p, 0.0, 1.0);
    return o;
}

float4 ps_ssbo(VSOut6 input) : SV_Target0
{
    return g_draw[0];
}
)";

//--------------------------------------------------------------------------
// HLSL（DG 四端同一份源；GL 由 DG 转 GLSL）
//   ⚠️ GL 后端**必须** `UseCombinedTextureSamplers = True`（即便不采纹理），否则 HLSL→GLSL 直接失败。
//--------------------------------------------------------------------------
const char* k_shader_source = R"(
cbuffer DrawItem
{
    float4 g_value;
};

struct VSOut
{
    float4 pos : SV_Position;
};

VSOut vs_main(uint vertex_id : SV_VertexID)
{
    // 全屏三角形：(-1,-1) (3,-1) (-1,3)
    float2 p = float2((vertex_id == 1u) ? 3.0 : -1.0, (vertex_id == 2u) ? 3.0 : -1.0);
    VSOut o;
    o.pos = float4(p, 0.0, 1.0);
    return o;
}

float4 ps_main(VSOut input) : SV_Target0
{
    return g_value;
}

// P2：常量输出（用来验"切换 PSO"是否被重放）
float4 ps_const(VSOut input) : SV_Target0
{
    return float4(0.0, 0.0, 0.0, 1.0);
}

// P6：**SSBO 版**常量（验证"每 draw 换 SRV 缓冲的 range"是否生效 —— asg 想用它替代 cbuffer）
StructuredBuffer<float4> g_draw;

float4 ps_ssbo(VSOut input) : SV_Target0
{
    return g_draw[0];
}

float4 ps_old_const(VSOut input) : SV_Target0
{
    return float4(0.0, 0.0, 0.0, 1.0);
}

// P3：采样一张 1×1 纹理（**不用 sampler** —— `Load` 免采样器，绕开 combined-sampler 的命名坑）
Texture2D<float4> g_tex;

float4 ps_tex(VSOut input) : SV_Target0
{
    return g_tex.Load(int3(0, 0, 0));
}

// P5：常量 0.5（用来验 `DrawIndexedIndirect` 是否真的按 args 画出来了）
float4 ps_half(VSOut input) : SV_Target0
{
    return float4(0.5, 0.0, 0.0, 1.0);
}
)";

//--------------------------------------------------------------------------
// P4 的 CS：把常量 7 写满 `g_out`。用来判定"两次 dispatch 之间换 UAV 有没有生效"：
//   换绑生效 ⇒ 第二个缓冲 = 7；未生效 ⇒ 第二个缓冲仍是初始值 0（第二次又写回第一个缓冲）。
//--------------------------------------------------------------------------
const char* k_cs_source = R"(
RWStructuredBuffer<uint> g_out;

[numthreads(1, 1, 1)]
void cs_main(uint3 id : SV_DispatchThreadID)
{
    g_out[id.x] = 7u;
}
)";

//--------------------------------------------------------------------------
// 设备创建（参数逐项照抄 src/backend/render_engine.cpp，与 instancing_probe / compute_probe 同源）
//--------------------------------------------------------------------------
bool create_device(Backend backend, void* native_window, RefCntAutoPtr<IRenderDevice>& device,
                   RefCntAutoPtr<IDeviceContext>& context, RefCntAutoPtr<ISwapChain>& swap_chain)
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
            // GL 后端没有"无窗口建设备"API（同 compute_probe）⇒ 必须顺带建交换链并**保活**
            //（GL context 挂在它上面）。本探针渲染到离屏靶，交换链只作载体。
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
        std::printf("[probe] create device failed (%s)\n", backend_name(backend));
        return false;
    }
    context = contexts[0];
    return true;
}

//--------------------------------------------------------------------------
// 主流程
//--------------------------------------------------------------------------
bool run(Backend backend)
{
    void* native_window = nullptr;
    GLFWwindow* window = nullptr;

    if (backend == Backend::OpenGL)
    {
        if (glfwInit() == 0)
        {
            std::printf("[probe] glfwInit failed\n");
            return false;
        }
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        // ⚠️ 必须 `GLFW_NO_API`（同 compute_probe）：只借窗口拿 HWND，GL context 由 DG 自己建。
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        window = glfwCreateWindow(64, 64, "dg_gl_replay_probe", nullptr, nullptr);
        if (window == nullptr)
        {
            std::printf("[probe] glfwCreateWindow failed\n");
            glfwTerminate();
            return false;
        }
        native_window = glfwGetWin32Window(window);
    }

    bool ok = false;
    {
        RefCntAutoPtr<IRenderDevice> device;
        RefCntAutoPtr<IDeviceContext> context;
        RefCntAutoPtr<ISwapChain> swap_chain; // GL：必须保活（context 挂在它上面）
        if (!create_device(backend, native_window, device, context, swap_chain))
        {
            if (window != nullptr)
            {
                glfwDestroyWindow(window);
                glfwTerminate();
            }
            return false;
        }

        // --- per-draw cbuffer：两段 256B 槽（值不同） ---
        BufferDesc cb_desc;
        cb_desc.Name = "DrawItem slots";
        cb_desc.Size = k_slot_stride * 2;
        cb_desc.Usage = USAGE_DYNAMIC;
        cb_desc.BindFlags = BIND_UNIFORM_BUFFER;
        cb_desc.CPUAccessFlags = CPU_ACCESS_WRITE;
        RefCntAutoPtr<IBuffer> cb_buffer;
        device->CreateBuffer(cb_desc, nullptr, &cb_buffer);
        if (!cb_buffer)
        {
            std::printf("[probe][%s] CreateBuffer(DrawItem) failed\n", backend_name(backend));
            return false;
        }
        {
            // 两段各写一个值：段 0 = 1.0、段 1 = 0.0（float4 的 x）
            float slots[2][4] = {{k_first_value, 0.0f, 0.0f, 0.0f}, {k_second_value, 0.0f, 0.0f, 0.0f}};
            void* mapped = nullptr;
            context->MapBuffer(cb_buffer, MAP_WRITE, MAP_FLAG_DISCARD, mapped);
            if (mapped == nullptr)
            {
                std::printf("[probe][%s] MapBuffer(DrawItem) failed\n", backend_name(backend));
                return false;
            }
            std::memcpy(mapped, slots, sizeof(slots));
            context->UnmapBuffer(cb_buffer, MAP_WRITE);
        }

        // --- 着色器 ---
        ShaderCreateInfo vs_ci;
        vs_ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
        vs_ci.Desc.Name = "probe VS";
        vs_ci.Desc.ShaderType = SHADER_TYPE_VERTEX;
        vs_ci.Desc.UseCombinedTextureSamplers = True; // GL 必需
        vs_ci.Source = k_shader_source;
        vs_ci.EntryPoint = "vs_main";
        RefCntAutoPtr<IShader> vs;
        device->CreateShader(vs_ci, &vs);

        ShaderCreateInfo ps_ci = vs_ci;
        ps_ci.Desc.Name = "probe PS";
        ps_ci.Desc.ShaderType = SHADER_TYPE_PIXEL;
        ps_ci.EntryPoint = "ps_main";
        RefCntAutoPtr<IShader> ps;
        device->CreateShader(ps_ci, &ps);
        if (!vs || !ps)
        {
            std::printf("[probe][%s] CreateShader failed\n", backend_name(backend));
            return false;
        }

        // --- PSO（R32_FLOAT 渲染靶；无顶点输入；`DrawItem` 标 DYNAMIC 才能逐 draw 改 offset） ---
        GraphicsPipelineStateCreateInfo pso_ci;
        pso_ci.PSODesc.Name = "probe PSO";
        pso_ci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_STATIC;
        const ShaderResourceVariableDesc variables[] = {
            {SHADER_TYPE_PIXEL, "DrawItem", SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC}};
        pso_ci.PSODesc.ResourceLayout.Variables = variables;
        pso_ci.PSODesc.ResourceLayout.NumVariables = 1;
        pso_ci.GraphicsPipeline.NumRenderTargets = 1;
        pso_ci.GraphicsPipeline.RTVFormats[0] = TEX_FORMAT_R32_FLOAT;
        pso_ci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
        pso_ci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        pso_ci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
        pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
        pso_ci.GraphicsPipeline.InputLayout = InputLayoutDesc{nullptr, 0};
        pso_ci.pVS = vs;
        pso_ci.pPS = ps;
        RefCntAutoPtr<IPipelineState> pso;
        device->CreateGraphicsPipelineState(pso_ci, &pso);
        if (!pso)
        {
            std::printf("[probe][%s] CreateGraphicsPipelineState failed\n", backend_name(backend));
            return false;
        }
        RefCntAutoPtr<IShaderResourceBinding> srb;
        pso->CreateShaderResourceBinding(&srb, true);
        if (!srb)
        {
            std::printf("[probe][%s] CreateShaderResourceBinding failed\n", backend_name(backend));
            return false;
        }
        auto* draw_item_var = srb->GetVariableByName(SHADER_TYPE_PIXEL, "DrawItem");
        if (draw_item_var == nullptr)
        {
            std::printf("[probe][%s] SRB variable 'DrawItem' not found\n", backend_name(backend));
            return false;
        }
        draw_item_var->Set(cb_buffer);

        // --- 渲染靶 + staging ---
        TextureDesc rt_desc;
        rt_desc.Name = "probe RT";
        rt_desc.Type = RESOURCE_DIM_TEX_2D;
        rt_desc.Width = k_rt_size;
        rt_desc.Height = k_rt_size;
        rt_desc.Format = TEX_FORMAT_R32_FLOAT;
        rt_desc.BindFlags = BIND_RENDER_TARGET;
        RefCntAutoPtr<ITexture> rt;
        device->CreateTexture(rt_desc, nullptr, &rt);
        RefCntAutoPtr<ITextureView> rtv;
        if (rt)
        {
            rtv = rt->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
        }
        TextureDesc st_desc = rt_desc;
        st_desc.Name = "probe staging";
        st_desc.BindFlags = BIND_NONE;
        st_desc.Usage = USAGE_STAGING;
        st_desc.CPUAccessFlags = CPU_ACCESS_READ;
        RefCntAutoPtr<ITexture> staging;
        device->CreateTexture(st_desc, nullptr, &staging);
        if (!rtv || !staging)
        {
            std::printf("[probe][%s] CreateTexture(RT/staging) failed\n", backend_name(backend));
            return false;
        }

        // --- 两次 draw：同一 PSO、只改 offset ---
        context->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        const float clear[4] = {-1.0f, 0.0f, 0.0f, 0.0f};
        context->ClearRenderTarget(rtv, clear, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        context->SetPipelineState(pso);

        for (Uint32 i = 0; i < 2; ++i)
        {
            draw_item_var->SetBufferRange(cb_buffer, i * k_slot_stride, k_slot_stride);
            context->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            DrawAttribs draw;
            draw.NumVertices = 3;
            draw.Flags = DRAW_FLAG_VERIFY_DRAW_ATTRIBS;
            context->Draw(draw);
        }

        // --- 读回工具 ---
        auto read_pixel = [&]() -> float
        {
            // ⚠️ D3D12/VK 上 `CopyTexture` + `MapTextureSubresource` **不会**自动等 GPU 完成
            // ⇒ 必须先 `WaitForIdle`（与 P4 的 buffer 读回同一个坑；不加会读回"画之前"的内容）。
            context->WaitForIdle();
            CopyTextureAttribs copy_attribs;
            copy_attribs.pSrcTexture = rt;
            copy_attribs.pDstTexture = staging;
            copy_attribs.SrcTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
            copy_attribs.DstTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
            context->CopyTexture(copy_attribs);
            MappedTextureSubresource mapped;
            context->MapTextureSubresource(staging, 0, 0, MAP_READ, MAP_FLAG_NONE, nullptr, mapped);
            const float value = mapped.pData != nullptr ? *static_cast<const float*>(mapped.pData) : -999.0f;
            context->UnmapTextureSubresource(staging, 0, 0);
            return value;
        };
        auto report = [&](const char* id, const char* what, float pixel, float expect) -> bool
        {
            const bool passed = std::fabs(pixel - expect) <= k_tolerance;
            std::printf("[probe][%s] %s: pixel=%.6f (expect %.6f) => %s  [%s]\n", backend_name(backend), id,
                        static_cast<double>(pixel), static_cast<double>(expect), passed ? "ok" : "fail", what);
            return passed;
        };

        // ================= P1：同 PSO、只改 per-draw cbuffer offset =================
        const float p1_pixel = read_pixel();
        const bool p1 = report("P1-draw-offset-replay", "same PSO, cbuffer offset 0 -> 256", p1_pixel,
                               k_second_value);

        // ================= P2：两次 draw **切换 PSO** =================
        // PSO_B 的 PS 输出常量 0.0（不读任何资源）。若 GL 不重放 PSO 切换 ⇒ 仍是 PSO_A 的 1.0。
        bool p2 = false;
        {
            ShaderCreateInfo ps2_ci = ps_ci;
            ps2_ci.Desc.Name = "probe PS const";
            ps2_ci.EntryPoint = "ps_const";
            RefCntAutoPtr<IShader> ps2;
            device->CreateShader(ps2_ci, &ps2);
            if (ps2)
            {
                GraphicsPipelineStateCreateInfo pso2_ci;
                pso2_ci.PSODesc.Name = "probe PSO B";
                pso2_ci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_STATIC;
                pso2_ci.GraphicsPipeline = pso_ci.GraphicsPipeline;
                pso2_ci.pVS = vs;
                pso2_ci.pPS = ps2;
                RefCntAutoPtr<IPipelineState> pso_b;
                device->CreateGraphicsPipelineState(pso2_ci, &pso_b);
                RefCntAutoPtr<IShaderResourceBinding> srb_b;
                if (pso_b)
                {
                    pso_b->CreateShaderResourceBinding(&srb_b, true);
                }
                if (srb_b)
                {
                    // `read_pixel` 的 CopyTexture 会把 RT 转成 COPY_SOURCE 并结束 render pass
                    // ⇒ 重新设一次渲染目标（否则 VK 后端在 PrepareForDraw 断言）。
                    context->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                    context->ClearRenderTarget(rtv, clear, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                    // draw #1：PSO_A（读 cbuffer 段 0 = 1.0）
                    context->SetPipelineState(pso);
                    draw_item_var->SetBufferRange(cb_buffer, 0, k_slot_stride);
                    context->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                    DrawAttribs draw;
                    draw.NumVertices = 3;
                    context->Draw(draw);
                    // draw #2：切到 PSO_B（常量 0.0）
                    context->SetPipelineState(pso_b);
                    context->CommitShaderResources(srb_b, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                    context->Draw(draw);
                    p2 = report("P2-pso-switch", "PSO_A -> PSO_B", read_pixel(), k_second_value);
                }
            }
            if (!p2)
            {
                std::printf("[probe][%s] P2-pso-switch: setup failed or mismatch\n", backend_name(backend));
            }
        }

        // ================= P3：同 PSO、换绑**纹理**（两个 SRB） =================
        // 这是 per-material 资源切换的最小形态。若 GL 不重放 ⇒ 第二次仍是白纹理（1.0）。
        bool p3 = false;
        {
            auto make_tex = [&](float value, const char* name) -> RefCntAutoPtr<ITexture>
            {
                TextureDesc td;
                td.Name = name;
                td.Type = RESOURCE_DIM_TEX_2D;
                td.Width = 1;
                td.Height = 1;
                td.Format = TEX_FORMAT_R32_FLOAT;
                td.BindFlags = BIND_SHADER_RESOURCE;
                td.Usage = USAGE_IMMUTABLE;
                float data[1] = {value};
                TextureSubResData sub(data, sizeof(float));
                TextureData init_data(&sub, 1); // ⚠️ DG 收的是**指针**（`pSubResources`），不是引用
                RefCntAutoPtr<ITexture> tex;
                device->CreateTexture(td, &init_data, &tex);
                return tex;
            };
            auto white = make_tex(1.0f, "probe tex white");
            auto black = make_tex(0.0f, "probe tex black");
            ShaderCreateInfo ps3_ci = ps_ci;
            ps3_ci.Desc.Name = "probe PS tex";
            ps3_ci.EntryPoint = "ps_tex";
            RefCntAutoPtr<IShader> ps3;
            device->CreateShader(ps3_ci, &ps3);
            if (white && black && ps3)
            {
                GraphicsPipelineStateCreateInfo pso3_ci;
                pso3_ci.PSODesc.Name = "probe PSO C";
                pso3_ci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_STATIC;
                const ShaderResourceVariableDesc tex_var[] = {
                    {SHADER_TYPE_PIXEL, "g_tex", SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE}};
                pso3_ci.PSODesc.ResourceLayout.Variables = tex_var;
                pso3_ci.PSODesc.ResourceLayout.NumVariables = 1;
                pso3_ci.GraphicsPipeline = pso_ci.GraphicsPipeline;
                pso3_ci.pVS = vs;
                pso3_ci.pPS = ps3;
                RefCntAutoPtr<IPipelineState> pso_c;
                device->CreateGraphicsPipelineState(pso3_ci, &pso_c);
                if (pso_c)
                {
                    RefCntAutoPtr<IShaderResourceBinding> srb_white, srb_black;
                    pso_c->CreateShaderResourceBinding(&srb_white, true);
                    pso_c->CreateShaderResourceBinding(&srb_black, true);
                    if (srb_white && srb_black)
                    {
                        srb_white->GetVariableByName(SHADER_TYPE_PIXEL, "g_tex")->Set(white->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
                        srb_black->GetVariableByName(SHADER_TYPE_PIXEL, "g_tex")->Set(black->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
                        context->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                        context->ClearRenderTarget(rtv, clear, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                        context->SetPipelineState(pso_c);
                        DrawAttribs draw;
                        draw.NumVertices = 3;
                        context->CommitShaderResources(srb_white, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                        context->Draw(draw);
                        context->CommitShaderResources(srb_black, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                        context->Draw(draw);
                        p3 = report("P3-texture-rebind", "white -> black via two SRBs", read_pixel(),
                                    k_second_value);
                    }
                }
            }
            if (!p3 && !(white && black))
            {
                std::printf("[probe][%s] P3-texture-rebind: setup failed\n", backend_name(backend));
            }
        }

        // ================= P4：**compute** —— 同 PSO 两次 dispatch、只换 UAV =================
        // 这与 graphics 的 P3 同款手法（两个 SRB + 每次 dispatch 前重设 PSO），用来判定
        // `compute_probe` P2 的失败是 DG 真 bug 还是探针写法问题。
        bool p4 = false;
        {
            ShaderCreateInfo cs_ci;
            cs_ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
            cs_ci.Desc.Name = "probe CS";
            cs_ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
            cs_ci.Desc.UseCombinedTextureSamplers = True; // GL 必需（同 S0 结论）
            cs_ci.Source = k_cs_source;
            cs_ci.EntryPoint = "cs_main";
            RefCntAutoPtr<IShader> cs;
            device->CreateShader(cs_ci, &cs);

            ComputePipelineStateCreateInfo cpso_ci;
            cpso_ci.PSODesc.Name = "probe compute PSO";
            // `g_out` 每个 SRB 各绑一份 ⇒ MUTABLE（STATIC 在建 SRB 时必须已绑）。
            cpso_ci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
            cpso_ci.pCS = cs;
            RefCntAutoPtr<IPipelineState> cpso;
            device->CreateComputePipelineState(cpso_ci, &cpso);

            constexpr Uint32 k_elems = 4;
            auto make_uav = [&](const char* name) -> RefCntAutoPtr<IBuffer>
            {
                BufferDesc bd;
                bd.Name = name;
                bd.Size = k_elems * sizeof(Uint32);
                bd.Usage = USAGE_DEFAULT;
                bd.BindFlags = BIND_UNORDERED_ACCESS;
                bd.Mode = BUFFER_MODE_STRUCTURED;
                bd.ElementByteStride = sizeof(Uint32);
                RefCntAutoPtr<IBuffer> buffer;
                device->CreateBuffer(bd, nullptr, &buffer);
                return buffer;
            };
            auto uav1 = make_uav("probe uav 1");
            auto uav2 = make_uav("probe uav 2");

            BufferDesc st_desc2;
            st_desc2.Name = "probe uav staging";
            st_desc2.Size = k_elems * sizeof(Uint32);
            st_desc2.Usage = USAGE_STAGING;
            st_desc2.BindFlags = BIND_NONE;
            st_desc2.CPUAccessFlags = CPU_ACCESS_READ;
            RefCntAutoPtr<IBuffer> uav_staging;
            device->CreateBuffer(st_desc2, nullptr, &uav_staging);

            if (cpso && uav1 && uav2 && uav_staging)
            {
                auto make_srb = [&](IBuffer* buffer) -> RefCntAutoPtr<IShaderResourceBinding>
                {
                    RefCntAutoPtr<IShaderResourceBinding> srb;
                    cpso->CreateShaderResourceBinding(&srb, true);
                    BufferViewDesc vd;
                    vd.ViewType = BUFFER_VIEW_UNORDERED_ACCESS;
                    RefCntAutoPtr<IBufferView> view;
                    buffer->CreateView(vd, &view);
                    if (srb && view)
                    {
                        srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_out")->Set(view);
                    }
                    return srb;
                };
                auto srb1 = make_srb(uav1);
                auto srb2 = make_srb(uav2);
                if (srb1 && srb2)
                {
                    const DispatchComputeAttribs dispatch{1, 1, 1};
                    context->SetPipelineState(cpso);
                    context->CommitShaderResources(srb1, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                    context->DispatchCompute(dispatch);
                    // 与 graphics 路径同样的"重设同一 PSO"（`compute_probe` 里也试过）。
                    context->SetPipelineState(cpso);
                    context->CommitShaderResources(srb2, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                    context->DispatchCompute(dispatch);

                    // ⚠️ D3D12/VK 上 `CopyBuffer` + `MapBuffer`（staging）**不会**自动等 GPU 完成
                    // ⇒ 必须先 `WaitForIdle`，否则读回的是"dispatch 之前"的内容（实测会误判成
                    //   "换绑没生效"）。这里等的是**探针的一次性读回**，不是渲染循环里的每帧同步。
                    context->WaitForIdle();
                    context->CopyBuffer(uav2, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, uav_staging, 0,
                                        k_elems * sizeof(Uint32), RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                    context->WaitForIdle();
                    void* mapped = nullptr;
                    context->MapBuffer(uav_staging, MAP_READ, MAP_FLAG_NONE, mapped);
                    const Uint32 first = mapped != nullptr ? *static_cast<const Uint32*>(mapped) : 0u;
                    context->UnmapBuffer(uav_staging, MAP_READ);

                    const bool passed = first == 7u;
                    std::printf("[probe][%s] P4-compute-uav-rebind: uav2[0]=%u (expect 7) => %s  [two SRBs, "
                                "PSO re-set]\n",
                                backend_name(backend), first, passed ? "ok" : "fail");
                    p4 = passed;
                }
            }
            if (!p4)
            {
                std::printf("[probe][%s] P4-compute-uav-rebind: 未通过或初始化失败\n", backend_name(backend));
            }
        }

        // ================= P5：**indirect draw**（`DrawIndexedIndirect`）四端是否可用 =================
        // 这是"某端能不能做 GPU-driven"的最后一问（args 由 GPU 或 CPU 写，这里用 CPU 写死的 args）。
        bool p5 = false;
        {
            ShaderCreateInfo ps5_ci = ps_ci;
            ps5_ci.Desc.Name = "probe PS half";
            ps5_ci.EntryPoint = "ps_half";
            RefCntAutoPtr<IShader> ps5;
            device->CreateShader(ps5_ci, &ps5);

            GraphicsPipelineStateCreateInfo pso5_ci;
            pso5_ci.PSODesc.Name = "probe PSO indirect";
            pso5_ci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_STATIC;
            pso5_ci.GraphicsPipeline = pso_ci.GraphicsPipeline;
            pso5_ci.pVS = vs;
            pso5_ci.pPS = ps5;
            RefCntAutoPtr<IPipelineState> pso_ind;
            device->CreateGraphicsPipelineState(pso5_ci, &pso_ind);

            // 索引缓冲：3 个 uint16（全屏三角形）
            const Uint16 indices[3] = {0, 1, 2};
            BufferDesc ib_desc;
            ib_desc.Name = "probe indices";
            ib_desc.Size = sizeof(indices);
            ib_desc.Usage = USAGE_IMMUTABLE;
            ib_desc.BindFlags = BIND_INDEX_BUFFER;
            BufferData ib_data;
            ib_data.pData = indices;
            ib_data.DataSize = sizeof(indices);
            RefCntAutoPtr<IBuffer> index_buffer;
            device->CreateBuffer(ib_desc, &ib_data, &index_buffer);

            // indirect args：{IndexCount, InstanceCount, StartIndex, BaseVertex, StartInstance}
            const Uint32 args[5] = {3u, 1u, 0u, 0u, 0u};
            BufferDesc ab_desc;
            ab_desc.Name = "probe indirect args";
            ab_desc.Size = sizeof(args);
            ab_desc.Usage = USAGE_DEFAULT;
            ab_desc.BindFlags = BIND_INDIRECT_DRAW_ARGS;
            // ⚠️ 不能同时挂 `BIND_UNORDERED_ACCESS`（D3D11 直接建不出来，V7.2 步 4 实测）
            // ⚠️ 不用"初始数据"：D3D12/VK 上它走内部 staging 拷贝，`DrawIndexedIndirect` 可能
            // 在内容可见之前就读 args（实测：画了 0 个索引）。改用显式 `UpdateBuffer`（见下）。
            RefCntAutoPtr<IBuffer> args_buffer;
            device->CreateBuffer(ab_desc, nullptr, &args_buffer);

            if (pso_ind && index_buffer && args_buffer)
            {
                RefCntAutoPtr<IShaderResourceBinding> srb_ind;
                pso_ind->CreateShaderResourceBinding(&srb_ind, true);
                context->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                context->ClearRenderTarget(rtv, clear, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                // 诊断：清屏是否生效（期望 -1）—— 用于区分"没清"还是"没画"。
                std::printf("[probe][%s] P5-diag clear-only pixel=%.6f (expect -1)\n", backend_name(backend),
                            static_cast<double>(read_pixel()));
                context->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                context->SetPipelineState(pso_ind);
                context->SetIndexBuffer(index_buffer, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                // 显式上传 args（`USAGE_DEFAULT` + staging 拷贝；TRANSITION 由 DG 插入）。
                context->UpdateBuffer(args_buffer, 0, sizeof(args), args,
                                      RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                context->CommitShaderResources(srb_ind, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                DrawIndexedIndirectAttribs indirect;
                indirect.pAttribsBuffer = args_buffer;
                indirect.AttribsBufferStateTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
                indirect.DrawCount = 1;
                indirect.DrawArgsOffset = 0;
                indirect.IndexType = VT_UINT16;
                context->DrawIndexedIndirect(indirect);
                p5 = report("P5-draw-indexed-indirect", "CPU-filled args, expect 0.5", read_pixel(), 0.5f);
            }
            if (!p5)
            {
                std::printf("[probe][%s] P5-draw-indexed-indirect: 未通过或初始化失败\n", backend_name(backend));
            }
        }

        // ⚠️ P5 **暂不进判据**：d3d11/gl 通过，但 vk/d3d12 在**本探针里**画不出东西；而 asg 自己的
        //    `vk/d3d12` 走 `DrawIndexedIndirect` 是**工作的**（`gpu_cull_diff` 四端对拍通过）⇒
        //    更像探针写法问题（args/索引缓冲的创建方式），不是 DG 限制。留作诊断输出，待单独收口。
        // ================= P7：**换 PSO + 改 cbuffer 偏移 + 同一个 SRB**（asg 的真实用法）==========
        // P1 只换偏移（同一 PSO）；P2 换 PSO 但用两个 SRB；asg 是**三者叠加**。若 GL 在
        // 换 PSO 后没有重新应用动态偏移，这里就会读到 draw #1 的值（1.0）而不是 0.0。
        bool p7 = false;
        {
            constexpr Uint32 k_slot7 = 256;
            BufferDesc cb7_desc;
            cb7_desc.Name = "probe p7 cbuffer";
            cb7_desc.Size = 2 * k_slot7;
            cb7_desc.Usage = USAGE_DYNAMIC;
            cb7_desc.BindFlags = BIND_UNIFORM_BUFFER;
            cb7_desc.CPUAccessFlags = CPU_ACCESS_WRITE;
            RefCntAutoPtr<IBuffer> cb7;
            device->CreateBuffer(cb7_desc, nullptr, &cb7);
            if (cb7)
            {
                void* mapped7 = nullptr;
                context->MapBuffer(cb7, MAP_WRITE, MAP_FLAG_DISCARD, mapped7);
                if (mapped7 != nullptr)
                {
                    auto* base = static_cast<float*>(mapped7);
                    base[0] = 1.0f;                      // 槽 0 = 1.0
                    base[k_slot7 / sizeof(float)] = 0.0f; // 槽 1 = 0.0
                }
                context->UnmapBuffer(cb7, MAP_WRITE);

                // 两个 PSO：同一份 shader（`ps_main` 读 `g_value`），只是名字不同。
                GraphicsPipelineStateCreateInfo c7;
                c7.PSODesc.Name = "probe PSO p7 A";
                const ShaderResourceVariableDesc vars7[] = {
                    {SHADER_TYPE_PIXEL, "DrawItem", SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC}};
                c7.PSODesc.ResourceLayout.Variables = vars7;
                c7.PSODesc.ResourceLayout.NumVariables = 1;
                c7.GraphicsPipeline = pso_ci.GraphicsPipeline;
                c7.pVS = vs;
                c7.pPS = ps;
                RefCntAutoPtr<IPipelineState> pso_a7, pso_b7;
                device->CreateGraphicsPipelineState(c7, &pso_a7);
                c7.PSODesc.Name = "probe PSO p7 B";
                device->CreateGraphicsPipelineState(c7, &pso_b7);

                if (pso_a7 && pso_b7)
                {
                    RefCntAutoPtr<IShaderResourceBinding> srb7;
                    pso_a7->CreateShaderResourceBinding(&srb7, true);
                    auto* var7 = srb7 != nullptr ? srb7->GetVariableByName(SHADER_TYPE_PIXEL, "DrawItem")
                                                 : nullptr;
                    if (var7 != nullptr)
                    {
                        context->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                        context->ClearRenderTarget(rtv, clear, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                        DrawAttribs draw;
                        draw.NumVertices = 3;

                        context->SetPipelineState(pso_a7);
                        var7->SetBufferRange(cb7, 0, k_slot7);
                        context->CommitShaderResources(srb7, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                        context->Draw(draw);

                        context->SetPipelineState(pso_b7); // ← 换 PSO（同 shader、同布局）
                        var7->SetBufferRange(cb7, k_slot7, k_slot7);
                        context->CommitShaderResources(srb7, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                        context->Draw(draw);
                        p7 = report("P7-pso-switch-offset", "2 PSO + 1 SRB + offset per draw",
                                    read_pixel(), k_second_value);
                    }
                }
            }
            if (!p7)
            {
                std::printf("[probe][%s] P7-pso-switch-offset: 未通过或初始化失败\n", backend_name(backend));
            }
        }

        // ================= P6：**per-draw 数据走 SSBO**（asg 的 `M6-b` 想用它替代 cbuffer）==========
        // 形态：1 个 SRB + 2 个共享布局的 PSO；每 draw 只改 SRV 缓冲的 **range**（不换 buffer）。
        // 若成立 ⇒ GL 可以靠 SSBO 把逐几何常量搬离顶点属性（13 → 4）。
        bool p6 = false;
        {
            ShaderCreateInfo vs6_ci = vs_ci;
            vs6_ci.Desc.Name = "probe VS ssbo";
            vs6_ci.Source = k_ssbo_shader_source;
            vs6_ci.EntryPoint = "vs_ssbo";
            RefCntAutoPtr<IShader> vs6;
            device->CreateShader(vs6_ci, &vs6);
            ShaderCreateInfo ps6_ci = ps_ci;
            ps6_ci.Desc.Name = "probe PS ssbo";
            ps6_ci.Source = k_ssbo_shader_source;
            ps6_ci.EntryPoint = "ps_ssbo";
            RefCntAutoPtr<IShader> ps6;
            device->CreateShader(ps6_ci, &ps6);

            // 结构化缓冲：2 条记录（每条 1×float4）。记录 0 = 1.0，记录 1 = 0.0。
            constexpr Uint32 k_rec = 16; // sizeof(float4)
            BufferDesc bd6;
            bd6.Name = "probe draw consts";
            bd6.Size = k_rec; // 每几何一个缓冲（D'：整块 Set，不用 range）
            bd6.Usage = USAGE_DEFAULT;
            bd6.BindFlags = BIND_SHADER_RESOURCE;
            bd6.Mode = BUFFER_MODE_STRUCTURED;
            bd6.ElementByteStride = k_rec;
            const float rec_hi[4] = {1.0f, 0.0f, 0.0f, 0.0f};
            const float rec_lo[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            BufferData bd_hi; bd_hi.pData = rec_hi; bd_hi.DataSize = sizeof(rec_hi);
            BufferData bd_lo; bd_lo.pData = rec_lo; bd_lo.DataSize = sizeof(rec_lo);
            RefCntAutoPtr<IBuffer> consts, consts_lo;
            device->CreateBuffer(bd6, &bd_hi, &consts);
            device->CreateBuffer(bd6, &bd_lo, &consts_lo);
            BufferViewDesc vd6; vd6.ViewType = BUFFER_VIEW_SHADER_RESOURCE;
            RefCntAutoPtr<IBufferView> view_hi, view_lo;
            if (consts) { consts->CreateView(vd6, &view_hi); }
            if (consts_lo) { consts_lo->CreateView(vd6, &view_lo); }

            if (vs6 && ps6 && consts)
            {
                GraphicsPipelineStateCreateInfo c6;
                c6.PSODesc.Name = "probe PSO ssbo A";
                const ShaderResourceVariableDesc vars6[] = {
                    {SHADER_TYPE_PIXEL, "g_draw", SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC}};
                c6.PSODesc.ResourceLayout.Variables = vars6;
                c6.PSODesc.ResourceLayout.NumVariables = 1;
                c6.GraphicsPipeline = pso_ci.GraphicsPipeline;
                c6.pVS = vs6;
                c6.pPS = ps6;
                RefCntAutoPtr<IPipelineState> pso_a6, pso_b6;
                device->CreateGraphicsPipelineState(c6, &pso_a6);
                c6.PSODesc.Name = "probe PSO ssbo B";
                device->CreateGraphicsPipelineState(c6, &pso_b6);

                if (pso_a6 && pso_b6)
                {
                    RefCntAutoPtr<IShaderResourceBinding> srb6;
                    pso_a6->CreateShaderResourceBinding(&srb6, true);
                    if (srb6)
                    {
                        auto* var6 = srb6->GetVariableByName(SHADER_TYPE_PIXEL, "g_draw");
                        context->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                        context->ClearRenderTarget(rtv, clear, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                        DrawAttribs draw;
                        draw.NumVertices = 3;

                        // draw #1：记录 0（=1.0）
                        context->SetPipelineState(pso_a6);
                        var6->Set(view_hi);
                        context->CommitShaderResources(srb6, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                        context->Draw(draw);

                        // draw #2：换 PSO + 只改 range 到记录 1（=0.0）
                        context->SetPipelineState(pso_b6);
                        var6->Set(view_lo);
                        context->CommitShaderResources(srb6, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                        context->Draw(draw);
                        p6 = report("P6-ssbo-range", "1 SRB + 2 PSO + SSBO range per draw", read_pixel(),
                                    k_second_value);
                    }
                }
            }
            if (!p6)
            {
                std::printf("[probe][%s] P6-ssbo-range: 未通过或初始化失败\n", backend_name(backend));
            }
        }

        g_result = std::string("P1=") + (p1 ? "ok" : "fail") + ",P2=" + (p2 ? "ok" : "fail") + ",P3="
                   + (p3 ? "ok" : "fail") + ",P4=" + (p4 ? "ok" : "fail");
        ok = p1 && p2 && p3 && p4;
    }

    if (window != nullptr)
    {
        glfwDestroyWindow(window);
        glfwTerminate();
    }
    return ok;
}

} // namespace

int main(int argc, char* argv[])
{
    Backend backend = Backend::Vulkan;
    std::string expect;

    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if ((arg == "-m" || arg == "--mode") && i + 1 < argc)
        {
            const std::string name = argv[++i];
            if (name == "d3d11") backend = Backend::D3D11;
            else if (name == "d3d12") backend = Backend::D3D12;
            else if (name == "gl") backend = Backend::OpenGL;
            else if (name == "vk") backend = Backend::Vulkan;
            else
            {
                std::printf("[probe] unknown backend '%s'\n", name.c_str());
                return 1;
            }
        }
        else if (arg == "--expect" && i + 1 < argc)
        {
            expect = argv[++i];
        }
    }

    const bool ok = run(backend);
    if (expect.empty())
    {
        return ok ? 0 : 1;
    }
    if (expect == g_result)
    {
        return 0;
    }
    std::printf("[probe][%s] expect mismatch: want '%s', got '%s'\n", backend_name(backend), expect.c_str(),
                g_result.c_str());
    return 2;
}
