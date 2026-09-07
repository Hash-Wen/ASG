// RenderEngine 实现：封装 Diligent Engine 的设备/交换链，负责设备生命周期与呈现。
// 绘制链路已拆到 backend/record_traversal（场景遍历 → DG 命令），本类只保留
// 「设备 + 交换链 + 呈现」职责（roadmap_v2.md 2.3 拆分结论）。

#include <pls/backend/render_engine.h>

#include <pls/backend/record_traversal.h>
#include <pls/app/view.h>
#include <pls/io/logger.h>

#include "dg_context.h"
#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/SwapChain.h"
#include "Graphics/GraphicsEngineD3D11/interface/EngineFactoryD3D11.h"
#include "Graphics/GraphicsEngineD3D12/interface/EngineFactoryD3D12.h"
#include "Graphics/GraphicsEngineOpenGL/interface/EngineFactoryOpenGL.h"
#include "Graphics/GraphicsEngineVulkan/interface/EngineFactoryVk.h"
#include "Platforms/interface/NativeWindow.h"

#include <memory>
#include <vector>

namespace pls
{

namespace
{
using namespace Diligent;
} // namespace

struct RenderEngine::Impl
{
    explicit Impl(Backend b) : backend(b) {}

    Backend backend;

    RefCntAutoPtr<IRenderDevice> device;
    RefCntAutoPtr<IDeviceContext> context;
    RefCntAutoPtr<ISwapChain> swap_chain;

    // E.1b：worker 并行录制用的 deferred contexts（仅 VK/D3D12/D3D11；OpenGL 不支持，
    // 数量恒为 0）。生命周期归本类；E.1c 由 RenderEngine 编排 worker 录制/回放。
    std::vector<RefCntAutoPtr<IDeviceContext>> deferred_contexts;

    // 绘制链路（C4 拆分）：场景遍历 → DG 命令。持 DG 资源观察指针，生命周期归本类。
    std::unique_ptr<RecordTraversal> traversal;

    bool initialized = false;

    // Present 的 SyncInterval（与 RecordTraversal 同步）：1 = vsync，0 = 立即呈现。
    Uint32 sync_interval = 1;

    // 创建 D3D11 后端设备与交换链。
    bool create_d3d11(void* window_handle, int width, int height)
    {
        auto* factory = GetEngineFactoryD3D11();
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
        // sRGB 交换链表面：对齐各后端显示路径（2026-09，gl_minimal 实验 J 验证）。
        // GL 默认 UNORM 表面与其他后端 UNORM 显示亮度不一致（sRGB decode 差异）；统一用
        // UNORM_SRGB 后 D3D11/D3D12/Vulkan/OpenGL 的 clear/输出颜色在屏幕上一致。
        sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM_SRGB;

        NativeWindow native_window{window_handle};
        factory->CreateSwapChainD3D11(device, context, sc_desc, FullScreenModeDesc{}, native_window, &swap_chain);
        return swap_chain != nullptr;
    }

    // 创建 D3D12 后端设备与交换链。
    bool create_d3d12(void* window_handle, int width, int height)
    {
        auto* factory = GetEngineFactoryD3D12();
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
        // sRGB 交换链表面：对齐各后端显示路径（2026-09，gl_minimal 实验 J 验证）。
        // GL 默认 UNORM 表面与其他后端 UNORM 显示亮度不一致（sRGB decode 差异）；统一用
        // UNORM_SRGB 后 D3D11/D3D12/Vulkan/OpenGL 的 clear/输出颜色在屏幕上一致。
        sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM_SRGB;

        NativeWindow native_window{window_handle};
        factory->CreateSwapChainD3D12(device, context, sc_desc, FullScreenModeDesc{}, native_window, &swap_chain);
        return swap_chain != nullptr;
    }

    // 创建 Vulkan 后端设备与交换链。
    bool create_vulkan(void* window_handle, int width, int height)
    {
        auto* factory = GetEngineFactoryVk();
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
        // sRGB 交换链表面：对齐各后端显示路径（2026-09，gl_minimal 实验 J 验证）。
        // GL 默认 UNORM 表面与其他后端 UNORM 显示亮度不一致（sRGB decode 差异）；统一用
        // UNORM_SRGB 后 D3D11/D3D12/Vulkan/OpenGL 的 clear/输出颜色在屏幕上一致。
        sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM_SRGB;

        NativeWindow native_window{window_handle};
        factory->CreateSwapChainVk(device, context, sc_desc, native_window, &swap_chain);
        return swap_chain != nullptr;
    }

