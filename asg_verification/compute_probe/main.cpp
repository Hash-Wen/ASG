// ---------------------------------------------------------------------------
// compute shader 语义探针（v7 `V7.1` 的 `S0` 硬前置，见 `docs/planning/compute.md` §6）
//
// 回答两件**只能实测**的事（都在 DG 层，不经 asg 封装）：
//
//   P1  compute PSO + `DispatchCompute` + **UAV 结构化缓冲** 四端能否真跑通，且结果**数值正确**？
//       —— CS：`g_out[id.x] = id.x * 3 + 7`（256 个 uint）；dispatch = 256/64 = 4 组（numthreads 64,1,1）。
//          判据：读回 256 个值**逐个**等于 `i*3+7`。 ⚠️ 只看"没崩"不算过（同 upload_probe P2 纪律）。
//
//   P2  同一 PSO 连续两次 dispatch（第二次前 `SetPipelineState` 不重设、只换 UAV）—— 第二次是否生效？
//       —— 这条专门验 `gl_backend.md` §8.3 的"同 PSO 不按 draw 重放"是否也覆盖 **UAV 绑定**。
//          判据：第二次的缓冲内容必须是第二次 dispatch 的结果（而不是第一次的）。
//
// 与 ddx_probe / msaa_probe / instancing_probe 同分类：**不经 asg 封装、直链 DG 四后端**。只测、不改 asg。
//
// 用法：compute_probe -m d3d11|d3d12|gl|vk [--expect P1=ok,P2=ok]
// 退出码：0 = 全部通过且 `--expect` 全符；1 = 自判失败；2 = `--expect` 与实测不符。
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
#include "Graphics/GraphicsEngine/interface/BufferView.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/PipelineState.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/Shader.h"
#include "Graphics/GraphicsEngine/interface/ShaderResourceBinding.h"
#include "Graphics/GraphicsEngine/interface/SwapChain.h"
#include "Graphics/GraphicsEngineD3D11/interface/EngineFactoryD3D11.h"
#include "Graphics/GraphicsEngineD3D12/interface/EngineFactoryD3D12.h"
#include "Graphics/GraphicsEngineOpenGL/interface/EngineFactoryOpenGL.h"
#include "Graphics/GraphicsEngineVulkan/interface/EngineFactoryVk.h"
#include "Platforms/interface/NativeWindow.h"

namespace
{
using namespace Diligent;

//--------------------------------------------------------------------------
// 尺寸与判据
//--------------------------------------------------------------------------
constexpr Uint32 k_count = 256;      // UAV 元素数
constexpr Uint32 k_group_size = 64;  // numthreads(64,1,1)
constexpr Uint32 k_stride = 4;       // uint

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

//--------------------------------------------------------------------------
// 设备创建（建立参数逐项照抄 src/backend/render_engine.cpp，与 instancing_probe 同源）
//--------------------------------------------------------------------------
bool create_device(Backend backend, void* native_window, RefCntAutoPtr<IRenderDevice>& device,
                   RefCntAutoPtr<IDeviceContext>& context)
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
            RefCntAutoPtr<ISwapChain> sc;
            SwapChainDesc sc_desc;
            sc_desc.Width = 64;
            sc_desc.Height = 64;
            sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM_SRGB;
            factory->CreateDeviceAndSwapChainGL(ci, &device, &context, sc_desc, &sc);
            return device && context;
        }
    }

    if (!device || contexts[0] == nullptr)
    {
        return false;
    }
    context = contexts[0];
    return true;
}

//--------------------------------------------------------------------------
// CS：`g_out[id.x] = id.x * 3 + 7`（256 个 uint，dispatch 4 组 × 64 线程）
//--------------------------------------------------------------------------
const char* const k_cs = R"(
RWStructuredBuffer<uint> g_out;

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    g_out[id.x] = id.x * 3u + 7u;
}
)";

//--------------------------------------------------------------------------
// 缓冲区
//--------------------------------------------------------------------------
RefCntAutoPtr<IBuffer> create_uav(IRenderDevice* device, const char* name, Uint32 count)
{
    BufferDesc bd;
    bd.Name = name;
    bd.Size = static_cast<Uint64>(count) * k_stride;
    bd.Usage = USAGE_DEFAULT;
    bd.BindFlags = BIND_UNORDERED_ACCESS | BIND_SHADER_RESOURCE;
    bd.Mode = BUFFER_MODE_STRUCTURED;
    bd.ElementByteStride = k_stride;
    RefCntAutoPtr<IBuffer> buffer;
    device->CreateBuffer(bd, nullptr, &buffer);
    if (!buffer)
    {
        std::printf("[probe] CreateBuffer('%s', UAV) FAILED\n", name);
    }
    return buffer;
}

