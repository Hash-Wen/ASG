// RenderEngine 实现：封装 Diligent Engine 的设备/交换链，负责设备生命周期与呈现。
// 绘制链路已拆到 backend/record_traversal（场景遍历 → DG 命令），本类只保留
// 「设备 + 交换链 + 呈现」职责（roadmap_v2.md 2.3 拆分结论）。

#include <pls/backend/render_engine.h>

#include <pls/backend/record_traversal.h>
#include <pls/app/view.h>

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

    // 绘制链路（C4 拆分）：场景遍历 → DG 命令。持 DG 资源观察指针，生命周期归本类。
    std::unique_ptr<RecordTraversal> traversal;

    bool initialized = false;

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
        sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM;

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
        sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM;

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
        sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM;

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

        SwapChainDesc sc_desc;
        sc_desc.Width = static_cast<Uint32>(width);
        sc_desc.Height = static_cast<Uint32>(height);
        sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM;

        factory->CreateDeviceAndSwapChainGL(engine_ci, &device, &context, sc_desc, &swap_chain);
        return device && context && swap_chain;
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

    // 创建设备/交换链成功后，装配绘制链路（RecordTraversal 持 DG 资源观察指针，生命周期归本类）。
    // 经内部私有头 dg_context.h 强类型交接 DG 设备/上下文/交换链。
    impl_->traversal = std::make_unique<RecordTraversal>(
        DgContext{impl_->device.RawPtr(), impl_->context.RawPtr(), impl_->swap_chain.RawPtr()});
    impl_->initialized = true;
    return true;
}

void RenderEngine::render_frame(const ref_ptr<View>& view)
{
    if (!impl_->initialized || !impl_->traversal)
    {
        return;
    }
    impl_->traversal->record(view);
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
