// RenderEngine 实现：封装 Diligent Engine 的设备/交换链，负责设备生命周期与呈现。
// 绘制链路已拆到 backend/record_traversal（场景遍历 → DG 命令），本类只保留
// 「设备 + 交换链 + 呈现」职责（roadmap_v2.md 2.3 拆分结论）。

#include <asg/backend/render_engine.h>

#include <asg/backend/record_traversal.h>
#include <asg/app/view.h>
#include <asg/core/array2d.h>
#include <asg/io/logger.h>
#include <asg/maths/vec4.h>
#include <asg/state/image.h>

#include "dg_context.h"
#include "draw_item.h"
#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/Fence.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/SwapChain.h"
#include "Graphics/GraphicsEngine/interface/Texture.h"
#include "Graphics/GraphicsEngineD3D11/interface/EngineFactoryD3D11.h"
#include "Graphics/GraphicsEngineD3D12/interface/EngineFactoryD3D12.h"
#include "Graphics/GraphicsEngineOpenGL/interface/EngineFactoryOpenGL.h"
#include "Graphics/GraphicsEngineVulkan/interface/EngineFactoryVk.h"
#include "Platforms/interface/NativeWindow.h"
#include "Primitives/interface/DebugOutput.h"

#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace asg
{

namespace
{
using namespace Diligent;

// 动态堆大小（Vulkan / D3D12）：覆盖「槽位通道」最坏单帧用量 + 余量。
// v4 F.3 起单帧槽数据上限 = k_draw_item_max_blocks × 64KB = 4MB（见 draw_item.h）；DG 默认 8MB
// 在「2 帧在途 + 纹理/MVP 上传」下余量偏紧 → 显式放大（下限仍保持 DG 默认 8MB）。
Uint32 dynamic_heap_size_for_slots()
{
    constexpr Uint32 k_slot_worst = backend::k_draw_item_max_blocks * backend::k_draw_item_slots_per_block *
                                    backend::k_draw_item_slot_size; // 4MB
    constexpr Uint32 k_default_heap = 8u << 20;
    constexpr Uint32 k_headroom = 4u << 20;
    constexpr Uint32 k_wanted = k_slot_worst * 2 + k_headroom; // 按 2 帧在途
    return k_wanted > k_default_heap ? k_wanted : k_default_heap;
}

// DG 日志重定向到 pls Logger（severity 映射 + 级别过滤），避免 DG info 刷屏：
//   - DG INFO   → asg::debug（默认 Level::Info 不显示；设环境变量 ASG_DG_INFO=1 时
//     提级为 asg::info 保留完整 DG 信息）
//   - DG WARNING/ERROR/FATAL → asg::warn / error / fatal
// 用 pls Logger 的过滤/前缀体系统一输出（warn 起走 stderr），不再让 DG 默认回调
// 直接写 stdout。
void DILIGENT_CALL_TYPE dg_message_callback(Diligent::DEBUG_MESSAGE_SEVERITY severity,
                                            const char* message,
                                            const char* /*function*/,
                                            const char* /*file*/,
                                            int /*line*/)
{
    if (message == nullptr)
    {
        return;
    }
    const bool keep_dg_info = std::getenv("ASG_DG_INFO") != nullptr;
    switch (severity)
    {
        case Diligent::DEBUG_MESSAGE_SEVERITY_INFO:
            if (keep_dg_info)
            {
                asg::info("[dg] {}", message);
            }
            else
            {
                asg::debug("[dg] {}", message);
            }
            break;
        case Diligent::DEBUG_MESSAGE_SEVERITY_WARNING:
            asg::warn("[dg] {}", message);
            break;
        case Diligent::DEBUG_MESSAGE_SEVERITY_ERROR:
            asg::error("[dg] {}", message);
            break;
        case Diligent::DEBUG_MESSAGE_SEVERITY_FATAL_ERROR:
            asg::fatal("[dg] {}", message);
            break;
    }
}

// DG 的 callback 是进程级全局（DebugOutput.h SetDebugMessageCallback）。多后端/多窗口
// 共享同一进程，首次引擎创建前安装一次即可；后续引擎创建期的 DG 输出也走该回调。
void install_dg_log_redirect()
{
    static bool installed = false;
    if (installed)
    {
        return;
    }
    Diligent::SetDebugMessageCallback(dg_message_callback);
    installed = true;
}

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
    // 引擎创建时请求的 deferred context 数量（engine_ci.NumDeferredContexts 需在设备
    // 创建前设置；OpenGL 为 0）。
    uint32_t requested_worker_threads = 0;

    // F.1 离屏渲染资源（offscreen = true 时创建）：颜色（渲染目标 + 读回源）、深度、
    // 读回用的 staging 纹理（GL 后端只允许映射 USAGE_STAGING 纹理，四端统一走 staging）。
    bool offscreen = false;
    RefCntAutoPtr<ITexture> offscreen_color;
    RefCntAutoPtr<ITexture> offscreen_depth;
    RefCntAutoPtr<ITextureView> offscreen_rtv;
    RefCntAutoPtr<ITextureView> offscreen_dsv;
    RefCntAutoPtr<ITexture> offscreen_staging;
    // 读回同步 fence（见 create_offscreen_targets / render_to_image 注释）：
    // 仅 VK/D3D12 创建；fence 值单调递增（每次读回 +1）。
    RefCntAutoPtr<IFence> offscreen_readback_fence;
    Uint64 readback_fence_value = 0;
    Uint32 offscreen_width = 0;
    Uint32 offscreen_height = 0;

    // 绘制链路（C4 拆分）：场景遍历 → DG 命令。持 DG 资源观察指针，生命周期归本类。
    std::unique_ptr<RecordTraversal> traversal;

    bool initialized = false;

    // Present 的 SyncInterval（与 RecordTraversal 同步）：1 = vsync，0 = 立即呈现。
    Uint32 sync_interval = 1;

    // 创建 D3D11 后端设备与交换链（create_swap_chain = false 时只建设备/上下文，供离屏模式）。
    bool create_d3d11(void* window_handle, int width, int height, bool create_swap_chain = true)
    {
        auto* factory = GetEngineFactoryD3D11();
        if (factory == nullptr)
        {
            return false;
        }

        // deferred contexts 必须在引擎创建时经 NumDeferredContexts 预创建并由
        // ppContexts[] 数组返回（后补 CreateDeferredContext 的 Begin 会阻塞）。
        // 注意第 3 参是裸 IDeviceContext** 数组，长度须 ≥ NumImmediate+NumDeferred。
        // NumImmediateContexts 保持默认 0（引擎自动视为 1，pContextInfo 允许为 null）。
        EngineD3D11CreateInfo engine_ci;
        engine_ci.NumDeferredContexts = requested_worker_threads;
        std::vector<IDeviceContext*> ctxs(1u + requested_worker_threads, nullptr);
        factory->CreateDeviceAndContextsD3D11(engine_ci, &device, ctxs.data());
        if (!device || !ctxs[0])
        {
            return false;
        }
        context = ctxs[0];
        deferred_contexts.clear();
        for (size_t i = 1; i < ctxs.size(); ++i)
        {
            deferred_contexts.emplace_back(ctxs[i]);
        }

        if (!create_swap_chain)
        {
            return true; // 离屏模式：只需设备/上下文，渲染目标由 initialize_offscreen 创建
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

    // 创建 D3D12 后端设备与交换链（create_swap_chain = false 时只建设备/上下文，供离屏模式）。
    bool create_d3d12(void* window_handle, int width, int height, bool create_swap_chain = true)
    {
        auto* factory = GetEngineFactoryD3D12();
        if (factory == nullptr)
        {
            return false;
        }

        // 见 D3D11 注释：deferred contexts 须随引擎创建预分配，经 ppContexts[] 返回。
        EngineD3D12CreateInfo engine_ci;
        engine_ci.NumDeferredContexts = requested_worker_threads;
        std::vector<IDeviceContext*> ctxs(1u + requested_worker_threads, nullptr);
        factory->CreateDeviceAndContextsD3D12(engine_ci, &device, ctxs.data());
        if (!device || !ctxs[0])
        {
            return false;
        }
        context = ctxs[0];
        deferred_contexts.clear();
        for (size_t i = 1; i < ctxs.size(); ++i)
        {
            deferred_contexts.emplace_back(ctxs[i]);
        }

        if (!create_swap_chain)
        {
            return true; // 离屏模式：只需设备/上下文，渲染目标由 initialize_offscreen 创建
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

    // 创建 Vulkan 后端设备与交换链（create_swap_chain = false 时只建设备/上下文，供离屏模式）。
    bool create_vulkan(void* window_handle, int width, int height, bool create_swap_chain = true)
    {
        auto* factory = GetEngineFactoryVk();
        if (factory == nullptr)
        {
            return false;
        }

        // 见 D3D11 注释：deferred contexts 须随引擎创建预分配，经 ppContexts[] 返回。
        EngineVkCreateInfo engine_ci;
        engine_ci.NumDeferredContexts = requested_worker_threads;
        engine_ci.DynamicHeapSize = dynamic_heap_size_for_slots();
        std::vector<IDeviceContext*> ctxs(1u + requested_worker_threads, nullptr);
        factory->CreateDeviceAndContextsVk(engine_ci, &device, ctxs.data());
        if (!device || !ctxs[0])
        {
            return false;
        }
        context = ctxs[0];
        deferred_contexts.clear();
        for (size_t i = 1; i < ctxs.size(); ++i)
        {
            deferred_contexts.emplace_back(ctxs[i]);
        }

        if (!create_swap_chain)
        {
            return true; // 离屏模式：只需设备/上下文，渲染目标由 initialize_offscreen 创建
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

    // F.1：创建离屏渲染目标（颜色 + 深度 + 读回 staging）。
    // 颜色格式与窗口交换链一致（RGBA8_UNORM_SRGB），使离屏出图与窗口显示同一颜色口径。
    bool create_offscreen_targets(int width, int height)
    {
        offscreen_width = static_cast<Uint32>(width);
        offscreen_height = static_cast<Uint32>(height);

        TextureDesc color_desc;
        color_desc.Name = "OffscreenColor";
        color_desc.Type = RESOURCE_DIM_TEX_2D;
        color_desc.Width = offscreen_width;
        color_desc.Height = offscreen_height;
        color_desc.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
        color_desc.BindFlags = BIND_RENDER_TARGET;
        color_desc.Usage = USAGE_DEFAULT;
        device->CreateTexture(color_desc, nullptr, &offscreen_color);
        if (!offscreen_color)
        {
            return false;
        }
        offscreen_rtv = offscreen_color->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
        if (!offscreen_rtv)
        {
            return false;
        }

        // 深度格式与 DG 交换链默认深度格式一致（TEX_FORMAT_D32_FLOAT）；PSO 的 DepthFunc
        // 用 GREATER + 清深度 0.0（反深度约定），与窗口路径一致。
        TextureDesc depth_desc;
        depth_desc.Name = "OffscreenDepth";
        depth_desc.Type = RESOURCE_DIM_TEX_2D;
        depth_desc.Width = offscreen_width;
        depth_desc.Height = offscreen_height;
        depth_desc.Format = TEX_FORMAT_D32_FLOAT;
        depth_desc.BindFlags = BIND_DEPTH_STENCIL;
        depth_desc.Usage = USAGE_DEFAULT;
        device->CreateTexture(depth_desc, nullptr, &offscreen_depth);
        if (!offscreen_depth)
        {
            return false;
        }
        offscreen_dsv = offscreen_depth->GetDefaultView(TEXTURE_VIEW_DEPTH_STENCIL);
        if (!offscreen_dsv)
        {
            return false;
        }

        // 读回 staging 纹理：GL 后端只允许映射 USAGE_STAGING 纹理（DG DeviceContextGLImpl
        // "Only staging textures can be mapped in OpenGL"），故四端统一走
        // 「color → staging → map」路径，而非直接映射渲染目标纹理。
        TextureDesc staging_desc;
        staging_desc.Name = "OffscreenReadback";
        staging_desc.Type = RESOURCE_DIM_TEX_2D;
        staging_desc.Width = offscreen_width;
        staging_desc.Height = offscreen_height;
        staging_desc.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
        staging_desc.Usage = USAGE_STAGING;
        staging_desc.CPUAccessFlags = CPU_ACCESS_READ;
        device->CreateTexture(staging_desc, nullptr, &offscreen_staging);
        if (!offscreen_staging)
        {
            return false;
        }

        // 读回同步用 fence：只有 VK/D3D12 的 staging Map 不会自动等 GPU（DG 官方警告），
        // 且只有这两个后端支持 FENCE_TYPE_GENERAL；D3D11/GL 的 Map 语义本身同步、无需 fence
        //（避免无谓的创建失败日志）。见 render_to_image 的 EnqueueSignal + Wait。
        if (backend == Backend::Vulkan || backend == Backend::D3D12)
        {
            FenceDesc fence_desc;
            fence_desc.Name = "OffscreenReadbackFence";
            fence_desc.Type = FENCE_TYPE_GENERAL;
            device->CreateFence(fence_desc, &offscreen_readback_fence);
        }
        return true;
        }

    // 组装 DgContext 并创建 RecordTraversal（窗口 / 离屏两模式共用）。
    // offscreen_target 为 nullptr → 窗口模式（RecordTraversal 每帧从 swap_chain 现取目标）。
    bool create_traversal(const backend::RenderTargetDesc& target_desc,
                          const backend::RenderTarget* offscreen_target)
    {
        DgContext dg_context{device.RawPtr(), context.RawPtr(), swap_chain.RawPtr(), sync_interval};
        switch (backend)
        {
            case Backend::D3D11: dg_context.backend_name = "D3D11"; break;
            case Backend::D3D12: dg_context.backend_name = "D3D12"; break;
            case Backend::OpenGL: dg_context.backend_name = "OpenGL"; break;
            case Backend::Vulkan: dg_context.backend_name = "Vulkan"; break;
        }
        dg_context.target_desc = target_desc;
        // v4 F.2 分叉判定依据：DG GL 后端不按 draw 重放 per-draw 状态（gl_backend.md §8.5）。
        dg_context.legacy_gl = backend == Backend::OpenGL;
        if (offscreen_target != nullptr)
        {
            dg_context.offscreen = true;
            dg_context.offscreen_target = *offscreen_target;
        }

        // E.1b/c：deferred contexts 已随各 create_*（D3D11/D3D12/Vulkan）在引擎创建时经
        // NumDeferredContexts 预创建（见各 create 注释）。把观察指针数组经 dg_context 交给
        // RecordTraversal（traversal 内 addref 拷贝保存，生命周期归本 Impl）。
        if (deferred_contexts.size() > 0)
        {
            asg::info("[render_engine] created {} deferred context(s) for worker recording",
                      deferred_contexts.size());
        }
        // 关键生命周期要求：raw 的存活必须覆盖下方 make_unique<RecordTraversal>(dg_context)
        // 的整个调用——dg_context.worker_contexts 指向 raw.data()（栈 buffer）。若 raw 在
        // if 块尾先析构，RecordTraversal 构造会读到悬空内存：调试堆下已 free 块填 0xDD、
        // 被复用的块填 0xCD，导致 worker_ctx 变成 0xDDDDDDDDDDDDDDDD 之类并在 deferred
        // Begin/AddRef 处崩溃。因此 raw 声明在 if 之外，随本函数作用域存活。
        std::vector<IDeviceContext*> raw;
        if (!deferred_contexts.empty())
        {
            raw.reserve(deferred_contexts.size());
            for (const auto& dctx : deferred_contexts)
            {
                raw.push_back(dctx.RawPtr());
            }
            dg_context.worker_contexts = raw.data();
            dg_context.num_worker_contexts = static_cast<Uint32>(raw.size());
        }
        traversal = std::make_unique<RecordTraversal>(dg_context);

        initialized = true;
        return true;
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

    // DG 引擎创建/枚举期会输出大量 info（如 Vulkan layers/extensions 清单）；在首个
    // 引擎创建前接管其日志回调，按 severity 映射进 pls Logger（info 默认隐藏）。
    install_dg_log_redirect();

    // E.1b/c：OpenGL 无 deferred context，忽略 threads；其余后端在引擎创建时预分配。
    impl_->requested_worker_threads = 0;
    if (impl_->backend == Backend::OpenGL)
    {
        if (num_worker_threads > 0)
        {
            asg::warn("[render_engine] OpenGL backend does not support deferred contexts; "
                      "ignoring {} worker thread(s)", num_worker_threads);
        }
    }
    else
    {
        impl_->requested_worker_threads = num_worker_threads;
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
    // vsync → Present 的 SyncInterval：1 = 等垂直同步（锁帧），0 = 立即呈现（不锁帧）。
    impl_->sync_interval = vsync ? 1u : 0u;

    // 渲染目标格式：窗口模式取交换链颜色/深度格式（F.1 起 PSO 只依赖格式，不再依赖交换链；
    // 离屏模式见 initialize_offscreen）。
    backend::RenderTargetDesc target_desc;
    if (impl_->swap_chain != nullptr)
    {
        const auto& sc_desc = impl_->swap_chain->GetDesc();
        target_desc.color_format = sc_desc.ColorBufferFormat;
        target_desc.depth_format = sc_desc.DepthBufferFormat;
    }
    return impl_->create_traversal(target_desc, nullptr);
}

uint32_t RenderEngine::num_deferred_contexts() const noexcept
{
    return static_cast<uint32_t>(impl_->deferred_contexts.size());
}

UserShaderState RenderEngine::user_shader_state(const std::string& shader_file) const
{
    // 未初始化（traversal 为空）或内部路径未建立时，一律视为"从未请求"——不虚构状态。
    return impl_->traversal ? impl_->traversal->user_shader_state(shader_file) : UserShaderState::NotRequested;
}

bool RenderEngine::initialize_offscreen(int width, int height, void* native_window_handle_for_gl,
                                        uint32_t num_worker_threads)
{
    if (impl_->initialized)
    {
        return true;
    }

    install_dg_log_redirect();

    // E.1b/c：OpenGL 无 deferred context，忽略 threads；其余后端在引擎创建时预分配。
    impl_->requested_worker_threads = 0;
    if (impl_->backend == Backend::OpenGL)
    {
        if (num_worker_threads > 0)
        {
            asg::warn("[render_engine] OpenGL backend does not support deferred contexts; "
                      "ignoring {} worker thread(s)", num_worker_threads);
        }
    }
    else
    {
        impl_->requested_worker_threads = num_worker_threads;
    }

    bool ok = false;
    switch (impl_->backend)
    {
        case Backend::D3D11:
            ok = impl_->create_d3d11(nullptr, width, height, /*create_swap_chain=*/false);
            break;
        case Backend::D3D12:
            ok = impl_->create_d3d12(nullptr, width, height, false);
            break;
        case Backend::Vulkan:
            ok = impl_->create_vulkan(nullptr, width, height, false);
            break;
        case Backend::OpenGL:
            // DG 的 OpenGL 后端没有「无窗口创建设备」API（只有 CreateDeviceAndSwapChainGL /
            // AttachToActiveGLContext，见 EngineFactoryOpenGL.h），必须给原生窗口句柄以取得
            // GL context。这里会顺带建一个真实交换链，但离屏路径不渲染它、也不 Present。
            ok = impl_->create_opengl(native_window_handle_for_gl, width, height);
            break;
    }
    if (!ok)
    {
        return false;
    }

    impl_->sync_interval = 1; // 离屏不 Present，SyncInterval 无实际作用
    impl_->offscreen = true;
    if (!impl_->create_offscreen_targets(width, height))
    {
        asg::error("[render_engine] failed to create offscreen render targets ({}x{})", width, height);
        return false;
    }

    backend::RenderTargetDesc target_desc;
    target_desc.color_format = TEX_FORMAT_RGBA8_UNORM_SRGB;
    target_desc.depth_format = TEX_FORMAT_D32_FLOAT;
    backend::RenderTarget target;
    target.rtv = impl_->offscreen_rtv;
    target.dsv = impl_->offscreen_dsv;
    target.width = impl_->offscreen_width;
    target.height = impl_->offscreen_height;
    const bool created = impl_->create_traversal(target_desc, &target);
    if (created)
    {
        asg::info("[render_engine] offscreen targets initialized {}x{}", width, height);
    }
    return created;
}

ref_ptr<Image> RenderEngine::render_to_image(const ref_ptr<View>& view)
{
    if (!impl_->initialized || !impl_->offscreen || !impl_->traversal)
    {
        return {};
    }

    // 渲染到离屏目标（record 内部：清屏 + 绘制 + Flush；不 Present）。
    // ⚠️ 必须判返回值：record 返回 false（空 view / 拿不到渲染目标）时**这一帧没画**，下面读回的
    // 是**未初始化**的离屏纹理 ⇒ 直接返回空图（调用方按"渲染失败"处理），而不是把垃圾像素当结果
    // 交给对拍 —— 否则会变成"假 PASS / 假 FAIL"（对拍最怕的静默错误）。
    if (!impl_->traversal->record(view))
    {
        asg::error("[render_engine] render_to_image: frame not recorded (empty view / no render target)");
        return {};
    }
    if (!impl_->offscreen_color || !impl_->offscreen_staging)
    {
        return {};
    }

    // 读回：color → staging → Map。GL 后端只允许映射 USAGE_STAGING 纹理（见
    // DeviceContextGLImpl::MapTextureSubresource），故四端统一走这条路径。
    CopyTextureAttribs copy_attribs(impl_->offscreen_color, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                                    impl_->offscreen_staging,
                                    RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    impl_->context->CopyTexture(copy_attribs);

    // 显式同步：VK/D3D12 下 staging 的 Map 不会自动等 GPU（DG 官方警告），故拷贝后
    // EnqueueSignal + Flush + Wait，确保读到的是本帧渲染结果而非旧数据。
    if (impl_->offscreen_readback_fence)
    {
        const Uint64 value = ++impl_->readback_fence_value;
        impl_->context->EnqueueSignal(impl_->offscreen_readback_fence, value);
        impl_->context->Flush();
        impl_->offscreen_readback_fence->Wait(value);
    }

    MappedTextureSubresource mapped;
    impl_->context->MapTextureSubresource(impl_->offscreen_staging, 0, 0, MAP_READ, MAP_FLAG_NONE,
                                          nullptr, mapped);
    if (mapped.pData == nullptr)
    {
        asg::error("[render_engine] offscreen readback failed (map returned null)");
        return {};
    }

    // 逐行拷贝（staging 的行 pitch 可能大于 w×4，须按 Stride 逐行取）。
    // Y 翻转：OpenGL 的 glReadPixels 原点在左下（GL 约定），DG 的 GL 后端
    // CopyTexture(default→staging) 直接按该行序写入 staging；而 D3D/VK 的行 0 是图像顶部。
    // 不翻转的话 GL 出图会上下颠倒（窗口显示路径由 DG 的 viewport 适配处理，不受影响）。
    const bool flip_y = impl_->backend == Backend::OpenGL;
    auto pixels = Array2D<ubvec4>::create(impl_->offscreen_width, impl_->offscreen_height);
    auto* dst = reinterpret_cast<uint8_t*>(pixels->data());
    const size_t row_bytes = static_cast<size_t>(impl_->offscreen_width) * 4;
    for (Uint32 y = 0; y < impl_->offscreen_height; ++y)
    {
        const Uint32 src_y = flip_y ? (impl_->offscreen_height - 1 - y) : y;
        std::memcpy(dst + static_cast<size_t>(y) * row_bytes,
                    static_cast<const uint8_t*>(mapped.pData) +
                        static_cast<size_t>(mapped.Stride) * src_y,
                    row_bytes);
    }
    impl_->context->UnmapTextureSubresource(impl_->offscreen_staging, 0, 0);

    // 帧收尾：**必须显式 FinishFrame**（离屏路径没有 Present 代劳）。DG 的动态内存（Map 出来的
    // 动态缓冲空间，含每个 per-draw 槽块）是在「帧结束」时回收的，窗口路径由 Present 内部触发；
    // 离屏不 Present → 不调用则动态堆只增不减，Vulkan 上实测连续若干帧后即报
    // 「Space in dynamic heap is exhausted」（v4 F.3 每帧最多写 4MB 槽数据，撞得更快）。
    // 调用时机：本帧全部命令（含 deferred 提交的 command list）已 Flush + fence 等待之后。
    // 代价：本帧动态资源与已 Commit 绑定在下一帧须重新写入/Commit——两条路径本就每帧全量
    // Map 槽 + 逐 draw Commit，故无额外要求。
    impl_->context->FinishFrame();

    // 字节已是 sRGB 编码（离屏颜色纹理为 UNORM_SRGB，与显示口径一致），写 PNG 无需再处理。
    // format 用 RGBA8 UNORM 的 VkFormat 数值（37），与 asg_data_bridge 的解码产物一致。
    auto image = Image::create(pixels);
    image->format = 37;
    return image;
}

bool RenderEngine::is_offscreen() const noexcept
{
    return impl_->offscreen;
}

bool RenderEngine::render_frame(const ref_ptr<View>& view)
{
    if (!impl_->initialized || !impl_->traversal)
    {
        return false;
    }

    // 场景为空（view == nullptr）时 RecordTraversal::record 直接返回，不做任何 GL 动作
    //（不初始化/清屏/Flush），见 record_traversal.cpp 注释。首个带 view 的帧才完成惰性初始化。
    const bool recorded = impl_->traversal->record(view);

    // ⚠️ Present 与"是否画了内容"**解耦**：即使本帧无内容也照常 Present —— 跳过 Present 会改变
    // 交换链状态机（2026-09 的 GL 修复正是**删掉**了 set_skip_next_present 那条路），不能为了
    // "别显示空帧"在这里省掉 Present。调用方按返回值决定"要不要显示窗口"。
    // RenderEngine 持有 swap_chain 强引用（DgContext 内部持有）。
    ISwapChain* sc = impl_->swap_chain.RawPtr();
    if (sc != nullptr)
    {
        sc->Present(impl_->sync_interval);
    }
    return recorded;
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

} // namespace asg
