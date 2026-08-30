// RenderEngine 实现：封装 Diligent Engine 的设备/交换链，负责清屏与呈现。

#include <pls/backend/render_engine.h>

#include <pls/app/view.h>
#include <pls/core/visitor.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>
#include <pls/nodes/node.h>

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/PipelineState.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/Shader.h"
#include "Graphics/GraphicsEngine/interface/SwapChain.h"
#include "Graphics/GraphicsEngineD3D11/interface/EngineFactoryD3D11.h"
#include "Graphics/GraphicsEngineD3D12/interface/EngineFactoryD3D12.h"
#include "Graphics/GraphicsEngineOpenGL/interface/EngineFactoryOpenGL.h"
#include "Graphics/GraphicsEngineVulkan/interface/EngineFactoryVk.h"
#include "Graphics/GraphicsTools/interface/MapHelper.hpp"
#include "Platforms/interface/NativeWindow.h"

#include <cstddef>
#include <cstring>
#include <vector>

namespace pls
{

namespace
{
using namespace Diligent;

// 清屏颜色（深蓝灰）。
constexpr float k_clear_color[] = {0.1f, 0.15f, 0.3f, 1.0f};

// 顶点着色器：MVP 变换 + 顶点颜色传递。输出时对 NDC Y 取反，以适配
// PLS maths::perspective 的 Vulkan Y-down 约定与 Diligent 的 DirectX Y-up 约定。
const char* k_vertex_shader_source = R"(
cbuffer SceneAttribs
{
    float4x4 g_mvp;
};

struct VSInput
{
    float3 position : ATTRIB0;
    float3 color    : ATTRIB1;
};

struct PSInput
{
    float4 position : SV_Position;
    float3 color    : COLOR;
};

// out 参数风格：VS 的 out 参数名必须与 PS 的 in 参数名一致（Diligent 用参数名生成
// 阶段间 varying 变量名），同时避开 input/output 两个 GLSL 保留字。
void main(in VSInput vs_in, out PSInput ps_in)
{
    ps_in.position = mul(g_mvp, float4(vs_in.position, 1.0));
    ps_in.position.y = -ps_in.position.y;
    ps_in.color = vs_in.color;
}
)";

// 像素着色器：直接输出插值后的顶点颜色。
const char* k_pixel_shader_source = R"(
struct PSInput
{
    float4 position : SV_Position;
    float3 color    : COLOR;
};

struct PSOutput
{
    float4 color : SV_Target;
};

// out 参数风格：PS 的 in 参数名与 VS 的 out 参数名一致（ps_in），确保阶段间 varying 匹配。
void main(in PSInput ps_in, out PSOutput ps_out)
{
    ps_out.color = float4(ps_in.color, 1.0);
}
)";

// 场景遍历器：收集所有 Geometry 的交错顶点到连续数组，供一次性上传 GPU。
class VertexCollector : public Visitor
{
public:
    void apply(Group& group) override
    {
        for (const auto& child : group.children())
        {
            if (child)
            {
                child->accept(*this);
            }
        }
    }

    // View 继承 Group，但双重派发会精确分发到 apply(View&)（而非 apply(Group&)），
    // 若不覆写则会走基类空实现、静默跳过 View 下的整棵场景树。转调 Group 逻辑即可。
    void apply(View& view) override
    {
        apply(static_cast<Group&>(view));
    }

    void apply(Geometry& geometry) override
    {
        const auto& vertices = geometry.vertices();
        collected.insert(collected.end(), vertices.begin(), vertices.end());
    }

    std::vector<Geometry::Vertex> collected;
};
} // namespace

struct RenderEngine::Impl
{
    explicit Impl(Backend b) : backend(b) {}

    Backend backend;

    RefCntAutoPtr<IRenderDevice> device;
    RefCntAutoPtr<IDeviceContext> context;
    RefCntAutoPtr<ISwapChain> swap_chain;

    // M4 渲染管线资源。
    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    RefCntAutoPtr<IBuffer> vertex_buffer;
    RefCntAutoPtr<IBuffer> mvp_buffer;
    Uint64 vertex_buffer_capacity = 0;  // 顶点缓冲当前容量（字节）。

    bool initialized = false;