    // 创建 OpenGL 后端设备与交换链（一步创建）。
    bool create_opengl(void* window_handle, int width, int height)
    {
        auto* factory = GetEngineFactoryOpenGL();
        if (factory == nullptr)
        {
            return false;
        }

        EngineGLCreateInfo engine_ci;
        engine_ci.Window = NativeWindow{window_handle};
        // 启用 separable shader objects：native GLSL 的 UBO 反射与绑定依赖此特性。
        // 若保持默认 DISABLED，DG 会回退到 non-separable（monolithic program）路径，
        // 该路径下 ShaderResourceQueries 被连带禁用，导致 UBO 数据无法绑定到 shader。
        engine_ci.Features.SeparablePrograms = DEVICE_FEATURE_STATE_ENABLED;
        // 关键：GL 深度范围对齐 D3D/Vulkan 的 [0,1]（默认 GL NDC Z 是 [-1,1]）。
        // PLS 投影矩阵/深度设置为 [0,1] 反深度约定（near→1.0, far→0.0）+ PSO
        // DepthFunc=GREATER + ClearDepth=0.0。设 ZeroToOneNDZ=true 后 GL 用
        // glClipControl(GL_ZERO_TO_ONE)，NDC Z 对齐 [0,1]，shader 也由 DG 按 NDC.MinZ
        // 适配，与 D3D/VK 完全一致。
        engine_ci.ZeroToOneNDZ = true;

        SwapChainDesc sc_desc;
        sc_desc.Width = static_cast<Uint32>(width);
        sc_desc.Height = static_cast<Uint32>(height);
        // sRGB 交换链表面：对齐各后端显示路径（2026-09，gl_minimal 实验 J 验证）。
        // GL 默认 UNORM 表面与其他后端 UNORM 显示亮度不一致（sRGB decode 差异）；统一用
        // UNORM_SRGB 后 D3D11/D3D12/Vulkan/OpenGL 的 clear/输出颜色在屏幕上一致。
        sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM_SRGB;

        factory->CreateDeviceAndSwapChainGL(engine_ci, &device, &context, sc_desc, &swap_chain);
        return device && context && swap_chain;
    }
};

RenderEngine::RenderEngine(Backend backend) : impl_(std::make_unique<Impl>(backend)) {}

RenderEngine::~RenderEngine() = default;

bool RenderEngine::initialize(void* native_window_handle, int width, int height, bool vsync,
                              uint32_t num_worker_threads)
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

    // 创建设备/交换链成功后，装配绘制链路（RecordTraversal 持 DG 资源观察指针，生命周期归本类）。
    // 经内部私有头 dg_context.h 强类型交接 DG 设备/上下文/交换链。
    // vsync → Present 的 SyncInterval：1 = 等垂直同步（锁帧），0 = 立即呈现（不锁帧）。
    impl_->sync_interval = vsync ? 1u : 0u;
    DgContext dg_context{impl_->device.RawPtr(), impl_->context.RawPtr(), impl_->swap_chain.RawPtr(),
                         impl_->sync_interval};
    switch (impl_->backend)
    {
        case Backend::D3D11: dg_context.backend_name = "D3D11"; break;
        case Backend::D3D12: dg_context.backend_name = "D3D12"; break;
        case Backend::OpenGL: dg_context.backend_name = "OpenGL"; break;
        case Backend::Vulkan: dg_context.backend_name = "Vulkan"; break;
    }
    impl_->traversal = std::make_unique<RecordTraversal>(dg_context);

    // E.1b：创建 deferred context 集合（OpenGL 无此能力，忽略 threads 并提示）。
    impl_->deferred_contexts.clear();
    if (impl_->backend == Backend::OpenGL)
    {
        if (num_worker_threads > 0)
        {
            pls::warn("[render_engine] OpenGL backend does not support deferred contexts; "
                      "ignoring {} worker thread(s)", num_worker_threads);
        }
    }
    else
    {
        for (uint32_t i = 0; i < num_worker_threads; ++i)
        {
            RefCntAutoPtr<IDeviceContext> deferred;
            impl_->device->CreateDeferredContext(&deferred);
            if (!deferred)
            {
                pls::warn("[render_engine] failed to create deferred context #{}", i);
                break;
            }
            impl_->deferred_contexts.push_back(std::move(deferred));
        }
        if (impl_->deferred_contexts.size() > 0)
        {
            pls::info("[render_engine] created {} deferred context(s) for worker recording",
                      impl_->deferred_contexts.size());
        }
    }

    impl_->initialized = true;
    return true;
}

uint32_t RenderEngine::num_deferred_contexts() const noexcept
{
    return static_cast<uint32_t>(impl_->deferred_contexts.size());
}

void RenderEngine::render_frame(const ref_ptr<View>& view)
{
    if (!impl_->initialized || !impl_->traversal)
    {
        return;
    }

    // 场景为空（view == nullptr）时 RecordTraversal::record 直接返回，不做任何 GL 动作
    //（不初始化/清屏/Flush），见 record_traversal.cpp 注释。首个带 view 的帧才完成惰性初始化。
    impl_->traversal->record(view);

    // traversal 记录后交换链 backbuffer 已渲染完成，此处直接 Present。
    // RenderEngine 持有 swap_chain 强引用（DgContext 内部持有）。
    ISwapChain* sc = impl_->swap_chain.RawPtr();
    if (sc != nullptr)
    {
        sc->Present(impl_->sync_interval);
    }
}

void RenderEngine::resize(int width, int height)
{
    if (!impl_->initialized || !impl_->traversal)
    {
        return;
    }
    impl_->traversal->resize(width, height);
}

bool RenderEngine::is_initialized() const noexcept
{
    return impl_->initialized;
}

} // namespace pls