RefCntAutoPtr<IBuffer> create_staging(IRenderDevice* device, const char* name, Uint32 count)
{
    BufferDesc bd;
    bd.Name = name;
    bd.Size = static_cast<Uint64>(count) * k_stride;
    bd.Usage = USAGE_STAGING;
    bd.BindFlags = BIND_NONE;
    bd.CPUAccessFlags = CPU_ACCESS_READ;
    bd.Mode = BUFFER_MODE_STRUCTURED;
    bd.ElementByteStride = k_stride;
    RefCntAutoPtr<IBuffer> buffer;
    device->CreateBuffer(bd, nullptr, &buffer);
    if (!buffer)
    {
        std::printf("[probe] CreateBuffer('%s', staging) FAILED\n", name);
    }
    return buffer;
}

// DG（2024+）绑 UAV **必须给 `IBufferView`**（绑裸 `IBuffer` 会报 "buffer view is expected"）。
RefCntAutoPtr<IBufferView> create_uav_view(IBuffer* buffer, const char* name)
{
    BufferViewDesc desc;
    desc.Name = name;
    desc.ViewType = BUFFER_VIEW_UNORDERED_ACCESS;
    RefCntAutoPtr<IBufferView> view;
    buffer->CreateView(desc, &view);
    if (!view)
    {
        std::printf("[probe] CreateView('%s', UAV) FAILED\n", name);
    }
    return view;
}

// 把 UAV 读回 CPU（调用方负责 WaitForIdle）并校验 `i*3+7`。
bool read_back_and_check(IDeviceContext* context, IBuffer* uav, IBuffer* staging, Uint32 count,
                         std::uint32_t offset_base)
{
    context->CopyBuffer(uav, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, staging, 0,
                        static_cast<Uint64>(count) * k_stride, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    context->WaitForIdle();

    PVoid mapped = nullptr;
    context->MapBuffer(staging, MAP_READ, MAP_FLAG_NONE, mapped);
    if (mapped == nullptr)
    {
        std::printf("[probe] MapBuffer FAILED\n");
        return false;
    }
    const auto* data = static_cast<const std::uint32_t*>(mapped);
    bool ok = true;
    for (Uint32 i = 0; i < count; ++i)
    {
        const std::uint32_t expected = static_cast<std::uint32_t>(i * 3u + 7u + offset_base);
        if (data[i] != expected)
        {
            std::printf("[probe] mismatch[%u] = %u, expected %u\n", i, data[i], expected);
            ok = false;
            break;
        }
    }
    context->UnmapBuffer(staging, MAP_READ);
    return ok;
}
} // namespace