    // 创建 D3D11 后端设备与交换链。
    bool create_d3d11(void* window_handle, int width, int height)
    {
        auto* factory = LoadAndGetEngineFactoryD3D11();
        if (factory == nullptr)
        {
            return false;
        }

        EngineD3D11CreateInfo engine_ci;
        factory->CreateDeviceAndContextsD3D11(engine_ci, &device, &context);
        if (!device || !context)
        {
            return false;
        }

        SwapChainDesc sc_desc;
        sc_desc.Width = static_cast<Uint32>(width);
        sc_desc.Height = static_cast<Uint32>(height);
        sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM;

        NativeWindow native_window{window_handle};
        factory->CreateSwapChainD3D11(device, context, sc_desc, FullScreenModeDesc{}, native_window, &swap_chain);
        return swap_chain != nullptr;
    }

    // 创建 D3D12 后端设备与交换链。
    bool create_d3d12(void* window_handle, int width, int height)
    {
        auto* factory = LoadAndGetEngineFactoryD3D12();
        if (factory == nullptr)
        {
            return false;
        }

        EngineD3D12CreateInfo engine_ci;
        factory->CreateDeviceAndContextsD3D12(engine_ci, &device, &context);
        if (!device || !context)
        {
            return false;
        }

        SwapChainDesc sc_desc;
        sc_desc.Width = static_cast<Uint32>(width);
        sc_desc.Height = static_cast<Uint32>(height);
        sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM;

        NativeWindow native_window{window_handle};
        factory->CreateSwapChainD3D12(device, context, sc_desc, FullScreenModeDesc{}, native_window, &swap_chain);
        return swap_chain != nullptr;
    }

    // 创建 Vulkan 后端设备与交换链。
    bool create_vulkan(void* window_handle, int width, int height)
    {
        auto* factory = LoadAndGetEngineFactoryVk();
        if (factory == nullptr)
        {
            return false;
        }

        EngineVkCreateInfo engine_ci;
        factory->CreateDeviceAndContextsVk(engine_ci, &device, &context);
        if (!device || !context)
        {
            return false;
        }

        SwapChainDesc sc_desc;
        sc_desc.Width = static_cast<Uint32>(width);
        sc_desc.Height = static_cast<Uint32>(height);
        sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM;

        NativeWindow native_window{window_handle};
        factory->CreateSwapChainVk(device, context, sc_desc, native_window, &swap_chain);
        return swap_chain != nullptr;
    }

    // 创建 OpenGL 后端设备与交换链（一步创建）。
    bool create_opengl(void* window_handle, int width, int height)
    {
        auto* factory = LoadAndGetEngineFactoryOpenGL();
        if (factory == nullptr)
        {
            return false;
        }

        EngineGLCreateInfo engine_ci;
        engine_ci.Window = NativeWindow{window_handle};

        SwapChainDesc sc_desc;
        sc_desc.Width = static_cast<Uint32>(width);
        sc_desc.Height = static_cast<Uint32>(height);
        sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM;

        factory->CreateDeviceAndSwapChainGL(engine_ci, &device, &context, sc_desc, &swap_chain);
        return device && context && swap_chain;
    }

