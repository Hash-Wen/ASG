// RenderEngine 实现：封装 Diligent Engine 的设备/交换链，负责设备生命周期与呈现。
// 绘制链路已拆到 backend/record_traversal（场景遍历 → DG 命令），本类只保留
// 「设备 + 交换链 + 呈现」职责（roadmap_v2.md 2.3 拆分结论）。

#include <asg/backend/render_engine.h>

#include <asg/backend/record_traversal.h>
#include <asg/app/view.h>
#include <asg/config/settings.h>
#include <asg/io/shader_path.h> // v7 C21：shader 根目录（显式 API）
#include <asg/core/array2d.h>
#include <asg/io/logger.h>
#include <asg/maths/vec4.h>
#include <asg/state/image.h>
#include <asg/state/render_settings.h>

#include "dg_context.h"
#include "draw_item.h"
#include "prep_pool.h"
#include "upload_stats.h"
#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/Fence.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/SwapChain.h"
#include "Graphics/GraphicsEngine/interface/Texture.h"
#include "Graphics/GraphicsEngineD3D12/interface/EngineFactoryD3D12.h"
#include "Graphics/GraphicsEngineOpenGL/interface/EngineFactoryOpenGL.h"
#include "Graphics/GraphicsEngineVulkan/interface/EngineFactoryVk.h"
// ⚠️ `ASG_HAS_DILIGENT_WEBGPU` 由 CMake 按 DG 的实际构建决定：
//    `ASG_DILIGENT_MODE=source` + `ASG_DILIGENT_WEBGPU=OFF` 时 DG 根本没编 WebGPU，
//    此时连头文件都不存在（`error C1083`）⇒ 必须整体跳过，否则链接期
//    `LNK2001: 无法解析的外部符号 GetEngineFactoryWebGPU`（2026-12-03 实测）。
//    `install` 模式恒为 1（历史行为不变）。
#if ASG_HAS_DILIGENT_WEBGPU
#include "Graphics/GraphicsEngineWebGPU/interface/EngineFactoryWebGPU.h"
#endif
#include "Platforms/interface/NativeWindow.h"
#include "Primitives/interface/DebugOutput.h"