int main(int argc, char** argv)
{
    Backend backend = Backend::Vulkan;
    std::string expect;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "-m" && i + 1 < argc)
        {
            const std::string name = argv[++i];
            if (name == "d3d11")
            {
                backend = Backend::D3D11;
            }
            else if (name == "d3d12")
            {
                backend = Backend::D3D12;
            }
            else if (name == "gl" || name == "opengl")
            {
                backend = Backend::OpenGL;
            }
            else if (name == "vk" || name == "vulkan")
            {
                backend = Backend::Vulkan;
            }
            else
            {
                std::printf("[probe] unknown backend '%s'\n", name.c_str());
                return 2;
            }
        }
        else if (arg == "--expect" && i + 1 < argc)
        {
            expect = argv[++i];
        }
    }

    GLFWwindow* window = nullptr;
    if (backend == Backend::OpenGL)
    {
        if (glfwInit() != GLFW_TRUE)
        {
            std::printf("[probe] glfwInit failed\n");
            return 2;
        }
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        // ⚠️ 必须 `GLFW_NO_API`（同 instancing_probe）：只借窗口拿 HWND，GL context 由 DG 自己建。
        // 若让 GLFW 先建一个 GL context，DG 再 `SetPixelFormat` 会失败（实测 "Failed to set Pixel Format"）。
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        window = glfwCreateWindow(64, 64, "compute_probe", nullptr, nullptr);
        if (window == nullptr)
        {
            std::printf("[probe] glfwCreateWindow failed\n");
            glfwTerminate();
            return 2;
        }
    }
    void* native_window = window != nullptr ? glfwGetWin32Window(window) : nullptr;

    RefCntAutoPtr<IRenderDevice> device;
    RefCntAutoPtr<IDeviceContext> context;
    if (!create_device(backend, native_window, device, context))
    {
        std::printf("[probe][%s] create_device FAILED\n", backend_name(backend));
        if (window != nullptr)
        {
            glfwDestroyWindow(window);
            glfwTerminate();
        }
        return 1;
    }

    // --- P1：compute PSO + Dispatch + UAV 读回 ---------------------------------
    ShaderCreateInfo shader_ci;
    shader_ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    shader_ci.Desc.Name = "compute_probe CS";
    shader_ci.Desc.ShaderType = SHADER_TYPE_COMPUTE;
    // GL 后端把 HLSL 翻成 GLSL 时**强制要求** combined sampler（即便 compute 根本不采纹理）——
    // 与其他 shader 同款设置（见 `scene_pipeline.cpp` 的 VS/PS）。
    shader_ci.Desc.UseCombinedTextureSamplers = Diligent::True;
    shader_ci.Source = k_cs;
    shader_ci.EntryPoint = "main";
    RefCntAutoPtr<IShader> cs;
    device->CreateShader(shader_ci, &cs);
    if (!cs)
    {
        std::printf("[probe][%s] CreateShader(CS) FAILED\n", backend_name(backend));
        return 1;
    }

    ComputePipelineStateCreateInfo pci;
    pci.PSODesc.Name = "compute_probe";
    // `g_out` 需**每个 SRB 各绑一份**（P2 就靠它换缓冲）⇒ 标成 mutable；DG 默认是 static，
    // 而 static 变量在 PSO 建好时就必须已绑定，否则 `CreateShaderResourceBinding` 直接报
    // "No resource is assigned to static shader variable"。
    pci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
    pci.pCS = cs;
    RefCntAutoPtr<IPipelineState> pso;
    device->CreateComputePipelineState(pci, &pso);
    if (!pso)
    {
        std::printf("[probe][%s] CreateComputePipelineState FAILED\n", backend_name(backend));
        return 1;
    }

    auto uav = create_uav(device, "uav", k_count);
    auto staging = create_staging(device, "staging", k_count);
    if (!uav || !staging)
    {
        return 1;
    }

    RefCntAutoPtr<IShaderResourceBinding> srb;
    pso->CreateShaderResourceBinding(&srb, true);
    if (!srb)
    {
        std::printf("[probe][%s] CreateShaderResourceBinding FAILED\n", backend_name(backend));
        return 1;
    }
    auto uav_view = create_uav_view(uav, "g_out UAV");
    if (!uav_view)
    {
        return 1;
    }
    if (auto* var = srb->GetVariableByName(SHADER_TYPE_COMPUTE, "g_out"))
    {
        var->Set(uav_view);
    }
    else
    {
        std::printf("[probe][%s] SRB variable 'g_out' not found\n", backend_name(backend));
        return 1;
    }

    context->SetPipelineState(pso);
    context->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    context->DispatchCompute(DispatchComputeAttribs{k_count / k_group_size, 1, 1});
    const bool p1 = read_back_and_check(context, uav, staging, k_count, 0u);

    // --- P2：同 PSO 连续第二次 dispatch（只换 UAV）-----------------------------
    auto uav2 = create_uav(device, "uav2", k_count);
    if (!uav2)
    {
        return 1;
    }
    // 换绑：DG 禁止在同一 mutable 变量上"覆盖已绑资源"（除非 ALLOW_OVERWRITE）⇒ 用**第二个 SRB**
    //（这也正是"每 draw 一份 SRB"的正常形态）。若 GL 同 PSO 不重放，第二次仍写第一个缓冲。
    auto uav2_view = create_uav_view(uav2, "g_out UAV 2");
    if (!uav2_view)
    {
        return 1;
    }
    RefCntAutoPtr<IShaderResourceBinding> srb2;
    pso->CreateShaderResourceBinding(&srb2, true);
    if (!srb2)
    {
        std::printf("[probe][%s] CreateShaderResourceBinding(2) FAILED\n", backend_name(backend));
        return 1;
    }
    if (auto* var = srb2->GetVariableByName(SHADER_TYPE_COMPUTE, "g_out"))
    {
        var->Set(uav2_view);
    }
    else
    {
        std::printf("[probe][%s] SRB2 variable 'g_out' not found\n", backend_name(backend));
        return 1;
    }
    // `read_back_and_check` 里的 `WaitForIdle` 会把 DG 的"当前 PSO"清掉 ⇒ 必须重设。注意这里重设的
    // 是**同一个 PSO 指针**（真实循环里也是这样），若 GL 对同 PSO 不重放，第二次仍写第一个缓冲。
    context->SetPipelineState(pso);
    context->CommitShaderResources(srb2, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    context->DispatchCompute(DispatchComputeAttribs{k_count / k_group_size, 1, 1});
    const bool p2 = read_back_and_check(context, uav2, staging, k_count, 0u);

    context->WaitForIdle();

    std::printf("[compute_probe][%s] P1=%s P2=%s\n", backend_name(backend), p1 ? "ok" : "FAIL",
                p2 ? "ok" : "FAIL");

    if (window != nullptr)
    {
        glfwDestroyWindow(window);
        glfwTerminate();
    }

    const bool all_ok = p1 && p2;
    if (!expect.empty())
    {
        // 期望串形如 "P1=ok,P2=ok"；与实测比对（不符 ⇒ 2）。
        const std::string actual = std::string("P1=") + (p1 ? "ok" : "FAIL") + ",P2=" + (p2 ? "ok" : "FAIL");
        if (expect != actual)
        {
            std::printf("[probe] --expect mismatch: expected '%s', actual '%s'\n", expect.c_str(),
                        actual.c_str());
            return 2;
        }
    }
    return all_ok ? 0 : 1;
}