    // 创建渲染管线资源（shader/PSO/MVP 缓冲/SRB）。
    bool create_pipeline_resources()
    {
        // 顶点着色器。
        ShaderCreateInfo vs_ci;
        vs_ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
        vs_ci.Desc.Name = "Triangle VS";
        vs_ci.Desc.ShaderType = SHADER_TYPE_VERTEX;
        // OpenGL 后端将 HLSL 转 GLSL 时强制要求 combined texture sampler，即使无纹理也要开启。
        vs_ci.Desc.UseCombinedTextureSamplers = True;
        vs_ci.Source = k_vertex_shader_source;
        vs_ci.EntryPoint = "main";
        RefCntAutoPtr<IShader> vs;
        device->CreateShader(vs_ci, &vs);

        // 像素着色器。
        ShaderCreateInfo ps_ci;
        ps_ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
        ps_ci.Desc.Name = "Triangle PS";
        ps_ci.Desc.ShaderType = SHADER_TYPE_PIXEL;
        // OpenGL 后端将 HLSL 转 GLSL 时强制要求 combined texture sampler，即使无纹理也要开启。
        ps_ci.Desc.UseCombinedTextureSamplers = True;
        ps_ci.Source = k_pixel_shader_source;
        ps_ci.EntryPoint = "main";
        RefCntAutoPtr<IShader> ps;
        device->CreateShader(ps_ci, &ps);

        // 交错输入布局：position(vec3) + color(vec3)，stride = sizeof(Vertex)。
        const LayoutElement layout_elements[] = {
            LayoutElement{0, 0, 3, VT_FLOAT32, False, 0, sizeof(Geometry::Vertex)},
            LayoutElement{1, 0, 3, VT_FLOAT32, False, offsetof(Geometry::Vertex, color), sizeof(Geometry::Vertex)},
        };

        // MVP 为逐帧更新的 uniform：Diligent 默认变量类型是 STATIC，须显式声明为 DYNAMIC，
        // 才能通过 SRB 的 GetVariableByName 绑定并在每帧更新。
        const ShaderResourceVariableDesc variables[] = {
            {SHADER_TYPE_VERTEX, "SceneAttribs", SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
        };

        // 图形管线状态：单渲染目标、无深度缓冲、关闭背面剔除。
        GraphicsPipelineStateCreateInfo pso_ci;
        pso_ci.PSODesc.Name = "Triangle PSO";
        pso_ci.PSODesc.ResourceLayout.Variables = variables;
        pso_ci.PSODesc.ResourceLayout.NumVariables = 1;
        pso_ci.GraphicsPipeline.NumRenderTargets = 1;
        pso_ci.GraphicsPipeline.RTVFormats[0] = swap_chain->GetDesc().ColorBufferFormat;
        pso_ci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
        pso_ci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        pso_ci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
        pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
        pso_ci.GraphicsPipeline.InputLayout =
            InputLayoutDesc{layout_elements, sizeof(layout_elements) / sizeof(layout_elements[0])};
        pso_ci.pVS = vs;
        pso_ci.pPS = ps;
        device->CreateGraphicsPipelineState(pso_ci, &pso);
        if (!pso)
        {
            return false;
        }

        // MVP uniform 缓冲（动态，16 个 float = 64 字节）。
        BufferDesc mvp_bd;
        mvp_bd.Name = "MVP";
        mvp_bd.Size = 16 * sizeof(float);
        mvp_bd.Usage = USAGE_DYNAMIC;
        mvp_bd.BindFlags = BIND_UNIFORM_BUFFER;
        mvp_bd.CPUAccessFlags = CPU_ACCESS_WRITE;
        device->CreateBuffer(mvp_bd, nullptr, &mvp_buffer);
        if (!mvp_buffer)
        {
            return false;
        }

        // 创建 SRB 并绑定 VS 的 cbuffer。
        pso->CreateShaderResourceBinding(&srb, true);
        if (!srb)
        {
            return false;
        }
        auto* mvp_var = srb->GetVariableByName(SHADER_TYPE_VERTEX, "SceneAttribs");
        if (!mvp_var)
        {
            return false;
        }
        mvp_var->Set(mvp_buffer);

        return true;
    }

    // 确保顶点缓冲容量足够（不足则重建）。
    bool ensure_vertex_buffer(Uint64 required_bytes)
    {
        if (vertex_buffer && vertex_buffer_capacity >= required_bytes)
        {
            return true;
        }

        const Uint64 new_capacity = required_bytes > 1024 ? required_bytes : 1024;
        BufferDesc vb_desc;
        vb_desc.Name = "VertexBuffer";
        vb_desc.Size = new_capacity;
        vb_desc.Usage = USAGE_DYNAMIC;
        vb_desc.BindFlags = BIND_VERTEX_BUFFER;
        vb_desc.CPUAccessFlags = CPU_ACCESS_WRITE;
        RefCntAutoPtr<IBuffer> new_buffer;
        device->CreateBuffer(vb_desc, nullptr, &new_buffer);
        if (!new_buffer)
        {
            return false;
        }

        vertex_buffer = std::move(new_buffer);
        vertex_buffer_capacity = new_capacity;
        return true;
    }
};

RenderEngine::RenderEngine(Backend backend) : impl_(std::make_unique<Impl>(backend)) {}

RenderEngine::~RenderEngine() = default;

bool RenderEngine::initialize(void* native_window_handle, int width, int height)
{
    if (impl_->initialized)
    {
        return true;
    }

    bool ok = false;
    switch (impl_->backend)
    {
        case Backend::D3D11:
            ok = impl_->create_d3d11(native_window_handle, width, height);
            break;
        case Backend::Vulkan:
            ok = impl_->create_vulkan(native_window_handle, width, height);
            break;
        case Backend::OpenGL:
            ok = impl_->create_opengl(native_window_handle, width, height);
            break;
        case Backend::D3D12:
            ok = impl_->create_d3d12(native_window_handle, width, height);
            break;
    }

    if (!ok)
    {
        return false;
    }

    ok = impl_->create_pipeline_resources();
    impl_->initialized = ok;
    return ok;
}

void RenderEngine::render_frame(const ref_ptr<Node>& scene_root, const mat4& view_proj_matrix)
{
    if (!impl_->initialized)
    {
        return;
    }

    // 遍历场景收集所有几何顶点。
    VertexCollector collector;
    if (scene_root)
    {
        scene_root->accept(collector);
    }

    // 设置渲染目标并清屏。
    auto* rtv = impl_->swap_chain->GetCurrentBackBufferRTV();
    impl_->context->SetRenderTargets(1, &rtv, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    impl_->context->ClearRenderTarget(rtv, k_clear_color, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

    // 上传 MVP（列主序 16 float 直接拷贝）。
    {
        MapHelper<float> mvp(impl_->context, impl_->mvp_buffer, MAP_WRITE, MAP_FLAG_DISCARD);
        std::memcpy(mvp, view_proj_matrix.data(), 16 * sizeof(float));
    }

    // 有顶点才执行绘制。
    if (!collector.collected.empty())
    {
        const Uint64 required_bytes = collector.collected.size() * sizeof(Geometry::Vertex);
        if (!impl_->ensure_vertex_buffer(required_bytes))
        {
            return;
        }

        // 上传顶点数据。
        {
            MapHelper<Geometry::Vertex> vertices(impl_->context, impl_->vertex_buffer, MAP_WRITE, MAP_FLAG_DISCARD);
            std::memcpy(vertices, collector.collected.data(), required_bytes);
        }

        // 设置视口与裁剪矩形（Diligent 统一 DirectX 左上角约定）。
        const auto& sc_desc = impl_->swap_chain->GetDesc();
        Viewport viewport;
        viewport.TopLeftX = 0;
        viewport.TopLeftY = 0;
        viewport.Width = static_cast<float>(sc_desc.Width);
        viewport.Height = static_cast<float>(sc_desc.Height);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        impl_->context->SetViewports(1, &viewport, sc_desc.Width, sc_desc.Height);

        Rect scissor;
        scissor.left = 0;
        scissor.top = 0;
        scissor.right = static_cast<Int32>(sc_desc.Width);
        scissor.bottom = static_cast<Int32>(sc_desc.Height);
        impl_->context->SetScissorRects(1, &scissor, sc_desc.Width, sc_desc.Height);

        // 绑定管线、顶点缓冲与 shader 资源，执行绘制。
        impl_->context->SetPipelineState(impl_->pso);
        IBuffer* vb = impl_->vertex_buffer;
        Uint64 offset = 0;
        impl_->context->SetVertexBuffers(0, 1, &vb, &offset, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                                         SET_VERTEX_BUFFERS_FLAG_NONE);
        impl_->context->CommitShaderResources(impl_->srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
        DrawAttribs draw_attribs;
        draw_attribs.NumVertices = static_cast<Uint32>(collector.collected.size());
        impl_->context->Draw(draw_attribs);
    }

    impl_->context->Flush();
    impl_->swap_chain->Present();
}

void RenderEngine::resize(int width, int height)
{
    if (!impl_->initialized || !impl_->swap_chain)
    {
        return;
    }

    impl_->swap_chain->Resize(static_cast<Uint32>(width), static_cast<Uint32>(height));
}

bool RenderEngine::is_initialized() const noexcept
{
    return impl_->initialized;
}

} // namespace pls