#include <cassert>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace asg
{

namespace
{
using namespace Diligent;

// 动态堆大小（Vulkan / D3D12）：覆盖「MVP / 光照等动态 cbuffer」的 2 帧在途用量 + 余量。
//
// v8（2026-11-24）：DrawItem 槽缓冲改用 `USAGE_DEFAULT` + `UpdateBuffer`（不再占 dynamic heap）
// ⇒ 本函数**与槽位通道无关**，只服务帧级 cbuffer。下面的 `k_slot_worst` 保留仅作历史上限参考
//（DG 默认 8 MB 在「2 帧在途 + 上传」下余量偏紧，故仍放大到 12 MB）。
Uint32 dynamic_heap_size_for_slots()
{
    constexpr Uint32 k_slot_worst = backend::k_draw_item_max_blocks * backend::k_draw_item_slots_per_block *
                                    backend::k_draw_item_slot_size; // 4MB
    constexpr Uint32 k_default_heap = 8u << 20;
    constexpr Uint32 k_headroom = 4u << 20;
    constexpr Uint32 k_wanted = k_slot_worst * 2 + k_headroom; // 按 2 帧在途
    return k_wanted > k_default_heap ? k_wanted : k_default_heap;
}

// DG 日志重定向到 asg Logger（severity 映射 + 级别过滤），避免 DG info 刷屏：
//   - DG INFO   → asg::debug（默认 Level::Info 不显示；设环境变量 ASG_DG_INFO=1 时
//     提级为 asg::info 保留完整 DG 信息）
//   - DG WARNING/ERROR/FATAL → asg::warn / error / fatal
// 用 asg Logger 的过滤/前缀体系统一输出（warn 起走 stderr），不再让 DG 默认回调
// 直接写 stdout。
// v7 `C20`：DG INFO 是否提级为 `asg::info`（原 `ASG_DG_INFO` 环境变量，改为
// `RenderSettings::dg_info`）。回调是 C 风格自由函数、拿不到引擎实例 ⇒ 用本 TU 的静态量承接；
// 由 `RenderEngine::initialize*` 在创建设备**之前**写入。
bool g_dg_info_verbose = false;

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
    switch (severity)
    {
        case Diligent::DEBUG_MESSAGE_SEVERITY_INFO:
            if (g_dg_info_verbose)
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

    // 销毁顺序加固（v6 V6.3 M2；`docs/planning/mt_upload.md` §10.2 `Q3`）
    // -------------------------------------------------------------------
    // 为什么需要显式析构：Impl 的成员按**逆声明序**析构。"GPU 资源持有者先于 `device` 释放"
    // 目前**只靠成员声明顺序**（`device` 声明在最前 ⇒ 最后析构），**没有任何断言兜底** ——
    // 一旦将来重排成员（例如把持缓存的 `traversal` 挪到 `device` 之前），就会变成 `device` 先亡、
    // 缓存与靶再在**已释放的设备**上释放 GPU 资源 ⇒ 静默 UB / 崩溃。
    // 显式析构函数的**函数体先于任何成员析构执行** ⇒ 在这里按"先收 GPU 资源持有者、后留
    // `device`"显式收口，顺序不再依赖声明顺序；末尾断言兜底，防将来有人在别处又把它们填回来。
    ~Impl()
    {
        // 1) CPU 准备的 worker 线程：**最先停**。它不碰 GPU，但必须赶在 `device` / `context`
        //    之前（§10.2 `Q3` ②「停线程 → 等 device 空闲 → 再析构」；`gl_backend.md` §8.11 有
        //    worker context 悬垂的前车之鉴）。`shutdown()` 幂等，且 `IThreadPool::Release` 会 join。
        prep_pool.shutdown();
        // 2) 绘制链路：内部持几何 / 纹理 / IBL 缓存 + 全部 PSO / SRB —— 最大宗的 GPU 资源。
        traversal.reset();
        // 3) 固定靶结构里的观察指针先断（它指向下面两块靶，避免留下悬垂 raw）。
        fixed_target_.rtv = nullptr;
        fixed_target_.dsv = nullptr;
        use_fixed_target_ = false;
        // 4) 窗口 MSAA 自建靶（RTV / DSV / 纹理）。
        window_msaa_rtv = nullptr;
        window_msaa_dsv = nullptr;
        window_msaa_color = nullptr;
        window_msaa_depth = nullptr;
        // 5) 离屏靶（RTV / DSV / 纹理 / staging / resolve / fence）。
        offscreen_rtv = nullptr;
        offscreen_dsv = nullptr;
        offscreen_color = nullptr;
        offscreen_depth = nullptr;
        offscreen_staging = nullptr;
        offscreen_resolve = nullptr;
        offscreen_readback_fence = nullptr;
        // 6) 交换链与 worker deferred contexts（同样持 `device` 引用）。
        swap_chain = nullptr;
        deferred_contexts.clear();

        // 兜底断言：显式释放后这些持有者必须已空 —— 若非空，它们仍会在 `device` **之后**析构
        //（正是本节要防的雷）。走到这里 `device` / `context` 必须还在（成员析构随后进行）。
        assert(!prep_pool.created());
        assert(traversal == nullptr);
        assert(!swap_chain);
        assert(deferred_contexts.empty());
        assert(!offscreen_color && !offscreen_rtv && !offscreen_depth && !offscreen_dsv &&
               !offscreen_staging && !offscreen_resolve && !offscreen_readback_fence);
        assert(!window_msaa_color && !window_msaa_rtv && !window_msaa_depth && !window_msaa_dsv);
        assert(!initialized || device);
    }

    Backend backend;

    RefCntAutoPtr<IRenderDevice> device;
    RefCntAutoPtr<IDeviceContext> context;
    RefCntAutoPtr<ISwapChain> swap_chain;

    // v6 V6.3 M3a：CPU 准备的并行派发件（DG `IThreadPool` 薄封装，**惰性**创建 —— 没有未命中
    // 就不起线程 ⇒ `--stream 0` 零扰动）。声明位在 `device` 之后 ⇒ 逆序析构时先于 `device`；
    // 显式析构函数体第一条另有 `shutdown()`（双保险 + 断言，见上方 dtor）。
    backend::PrepPool prep_pool;

    // E.1b：worker 并行录制用的 deferred contexts（仅 VK / D3D12；OpenGL 与 WebGPU 不支持，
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
    // v6 V6.4（MSAA）：sample_count > 1 时颜色靶是多采样的，**不能直接 CopyTexture 读回**
    //（resolve 要求目标非多采样）⇒ 多一层单采样靶承接 resolve，读回从它拷贝。
    // sample_count == 1 时为 null（不进 resolve 分支，零扰动是构造性的）。
    RefCntAutoPtr<ITexture> offscreen_resolve;
    // 读回同步 fence（见 create_offscreen_targets / render_to_image 注释）：
    // 仅 VK/D3D12 创建；fence 值单调递增（每次读回 +1）。
    RefCntAutoPtr<IFence> offscreen_readback_fence;
    Uint64 readback_fence_value = 0;
    Uint32 offscreen_width = 0;
    Uint32 offscreen_height = 0;

    // v6 V6.4（MSAA）**窗口路径**资源：交换链图像是单采样（SwapChainDesc 无采样字段）⇒ 开 MSAA
    // 只能**自建多采样靶**渲染、帧内 resolve 回后备缓冲。靶尺寸跟交换链，resize 时重建。
    // sample_count == 1 时全为 null（不进 resolve 分支，零扰动是构造性的）。
    RefCntAutoPtr<ITexture> window_msaa_color;
    RefCntAutoPtr<ITextureView> window_msaa_rtv;
    RefCntAutoPtr<ITexture> window_msaa_depth;
    RefCntAutoPtr<ITextureView> window_msaa_dsv;

    // **固定渲染靶**（两模式共用；`use_fixed_target_` 为 false 时无效）：
    // 被 RecordTraversal 以**观察指针**持有 ⇒ 只允许**就地改写**（换成员地址会让 traversal 指向
    // 旧的栈/临时对象），故声明为成员、创建 traversal 后不再改地址。
    backend::RenderTarget fixed_target_;
    bool use_fixed_target_ = false;

    // 绘制链路（C4 拆分）：场景遍历 → DG 命令。持 DG 资源观察指针，生命周期归本类。
    std::unique_ptr<RecordTraversal> traversal;

    bool initialized = false;

    // v6 V6.3 M1：本帧上行耗时（毫秒）。每帧边界取走累加器，见 upload_stats.h。
    double last_upload_ms_ = 0.0;

    // v6 V6.3 M3b：分帧额度的两个本帧读数（同 `last_upload_ms_` 的口径：帧边界取走累加器）。
    std::uint64_t last_deferred_uploads_ = 0;
    std::uint64_t last_skipped_draws_ = 0;
    // v6 V6.5 步 2：本帧**提交**的 draw 调用数（同口径：帧边界取走累加器）。
    std::uint64_t last_draw_calls_ = 0;

    // v7 V7.1：帧内 compute pass（`render_frame` 在 graphics 录制之前按序 dispatch）。
    std::vector<ref_ptr<ComputePass>> compute_passes;
    std::uint64_t last_compute_dispatches_ = 0;

    // v6 V6.3 M3b：**生效**的分帧额度（`RenderSettings::upload_budget_per_frame`；`0` = 不限）。
    // 单独立一份的理由与 `sample_count_` 相同：它是"请求 → 生效"链路上的一环，诊断时要有处可查，
    // 而不是只藏在路径的成员里。下发时机 = `initialize*`，早于 `create_*`（`create_traversal`）⇒
    // 装配 DgContext 时读到的就是生效值。
    std::uint32_t upload_budget_per_frame_ = 0;

    // v7 `V7.2`：**生效**的 GPU 剔除开关（`RenderSettings::gpu_cull`；默认 false = 零扰动）。
    // 下发时机同 `upload_budget_per_frame_`：`initialize*` 早于 `create_*` ⇒ 装配 DgContext 时读到生效值。
    bool gpu_cull_ = false;

    // v7 阴影：阴影图边长（0 = 关闭）。下发时机同 `gpu_cull_`（initialize* 早于 create_*）。
    std::uint32_t shadow_map_size_ = 0;

    // v7 `V7.10` 色调映射（0 = 关闭）。下发时机同上。
    std::uint32_t tone_map_ = 0;
    bool gpu_markers_ = false; // v7 `V7.8`：GPU 调试标记（`RenderSettings::gpu_markers`）
    float exposure_ = 1.0f;
    float white_point_ = 3.0f;


    // v7 `C20`：**生效**的每帧 bench 统计开关（`RenderSettings::bench`；原 `ASG_BENCH` 环境变量）。
    bool bench_ = false;

    // Present 的 SyncInterval（与 RecordTraversal 同步）：1 = vsync，0 = 立即呈现。
    Uint32 sync_interval = 1;

    // v6 V6.4（MSAA）：**实际生效**的采样数（单一真源）——能力协商后的结果，PSO / 渲染靶 /
    // 读回路径全读它。默认 1（关闭）。
    Uint32 sample_count_ = 1;

    // 采样数能力协商（DG 官方 Tutorial17 口径）：颜色 ∩ 深度 `SampleCounts`，请求 4 时
    // 优先 4 → 再 2 → 否则回落 1 并告警。只硬编码 1 / 4 两档（`M2`）⇒ PSO 变体数 ×2 封顶。
    // 必须在设备创建后、建靶/建 PSO 前调用（需要 IRenderDevice 查格式能力）。
    Uint32 negotiate_sample_count(Uint32 requested)
    {
        if (requested <= 1)
        {
            return 1;
        }
        if (requested != 4)
        {
            asg::warn("[render_engine] MSAA {} 不是支持档位（只支持 1 / 4），按 1 处理", requested);
            return 1;
        }

        const auto& color_info = device->GetTextureFormatInfoExt(TEX_FORMAT_RGBA8_UNORM_SRGB);
        const auto& depth_info = device->GetTextureFormatInfoExt(TEX_FORMAT_D32_FLOAT);
        const Uint32 supported =
            static_cast<Uint32>(color_info.SampleCounts) & static_cast<Uint32>(depth_info.SampleCounts);

        Uint32 actual = 1;
        if ((supported & SAMPLE_COUNT_4) != 0)
        {
            actual = 4;
        }
        else if ((supported & SAMPLE_COUNT_2) != 0)
        {
            actual = 2;
        }
        if (actual != requested)
        {
            asg::warn("[render_engine] MSAA {} 不被支持（颜色∩深度 SampleCounts=0x{:x}），回落到 {}",
                      requested, supported, actual);
        }
        return actual;
    }

    // （D3D11 后端已于 2026-11-23 移除，见 `backlog.md` 同日条与 render_engine.h 的枚举注释。）

    // 创建 D3D12 后端设备与交换链（create_swap_chain = false 时只建设备/上下文，供离屏模式）。
    bool create_d3d12(void* window_handle, int width, int height, bool create_swap_chain = true)
    {
        auto* factory = GetEngineFactoryD3D12();
        if (factory == nullptr)
        {
            return false;
        }

        // deferred contexts 须随引擎创建预分配，经 ppContexts[] 返回（后补 CreateDeferredContext
        // 的 Begin 会阻塞）。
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
        // UNORM_SRGB 后四端的 clear/输出颜色在屏幕上一致。
        sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM_SRGB;

        NativeWindow native_window{window_handle};
        factory->CreateSwapChainD3D12(device, context, sc_desc, FullScreenModeDesc{}, native_window, &swap_chain);
        return swap_chain != nullptr;
    }

    // 创建 WebGPU 后端设备与交换链（create_swap_chain = false 时只建设备/上下文，供离屏模式）。
    //
    // ⚠️ 与另外三端的差异：
    //   ① **不支持 deferred context**（DG 的 WebGPU 后端 `MultithreadedResourceCreation` 与
    //      `ShaderResourceRuntimeArrays` 均 DISABLED）⇒ `NumDeferredContexts` 固定 0，
    //      worker 并行录制降级为单线程（`requested_worker_threads` 在此端被忽略）；
    //   ② `CreateSwapChainWebGPU` 没有 `FullScreenModeDesc` 参数（D3D12 / VK 有）。
    bool create_webgpu(void* window_handle, int width, int height, bool create_swap_chain = true)
    {
#if !ASG_HAS_DILIGENT_WEBGPU
        // DG 本次构建没编 WebGPU（`ASG_DILIGENT_MODE=source` + `ASG_DILIGENT_WEBGPU=OFF`）。
        // 明确报错而不是静默失败 —— 用户选了 `-m webgpu` 需要知道原因。
        (void)window_handle; (void)width; (void)height; (void)create_swap_chain;
        asg::error("[webgpu] 本次构建未包含 WebGPU 后端："
                   "configure 时加了 `-DASG_DILIGENT_WEBGPU=OFF`（默认 OFF，因 Dawn 的 submodule 有 10+ GB）。"
                   "重新配置并加 `-DASG_DILIGENT_WEBGPU=ON` 可启用四端。");
        return false;
#else
        auto* factory = GetEngineFactoryWebGPU();
        if (factory == nullptr)
        {
            return false;
        }

        // ⚠️ 该端 `MultithreadedResourceCreation` 为 DISABLED ⇒ **没有 deferred context**：
        //    `--threads N` 在此端被忽略（并行录制降级为单线程）。显式告警，避免"以为开了多线程"。
        if (requested_worker_threads > 0)
        {
            asg::warn("[webgpu] --threads {} ignored: DG's WebGPU backend has no deferred contexts "
                      "(MultithreadedResourceCreation is DISABLED)",
                      requested_worker_threads);
        }
        EngineWebGPUCreateInfo engine_ci;
        engine_ci.NumDeferredContexts = 0;
        IDeviceContext* ctxs[1] = {nullptr};
        factory->CreateDeviceAndContextsWebGPU(engine_ci, &device, ctxs);
        if (!device || !ctxs[0])
        {
            return false;
        }
        context = ctxs[0];
        deferred_contexts.clear();

        if (!create_swap_chain)
        {
            return true; // 离屏模式：只需设备/上下文，渲染目标由 initialize_offscreen 创建
        }

        SwapChainDesc sc_desc;
        sc_desc.Width = static_cast<Uint32>(width);
        sc_desc.Height = static_cast<Uint32>(height);
        // sRGB 交换链表面：与四端显示路径对齐（见 D3D12 同处注释）。
        sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM_SRGB;

        NativeWindow native_window{window_handle};
        factory->CreateSwapChainWebGPU(device, context, sc_desc, native_window, &swap_chain);
        return swap_chain != nullptr;
#endif // ASG_HAS_DILIGENT_WEBGPU
    }

    // 创建 Vulkan 后端设备与交换链（create_swap_chain = false 时只建设备/上下文，供离屏模式）。
    bool create_vulkan(void* window_handle, int width, int height, bool create_swap_chain = true)
    {
        auto* factory = GetEngineFactoryVk();
        if (factory == nullptr)
        {
            return false;
        }

        // deferred contexts 须随引擎创建预分配，经 ppContexts[] 返回（后补 CreateDeferredContext
        // 的 Begin 会阻塞）。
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
        // UNORM_SRGB 后四端的 clear/输出颜色在屏幕上一致。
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
        // asg 投影矩阵/深度设置为 [0,1] 反深度约定（near→1.0, far→0.0）+ PSO
        // DepthFunc=GREATER + ClearDepth=0.0。设 ZeroToOneNDZ=true 后 GL 用
        // glClipControl(GL_ZERO_TO_ONE)，NDC Z 对齐 [0,1]，shader 也由 DG 按 NDC.MinZ
        // 适配，与 D3D/VK 完全一致。
        engine_ci.ZeroToOneNDZ = true;

        SwapChainDesc sc_desc;
        sc_desc.Width = static_cast<Uint32>(width);
        sc_desc.Height = static_cast<Uint32>(height);
        // sRGB 交换链表面：对齐各后端显示路径（2026-09，gl_minimal 实验 J 验证）。
        // GL 默认 UNORM 表面与其他后端 UNORM 显示亮度不一致（sRGB decode 差异）；统一用
        // UNORM_SRGB 后四端的 clear/输出颜色在屏幕上一致。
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
        // v6 V6.4：采样数与 PSO 的 SmplDesc.Count 同源（都取 sample_count_）⇒ 一致由构造保证。
        color_desc.SampleCount = sample_count_;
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
        // 深度靶同样按采样数建，且**不 resolve**（我们不读深度；与 VSG / DG Tutorial17 一致）。
        depth_desc.SampleCount = sample_count_;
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

        // v6 V6.4（MSAA）：多采样颜色靶**不能**作为 CopyTexture 的源（resolve 要求目标非多采样）
        // ⇒ 额外建一张单采样靶承接 resolve，读回从它拷贝。sample_count == 1 时不建（构造性零扰动）。
        // 格式与颜色靶同（都是 sRGB），故后续 staging 的格式无需随后端分叉（离屏路径源/目标同格式，
        // 不涉及交换链那条「D3D 的 sRGB 只在 RTV 视图上」的 typeless 特例）。
        if (sample_count_ > 1)
        {
            TextureDesc resolve_desc;
            resolve_desc.Name = "OffscreenResolve";
            resolve_desc.Type = RESOURCE_DIM_TEX_2D;
            resolve_desc.Width = offscreen_width;
            resolve_desc.Height = offscreen_height;
            resolve_desc.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
            resolve_desc.BindFlags = BIND_RENDER_TARGET; // resolve 目标
            resolve_desc.Usage = USAGE_DEFAULT;
            device->CreateTexture(resolve_desc, nullptr, &offscreen_resolve);
            if (!offscreen_resolve)
            {
                return false;
            }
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
        // 且只有这两个后端支持 FENCE_TYPE_GENERAL；GL 的 Map 语义本身同步、无需 fence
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

    // v6 V6.4（MSAA）窗口路径：自建多采样颜色 + 深度靶（交换链图像是单采样，DG 的
    // SwapChainDesc 无采样字段）。recipe 逐条照 `msaa_probe` 的 `P3`（四端实测通过）：
    //   · ⚠️ **D3D 端颜色靶必须建 `TYPELESS`** + 用**显式 sRGB 的 RTV 视图**渲染：D3D 的交换链
    //     图像本身不是 sRGB（sRGB 只在 RTV 视图上），而 `ResolveSubresource` 要求源/目标格式
    //     **精确相同或 typeless**（`VerifyResolveTextureSubresourceAttribs`）⇒ 直接建
    //     `RGBA8_UNORM_SRGB` 会被格式检查打回。VK / GL 的交换链图像本就是 sRGB ⇒ 直接 sRGB 建。
    //   · `ClearValue.Format` 显式给 sRGB：typeless 资源靠它让 DG/后端知道清屏按哪个格式解析。
    //   · 深度靶同采样数建、**不 resolve**（不读深度；MSAA 深度测试本身正确，`P2` 已定论）。
    bool create_window_msaa_targets(int width, int height)
    {
        const bool is_d3d = (backend == Backend::D3D12);

        TextureDesc color_desc;
        color_desc.Name = "WindowMsaaColor";
        color_desc.Type = RESOURCE_DIM_TEX_2D;
        color_desc.Width = static_cast<Uint32>(width);
        color_desc.Height = static_cast<Uint32>(height);
        color_desc.MipLevels = 1;
        color_desc.Format = is_d3d ? TEX_FORMAT_RGBA8_TYPELESS : TEX_FORMAT_RGBA8_UNORM_SRGB;
        color_desc.ClearValue.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
        color_desc.BindFlags = BIND_RENDER_TARGET;
        color_desc.SampleCount = sample_count_;
        device->CreateTexture(color_desc, nullptr, &window_msaa_color);
        if (!window_msaa_color)
        {
            return false;
        }

        // 显式 sRGB 的 RTV 视图（typeless 靶**必须**给定视图格式；非 D3D 端与默认视图等价）。
        TextureViewDesc color_view;
        color_view.ViewType = TEXTURE_VIEW_RENDER_TARGET;
        color_view.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
        window_msaa_color->CreateView(color_view, &window_msaa_rtv);
        if (!window_msaa_rtv)
        {
            return false;
        }

        TextureDesc depth_desc;
        depth_desc.Name = "WindowMsaaDepth";
        depth_desc.Type = RESOURCE_DIM_TEX_2D;
        depth_desc.Width = static_cast<Uint32>(width);
        depth_desc.Height = static_cast<Uint32>(height);
        depth_desc.MipLevels = 1;
        depth_desc.Format = TEX_FORMAT_D32_FLOAT;
        depth_desc.ClearValue.Format = TEX_FORMAT_D32_FLOAT;
        depth_desc.BindFlags = BIND_DEPTH_STENCIL;
        depth_desc.SampleCount = sample_count_;
        device->CreateTexture(depth_desc, nullptr, &window_msaa_depth);
        if (!window_msaa_depth)
        {
            return false;
        }
        window_msaa_dsv = window_msaa_depth->GetDefaultView(TEXTURE_VIEW_DEPTH_STENCIL);
        return window_msaa_dsv != nullptr;
    }

    // 把窗口 MSAA 靶**就地**写进 fixed_target_（RecordTraversal 以观察指针持有它 ⇒ 不许换地址）。
    void bind_window_msaa_target()
    {
        fixed_target_.rtv = window_msaa_rtv;
        fixed_target_.dsv = window_msaa_dsv;
        fixed_target_.width = static_cast<Uint32>(window_msaa_color->GetDesc().Width);
        fixed_target_.height = window_msaa_color->GetDesc().Height;
        use_fixed_target_ = true;
    }

    // 组装 DgContext 并创建 RecordTraversal（窗口 / 离屏两模式共用）。
    // fixed_target 为 nullptr → 窗口模式（RecordTraversal 每帧从 swap_chain 现取目标）。
    bool create_traversal(const backend::RenderTargetDesc& target_desc,
                          const backend::RenderTarget* fixed_target)
    {
        DgContext dg_context{device.RawPtr(), context.RawPtr(), swap_chain.RawPtr(), sync_interval};
        switch (backend)
        {
            case Backend::D3D12: dg_context.backend_name = "D3D12"; break;
            case Backend::OpenGL: dg_context.backend_name = "OpenGL"; break;
            case Backend::Vulkan: dg_context.backend_name = "Vulkan"; break;
            case Backend::WebGPU: dg_context.backend_name = "WebGPU"; break;
        }
        dg_context.target_desc = target_desc;
        // v4 F.2 分叉判定依据：DG GL 后端不按 draw 重放 per-draw 状态（gl_backend.md §8.5）。
        // v7 `M7`：**GL 走现代路径**（`ModernPath`），`GlCompatPath` 退役。
        // 依据：`C22`/`C23` 推翻「GL 不重放 per-draw 状态」；`M2`/`M3`/`M6` 把 GL 的 SSBO /
        // GPU 剔除 / 属性额度（4/16）对齐现代端；`M7` 步①②③ 让现代 shader 可在 GL 上编译。
        // ⚠️ 已知差异：天空/地平线（见 `docs/decisions/backlog.md` 2026-10-20 条），
        //    由用户在四端对比中定位后修复。
        // 固定靶：传**地址**（不拷贝）—— 靶结构由本 Impl 持有（`fixed_target_`），resize 时就地
        // 改写即可让 RecordTraversal 看到新靶，无需任何更新入口。
        dg_context.fixed_target = fixed_target;

        // E.1b/c：deferred contexts 已随各 create_*（D3D12/Vulkan）在引擎创建时经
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
        // v6 V6.3 M3a：CPU 准备的并行派发件（观察指针，生命周期归本 Impl；析构序见 Impl 的
        // 显式析构第 1 条）。四端通用 —— 准备是纯数据，与 GL 的"worker 不能建资源"不冲突。
        dg_context.prep_pool = &prep_pool;
        // v6 V6.3 M3b：分帧额度（值拷贝；路径构造时抄走自己的成员）。四端都下发 —— **是否采纳
        // 由路径自己决定**：现代路径采纳，GL 路径显式忽略（理由见 `render_settings.h`）。
        dg_context.upload_budget_per_frame = upload_budget_per_frame_;
        // v7 `V7.2`：GPU 剔除（路径构造期抄走；GL 路径不采纳）。
        dg_context.gpu_cull = gpu_cull_;
        dg_context.shadow_map_size = shadow_map_size_;
        // v7 `V7.10`：色调映射（同 `gpu_cull` 的下发时机：initialize* 早于 create_*）。
        dg_context.tone_map = tone_map_;
        dg_context.gpu_markers = gpu_markers_;
        dg_context.exposure = exposure_;
        dg_context.white_point = white_point_;
        dg_context.bench = bench_;
        traversal = std::make_unique<RecordTraversal>(dg_context);

        initialized = true;
        return true;
    }
};

RenderEngine::RenderEngine(Backend backend) : impl_(std::make_unique<Impl>(backend)) {}

RenderEngine::~RenderEngine() = default;

std::optional<RenderEngine::Backend> backend_from_name(std::string_view name)
{
    if (name == "d3d12")
    {
        return RenderEngine::Backend::D3D12;
    }
    if (name == "webgpu")
    {
        return RenderEngine::Backend::WebGPU;
    }
    if (name == "gl" || name == "opengl")
    {
        return RenderEngine::Backend::OpenGL;
    }
    if (name == "vk" || name == "vulkan")
    {
        return RenderEngine::Backend::Vulkan;
    }
    return std::nullopt;
}

RenderEngine::Backend backend_from_name(std::string_view name, RenderEngine::Backend fallback)
{
    if (const auto parsed = backend_from_name(name))
    {
        return *parsed;
    }
    if (!name.empty())
    {
        // 旧实现（各示例自己那份 `parse_backend`）会**静默**把未知 token 当成某个后端 ⇒ `-m vk2`
        // 这种拼错永远查不出来。这里改为 fail-loud：告警 + 用调用方给的 fallback。
        warn("[render_engine] unknown backend token '{}' (expect d3d12 / vk / gl / webgpu); using fallback", name);
    }
    return fallback;
}

bool RenderEngine::initialize(void* native_window_handle, int width, int height, bool vsync,
                              uint32_t num_worker_threads, ref_ptr<const Settings> settings,
                              std::string shader_dir)
{
    if (impl_->initialized)
    {
        return true;
    }

    // v7 `C21`：shader 根目录（显式 API，替代已删除的 `ASG_SHADER_PATH`）。必须在任何 shader 加载之前。
    // 空串 = 不改动（保持调用方可能已设的值 / 内置查找顺序）。
    if (!shader_dir.empty())
    {
        asg::set_shader_root(std::move(shader_dir));
    }

    // DG 引擎创建/枚举期会输出大量 info（如 Vulkan layers/extensions 清单）；在首个
    // 引擎创建前接管其日志回调，按 severity 映射进 asg Logger（info 默认隐藏）。
    install_dg_log_redirect();

    // v6 V6.16（`X6`）：配置链在**构造期读一次**（口径 = 构造快照，`decisions.md` `D106` 的 `A2`）。
    //   链为空 / 链上没有 `"render"` 段 ⇒ `find` 返 `nullopt` ⇒ 用 `RenderSettings` 的**成员
    //   默认值**（1× / 自动 worker / 不限额度）⇒ 零扰动是**构造性**的（不靠测）。
    const RenderSettings settings_block =
        settings ? settings->find<RenderSettings>().value_or(RenderSettings{}) : RenderSettings{};

    // v6 V6.4（MSAA）：请求档位在此**只记录**，能力协商必须等设备就绪（见下方 negotiate）。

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

    // v6 V6.3 M3a：CPU 准备并行度（`0` = 自动 / `1` = 串行 / `N` = N）。四端**都**适用 ——
    // 准备阶段是纯数据（不碰设备），GL 的"worker 不能建资源"约束不影响它（§9 ① vs ②）。
    impl_->prep_pool.set_workers(settings_block.prep_workers);

    // v6 V6.3 M3b：分帧额度（`0` = 不限 = 默认 = 现状）。**必须在下方 create_* 之前**（
    // `create_traversal` 装配 DgContext 时读它，路径构造期抄走）。
    impl_->upload_budget_per_frame_ = settings_block.upload_budget_per_frame;
    // v7 `V7.2`：GPU 剔除开关（同 `upload_budget_per_frame_`：必须早于下方 create_*）。
    impl_->gpu_cull_ = settings_block.gpu_cull;
    impl_->shadow_map_size_ = settings_block.shadow_map_size;
    impl_->tone_map_ = settings_block.tone_map;
    impl_->gpu_markers_ = settings_block.gpu_markers;
    impl_->exposure_ = settings_block.exposure;
    impl_->white_point_ = settings_block.white_point;
    // v7 `C20`：bench 统计 + DG INFO 提级（同属引擎级开关，同一条链路下发）。
    impl_->bench_ = settings_block.bench;
    g_dg_info_verbose = settings_block.dg_info;

    bool ok = false;
    switch (impl_->backend)
    {
        case Backend::Vulkan:
            ok = impl_->create_vulkan(native_window_handle, width, height);
            break;
        case Backend::OpenGL:
            ok = impl_->create_opengl(native_window_handle, width, height);
            break;
        case Backend::D3D12:
            ok = impl_->create_d3d12(native_window_handle, width, height);
            break;
        case Backend::WebGPU:
            ok = impl_->create_webgpu(native_window_handle, width, height);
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

    // v6 V6.4（MSAA）：设备已就绪 ⇒ 能力协商（颜色 ∩ 深度 SampleCounts，优先 4 → 再 2 →
    // 否则 1 并告警）。窗口路径同样走这条口径（`M2`），协商结果与 PSO 采样数**同源**。
    impl_->sample_count_ = impl_->negotiate_sample_count(settings_block.sample_count);
    target_desc.sample_count = impl_->sample_count_;

    // 窗口路径开 MSAA 的**唯一**手段：自建多采样靶（交换链图像是单采样）⇒ 帧内 resolve 回
    // 后备缓冲（见 render_frame）。靶建不出来就**回落 1× 并告警**（不静默：PSO 与靶必须同采样数，
    // 不一致 DG 会直接报错，回落是唯一能继续跑的选择）。
    const backend::RenderTarget* fixed_target = nullptr;
    if (impl_->sample_count_ > 1 && impl_->swap_chain != nullptr)
    {
        const auto& sc_desc = impl_->swap_chain->GetDesc();
        if (!impl_->create_window_msaa_targets(static_cast<int>(sc_desc.Width),
                                               static_cast<int>(sc_desc.Height)))
        {
            asg::warn("[render_engine] 窗口路径 MSAA {}× 靶创建失败 ⇒ 回落 1×",
                      impl_->sample_count_);
            impl_->sample_count_ = 1;
            target_desc.sample_count = 1;
        }
        else
        {
            impl_->bind_window_msaa_target();
            fixed_target = &impl_->fixed_target_;
            asg::info("[render_engine] window msaa targets initialized {}x{} (msaa {}x)",
                      sc_desc.Width, sc_desc.Height, impl_->sample_count_);
        }
    }

    return impl_->create_traversal(target_desc, fixed_target);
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
                                        uint32_t num_worker_threads, ref_ptr<const Settings> settings,
                                        std::string shader_dir)
{
    if (impl_->initialized)
    {
        return true;
    }

    // v7 `C21`：shader 根目录（同窗口路径；空串 = 不改动）。
    if (!shader_dir.empty())
    {
        asg::set_shader_root(std::move(shader_dir));
    }

    install_dg_log_redirect();

    // v6 V6.16（`X6`）：配置链在**构造期读一次**（同窗口路径；口径 = 构造快照，`decisions.md` `D106` 的 `A2`）。
    const RenderSettings settings_block =
        settings ? settings->find<RenderSettings>().value_or(RenderSettings{}) : RenderSettings{};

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

    // v6 V6.3 M3a：CPU 准备并行度（同窗口路径；离屏工具 `A` 靠它做串行/并行 A/B）。
    impl_->prep_pool.set_workers(settings_block.prep_workers);
    // v6 V6.3 M3b：分帧额度（同窗口路径；`0` = 不限 = 默认）。早于下方 create_*（同窗口路径）。
    impl_->upload_budget_per_frame_ = settings_block.upload_budget_per_frame;
    // v7 `V7.2`：GPU 剔除开关（同 `upload_budget_per_frame_`：必须早于下方 create_*）。
    impl_->gpu_cull_ = settings_block.gpu_cull;
    impl_->shadow_map_size_ = settings_block.shadow_map_size;
    impl_->tone_map_ = settings_block.tone_map;
    impl_->gpu_markers_ = settings_block.gpu_markers;
    impl_->exposure_ = settings_block.exposure;
    impl_->white_point_ = settings_block.white_point;
    // v7 `C20`：bench 统计 + DG INFO 提级（同属引擎级开关，同一条链路下发）。
    impl_->bench_ = settings_block.bench;
    g_dg_info_verbose = settings_block.dg_info;

    bool ok = false;
    switch (impl_->backend)
    {
        case Backend::D3D12:
            ok = impl_->create_d3d12(nullptr, width, height, false);
            break;
        case Backend::WebGPU:
            ok = impl_->create_webgpu(nullptr, width, height, false);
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

    // v6 V6.4（MSAA）：设备已就绪 ⇒ 一次性完成能力协商（颜色 ∩ 深度 SampleCounts，优先 4 →
    // 再 2 → 否则 1 并告警），结果写入 sample_count_（**单一真源**）——离屏靶与 PSO 都读它。
    impl_->sample_count_ = impl_->negotiate_sample_count(settings_block.sample_count);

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
    target_desc.sample_count = impl_->sample_count_;
    // 固定靶**就地**组装在 Impl 成员上（RecordTraversal 只持它的地址，见 fixed_target_ 注释）。
    impl_->fixed_target_.rtv = impl_->offscreen_rtv;
    impl_->fixed_target_.dsv = impl_->offscreen_dsv;
    impl_->fixed_target_.width = impl_->offscreen_width;
    impl_->fixed_target_.height = impl_->offscreen_height;
    impl_->use_fixed_target_ = true;
    const bool created = impl_->create_traversal(target_desc, &impl_->fixed_target_);
    if (created)
    {
        asg::info("[render_engine] offscreen targets initialized {}x{} (msaa {}x)", width, height,
                  impl_->sample_count_);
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
    // v6 V6.3 M1（上行耗时）：帧边界取走累加器，口径与 render_frame 逐字一致。
    // v6 V6.3 M3b：分帧额度的两个本帧计数同口径取走。
    backend::take_upload_ms();
    backend::take_deferred_uploads();
    backend::take_skipped_draws();
    backend::take_submitted_draws();
    if (!impl_->traversal->record(view))
    {
        asg::error("[render_engine] render_to_image: frame not recorded (empty view / no render target)");
        return {};
    }
    impl_->last_upload_ms_ = backend::take_upload_ms();
    impl_->last_deferred_uploads_ = backend::take_deferred_uploads();
    impl_->last_skipped_draws_ = backend::take_skipped_draws();
    impl_->last_draw_calls_ = backend::take_submitted_draws();
    if (!impl_->offscreen_color || !impl_->offscreen_staging)
    {
        return {};
    }

    // 读回：color →（MSAA 档：先 resolve）→ staging → Map。GL 后端只允许映射 USAGE_STAGING
    // 纹理（见 DeviceContextGLImpl::MapTextureSubresource），故四端统一走这条路径。
    //
    // v6 V6.4（MSAA）：采样数 > 1 时颜色靶是多采样的，而 resolve 要求源多采样 / 目标非多采样，
    // CopyTexture 也读不了多采样源 ⇒ 先 `ResolveTextureSubresource` 到单采样靶，再从它拷贝。
    // `sample_count == 1` 时不建 resolve 靶、不进本分支（零扰动是构造性的，不靠测）。
    ITexture* readback_src = impl_->offscreen_color.RawPtr();
    if (impl_->offscreen_resolve)
    {
        ResolveTextureSubresourceAttribs resolve_attribs;
        // **显式指定格式**：源/目标格式相同时本可留 UNKNOWN，但 D3D 的多采样靶是 typeless 时
        // 会按「目标视图的格式」解析 ⇒ 留空可能落到 UNORM（**编码空间**平均、中间值变 128）。
        // 四端口径统一在线性空间（`C69`/`C71` 实测），故这里钉死 sRGB 格式。
        resolve_attribs.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
        impl_->context->ResolveTextureSubresource(impl_->offscreen_color, impl_->offscreen_resolve,
                                                  resolve_attribs);
        readback_src = impl_->offscreen_resolve.RawPtr();
    }

    CopyTextureAttribs copy_attribs(readback_src, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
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

uint32_t RenderEngine::sample_count() const noexcept
{
    // 未初始化时 Impl 的初值即 1（与 RenderSettings 默认一致）——不虚构"已协商"的状态。
    return static_cast<uint32_t>(impl_->sample_count_);
}

double RenderEngine::last_upload_ms() const noexcept
{
    // 未初始化时恒 0：没有帧边界就没有"本帧上行"这个概念，不虚构。
    return impl_->last_upload_ms_;
}

uint64_t RenderEngine::last_deferred_uploads() const noexcept
{
    // v6 V6.3 M3b：本帧被分帧额度挡住的资源数（口径同 `last_upload_ms`，未初始化时恒 0）。
    return impl_->last_deferred_uploads_;
}

uint64_t RenderEngine::last_skipped_draws() const noexcept
{
    // v6 V6.3 M3b：本帧被跳过的 draw 数（同上）。
    return impl_->last_skipped_draws_;
}

uint64_t RenderEngine::last_draw_calls() const noexcept
{
    // v6 V6.5 步 2：本帧提交的 draw 调用数（口径见头文件；未初始化时恒 0）。
    return impl_->last_draw_calls_;
}

void RenderEngine::set_compute_passes(std::vector<ref_ptr<ComputePass>> passes)
{
    if (impl_ != nullptr)
    {
        impl_->compute_passes = std::move(passes);
    }
}

uint64_t RenderEngine::last_compute_dispatches() const noexcept
{
    // v7 V7.1：本帧实际成功的 compute dispatch 数（未初始化时恒 0）。
    return impl_ != nullptr ? impl_->last_compute_dispatches_ : 0;
}

bool RenderEngine::render_frame(const ref_ptr<View>& view)
{
    if (!impl_->initialized || !impl_->traversal)
    {
        return false;
    }

    // 场景为空（view == nullptr）时 RecordTraversal::record 直接返回，不做任何 GL 动作
    //（不初始化/清屏/Flush），见 record_traversal.cpp 注释。首个带 view 的帧才完成惰性初始化。
    //
    // v6 V6.3 M1（上行耗时）：帧边界取走累加器 —— 先丢弃可能残留的上一帧（本帧无 view 时
    // 不计入任何一帧），再记本帧上行耗时供 `last_upload_ms()` 读回。
    // v6 V6.3 M3b：分帧额度的两个本帧计数同口径取走（`last_deferred_uploads()` / `last_skipped_draws()`）。
    backend::take_upload_ms();
    backend::take_deferred_uploads();
    backend::take_skipped_draws();
    backend::take_submitted_draws();

    // v7 V7.1：帧内 compute pass —— 在 graphics 录制**之前**按序派发（不占用渲染靶）。
    std::uint64_t compute_dispatches = 0;
    for (const auto& pass : impl_->compute_passes)
    {
        if (pass != nullptr && pass->dispatch())
        {
            ++compute_dispatches;
        }
    }
    impl_->last_compute_dispatches_ = compute_dispatches;

    const bool recorded = impl_->traversal->record(view);
    impl_->last_upload_ms_ = backend::take_upload_ms();
    impl_->last_deferred_uploads_ = backend::take_deferred_uploads();
    impl_->last_skipped_draws_ = backend::take_skipped_draws();
    impl_->last_draw_calls_ = backend::take_submitted_draws();

    // v6 V6.4（MSAA）窗口路径：本帧画在**自建多采样靶**上 ⇒ Present 前必须先 resolve 到交换链
    // 后备缓冲（否则屏幕上是上一帧/空白）。
    // ⚠️ `attribs.Format` **必须显式填 sRGB**（`P3` 实测硬约束 ①）：D3D 端源是 typeless、目标
    // 后备缓冲纹理是 `RGBA8_UNORM`，不给格式 DG 会按 UNORM 解析 ⇒ **编码空间平均**（中间值变
    // 128）。VK/GL 两端源/目标都是 sRGB，显式给同值等价于默认行为。
    if (recorded && impl_->window_msaa_color != nullptr && impl_->swap_chain != nullptr)
    {
        ITextureView* back_buffer = impl_->swap_chain->GetCurrentBackBufferRTV();
        if (back_buffer != nullptr)
        {
            ResolveTextureSubresourceAttribs attribs;
            attribs.SrcTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
            attribs.DstTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
            attribs.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
            impl_->context->ResolveTextureSubresource(impl_->window_msaa_color,
                                                      back_buffer->GetTexture(), attribs);
        }
    }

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

ref_ptr<ComputePass> RenderEngine::create_compute_pass(const std::string& shader_file)
{
    if (!impl_ || !impl_->device || !impl_->context)
    {
        return nullptr;
    }
    return ComputePass::create_internal(impl_->device.RawPtr(), impl_->context.RawPtr(), shader_file,
                                        impl_->backend == Backend::OpenGL);
}

void RenderEngine::resize(int width, int height)
{
    if (!impl_->initialized || !impl_->traversal)
    {
        return;
    }
    // 交换链自己 resize（traversal 转发）；窗口 MSAA 档的自建靶**不跟交换链**，必须在这里重建。
    impl_->traversal->resize(width, height);

    // v6 V6.4（MSAA）窗口路径：靶尺寸跟窗口 ⇒ 按新尺寸重建，并**就地**更新 fixed_target_
    //（RecordTraversal 拿的是地址 ⇒ 自动生效，无需通知它）。
    if (impl_->sample_count_ > 1 && impl_->swap_chain != nullptr)
    {
        // 先切断 traversal 对旧视图的引用，再释放：任何时刻都不留悬垂 raw 指针（record 见
        // rtv == nullptr 即本帧不画，见 record_traversal.cpp）。
        impl_->fixed_target_.rtv = nullptr;
        impl_->fixed_target_.dsv = nullptr;
        impl_->window_msaa_rtv = nullptr;
        impl_->window_msaa_dsv = nullptr;
        impl_->window_msaa_color = nullptr;
        impl_->window_msaa_depth = nullptr;

        if (!impl_->create_window_msaa_targets(width, height))
        {
            asg::error("[render_engine] 窗口 MSAA 靶在 resize({}x{}) 后重建失败；本引擎停止渲染",
                       width, height);
            return;
        }
        impl_->bind_window_msaa_target();
        asg::info("[render_engine] window msaa targets resized {}x{} (msaa {}x)", width, height,
                  impl_->sample_count_);
    }
}

bool RenderEngine::is_initialized() const noexcept
{
    return impl_->initialized;
}

} // namespace asg