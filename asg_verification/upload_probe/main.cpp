// ---------------------------------------------------------------------------
// 资源上行**线程安全 + 成本**实测探针（v6 `V6.3`「多线程资源上行」的 `P0` 硬前置）
//
// 回答四件**只能实测、不能推断**的事（`roadmap_v6.md` 的 `V6.3` 行；现状登记 = `backlog.md`
// P1-5 / `target_format_mapping.md` §5.1）：
//
//   P1  `IRenderDevice::CreateBuffer` / `CreateTexture` 能否在**多个工作线程**上并发调用？
//       —— DG 的接口文档**从不承诺**线程安全（`DiligentCore/README.md` 只保证 deferred
//          context 用于「命令录制」）⇒ 这正是"路线 A（只并行 CPU 侧准备）/ 路线 B（连资源
//          创建也放到 worker）"的分水岭。判据 = **无崩溃 + 句柄全非空 + 计数相符**。
//       两档分开测，因为它们的后端内部路径不同：
//         · `USAGE_IMMUTABLE`（= asg 几何现状，`geometry_cache_modern.cpp:143`）：创建时带初始
//           数据、不涉及 context；
//         · `USAGE_DEFAULT` + 初始数据：某些后端会**经 immediate context 落地**初始数据
//           ⇒ 若 DG 内部走的是这条路，这一档更可能暴露"设备对象线程安全、但 context 不是"。
//
//   P2  并发创建出来的资源**内容是否完好**（缓冲逐字节读回 / 纹理逐像素读回）。
//       —— ⚠️ 只看"没崩"不够：静默丢对象、内部状态被踩坏都会留下"能跑但数据错"的资源。
//          故本探针**必须**做真读回比对（与 msaa_probe「没崩不算过」同一口径）。
//
//       ⚠️ **OpenGL 上 P1/P2 结构性不可行**（不是探针的局限）：GL 的 context 只对"把它 current
//          的那个线程"有效（DG 建 GL 设备时就 current 在主线程上）⇒ 工作线程创建 GL 对象无效 ⇒
//          DG 的 GL 包装层断言 `Failed to initialize GL object`（2026-10-13 实测）。⇒ **GL 只走
//          路线 A**；P1/P2 与 `P3-routeB-speedup` 在 GL 上**跳过并打印原因**（不产生判据键）。
//
//   P3  **成本拆分 + 两条路线的加速比**（工作总量三档完全一致）：
//         · 串行 S（现状）  = 主线程做完 CPU 准备 + GPU 创建，两段**分别计时**；
//         · 路线 A          = CPU 准备放 worker、**创建仍留主线程**（任何后端都能做）；
//         · 路线 B          = 准备 + 创建**都**放 worker（需要 P1 的并发创建可行）。
//       —— 直接回答"路线 A 能省多少 / 路线 B 再多省多少"，即 `V6.3` 的**收益量化**
//          （本项现状：一行实测数字都没有）。
//       ⚠️ 路线 A 按"准备并行段 + 创建串行段 **相加**"计（**不重叠**）= **保守下界**；真实实现是
//          跨帧流水线（第 N 帧准备 / 第 N+1 帧创建）⇒ 只会更快。计时只看**提交侧墙钟**（不含 GPU
//          执行完成时间）—— 对"主线程被卡多久"这个问题而言，提交侧才是被移除的阻塞。
//
//   P4  **真·后台上行**：N 个 deferred context 各自录制上传命令
//       （`CopyBuffer` staging → DEFAULT）→ `FinishCommandList` → immediate
//       `ExecuteCommandLists` → 读回校验。这是路线 B 的"数据搬运"半。
//       GL **无** deferred context（DG 既定：`EngineCI.NumDeferredContexts` 必须为 0，
//       见 `RenderDeviceGLImpl.cpp:209`；asg 侧同款结论见 `render_engine.cpp` 的 GL 分支）
//       ⇒ **跳过并打印原因**，不静默、也不产生该断言键。
//
// 与 msaa_probe / ddx_probe / ibl_probe 同分类：**不经 asg 封装、直链 DG 四后端**。只测、不改 asg。
//
// 用法：
//   upload_probe -m d3d11|d3d12|gl|vk [--threads 4] [--ops 16]
//                [--speedup-floor 1.5]      # 路线 B 的加速比下限（默认 1.5，实测定标）
//                [--speedup-floor-a 1.2]    # 路线 A 的加速比下限（默认 1.2，实测定标）
//                [--expect P1-concurrent-create=ok,...]
//
// 退出码：0 = 自判通过且 `--expect` 全符；1 = 自判失败（串行基线错 / 并发创建错 / 内容读回错 /
//         deferred 上传错）；2 = `--expect` 与实测不符。
//
// ⚠️ **本探针的结论边界（必读）**："并发创建没崩 + 内容没错" 是**下限判据**，不是
//    "DG 的设备对象线程安全"的证明 —— 竞态可能只是没被这次负载命中。它与
//    `gpu_msaa_resolve` 的"下限指纹"同类：能**主动报警**，但不能反过来当作许可证。
//    真要放行路线 B，还须在 asg 侧做可重复的后台上行业用（`V6.3` 的判据）。
// ---------------------------------------------------------------------------

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h> // 仅 Debug：把断言从模态框改道到 stderr（理由见 main 开头）
#endif

// GLFW：仅 OpenGL 后端需要原生窗口（DG 的 GL 后端无"无窗口建设备"API）。
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

// Diligent：内部私有引用（本工具直接测 DG，不走 asg 封装）
#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/CommandList.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/PipelineState.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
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

//--------------------------------------------------------------------------
// 负载规模
//--------------------------------------------------------------------------
// 每「一次上行」（op）= 1 个顶点缓冲 + 1 张带全 mip 链的纹理。
// 尺寸选得"看得见"：顶点 4096 × 8 float = 128 KB；纹理 256² RGBA8 全链 ≈ 341 KB
// ⇒ 单 op ≈ 469 KB；默认 4 线程 × 16 op = 64 op ≈ 30 MB，够造成竞争、又不至于压爆内存。
constexpr Uint32 k_vertex_count = 4096;
constexpr Uint32 k_vertex_floats = 8; // pos3 + uv2 + color3
constexpr Uint64 k_buffer_bytes = static_cast<Uint64>(k_vertex_count) * k_vertex_floats * sizeof(float);
constexpr Uint32 k_tex_size = 256;
constexpr Uint32 k_mip_count = 9; // 256,128,64,32,16,8,4,2,1

// 两条路线各一个门限（**实测定标**，见 docs/verification/upload_probe.md）：
//   · 路线 A（准备并行 / 创建串行）：`1.2` —— 实测范围 1.35~2.51x（D3D12 最低，因为它的资源创建
//     本身很贵、不被路线 A 并行化）⇒ 1.2 留 ~12% 余量。**GL 唯一可用的路线**，故必须有判据。
//   · 路线 B（准备 + 创建都并行）：`1.5` —— 实测范围 2.10~3.68x ⇒ 余量充足、判据稳。
// ⚠️ 曾有单一 1.5 门限的写法：D3D12 的路线 A 在 1.35/1.48/1.62 之间抖（跨门限）⇒ 会把判据变成
//    随机红绿。**门限必须按"实测跨批次方差"定，不能拍脑袋**。
constexpr double k_default_speedup_floor_b = 1.5;
constexpr double k_default_speedup_floor_a = 1.2;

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
// 计时
//--------------------------------------------------------------------------
using Clock = std::chrono::steady_clock;

double ms_since(Clock::time_point t0)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

//--------------------------------------------------------------------------
// CPU 侧负载：interleave（顶点）+ box-filter（mip）
//--------------------------------------------------------------------------
// ⚠️ 指针成员（`subresources` / `tex_data`）指向本结构的 `tex_mips` **堆缓冲** ⇒ 本结构可以
//    **移动**（std::vector 移动会转移堆缓冲，地址不变），但**不可**在拷贝后用旧指针。
struct Payload
{
    std::vector<float>             vertices;    // interleave 后的顶点
    std::vector<Uint8>             tex_level0;  // 纹理第 0 级（读回比对用）
    std::vector<Uint8>             tex_mips;    // 含第 0 级的全 mip 链
    std::vector<Uint32>            mip_offsets; // 每级在 tex_mips 中的字节偏移
    std::vector<TextureSubResData> subresources;
    TextureData                    tex_data;
};

// seed 决定内容指纹 ⇒ 读回比对能区分"哪个 payload 的数据"（抓到串数据/串对象）。
void prepare_payload(Payload& p, Uint32 seed)
{
    // ① interleave：三个分离数组 → 一个交错顶点数组。
    //    （asg 的 `GeometryCache::ensure_interleaved` 在主线程做的正是这件事。）
    p.vertices.resize(static_cast<size_t>(k_vertex_count) * k_vertex_floats);
    for (Uint32 v = 0; v < k_vertex_count; ++v)
    {
        float*       dst = p.vertices.data() + static_cast<size_t>(v) * k_vertex_floats;
        const float  t = static_cast<float>(v) / static_cast<float>(k_vertex_count);
        dst[0] = t;                       // pos.x
        dst[1] = t * t;                   // pos.y
        dst[2] = static_cast<float>(seed); // pos.z：让每个 payload 的顶点数据也不同
        dst[3] = t;                       // uv.x
        dst[4] = 1.0f - t;                // uv.y
        dst[5] = (seed & 1u) ? t : 0.0f;  // color.r
        dst[6] = 0.5f;                    // color.g
        dst[7] = 1.0f - t;                // color.b
    }

    // ② mip 链尺寸表
    p.mip_offsets.assign(k_mip_count, 0);
    Uint32 tex_bytes = 0;
    for (Uint32 m = 0; m < k_mip_count; ++m)
    {
        const Uint32 w = (k_tex_size >> m) != 0 ? (k_tex_size >> m) : 1;
        p.mip_offsets[m] = tex_bytes;
        tex_bytes += w * w * 4;
    }
    p.tex_mips.assign(tex_bytes, 0);
    p.tex_level0.assign(static_cast<size_t>(k_tex_size) * k_tex_size * 4, 0);

    // ③ 第 0 级：R = seed 指纹 / G = x / B = y / A = 255 ⇒ 逐像素可验、且能区分 payload。
    for (Uint32 y = 0; y < k_tex_size; ++y)
    {
        for (Uint32 x = 0; x < k_tex_size; ++x)
        {
            Uint8* px = p.tex_mips.data() + (static_cast<size_t>(y) * k_tex_size + x) * 4;
            px[0] = static_cast<Uint8>(seed & 0xFFu);
            px[1] = static_cast<Uint8>(x & 0xFFu);
            px[2] = static_cast<Uint8>(y & 0xFFu);
            px[3] = 0xFF;
        }
    }
    std::memcpy(p.tex_level0.data(), p.tex_mips.data(), p.tex_level0.size());

    // ④ 其余级：box filter（asg 的 `TextureCache` / `TextureBank` 在主线程做的正是这件事）。
    for (Uint32 m = 1; m < k_mip_count; ++m)
    {
        const Uint32  sw = (k_tex_size >> (m - 1)) != 0 ? (k_tex_size >> (m - 1)) : 1;
        const Uint32  dw = (k_tex_size >> m) != 0 ? (k_tex_size >> m) : 1;
        const Uint8*  src = p.tex_mips.data() + p.mip_offsets[m - 1];
        Uint8*        dst = p.tex_mips.data() + p.mip_offsets[m];
        for (Uint32 y = 0; y < dw; ++y)
        {
            for (Uint32 x = 0; x < dw; ++x)
            {
                Uint32 acc[4] = {0, 0, 0, 0};
                for (Uint32 dy = 0; dy < 2; ++dy)
                {
                    for (Uint32 dx = 0; dx < 2; ++dx)
                    {
                        const Uint32 sx = (x * 2 + dx) < sw ? (x * 2 + dx) : (sw - 1);
                        const Uint32 sy = (y * 2 + dy) < sw ? (y * 2 + dy) : (sw - 1);
                        const Uint8* sp = src + (static_cast<size_t>(sy) * sw + sx) * 4;
                        for (int c = 0; c < 4; ++c)
                        {
                            acc[c] += sp[c];
                        }
                    }
                }
                Uint8* dp = dst + (static_cast<size_t>(y) * dw + x) * 4;
                for (int c = 0; c < 4; ++c)
                {
                    dp[c] = static_cast<Uint8>(acc[c] / 4);
                }
            }
        }
    }

    // ⑤ 交给 DG 的子资源描述（Stride = 行跨度，不是像素大小 —— 后者曾是 asg 的真实 bug）。
    p.subresources.assign(k_mip_count, TextureSubResData{});
    for (Uint32 m = 0; m < k_mip_count; ++m)
    {
        const Uint32 w = (k_tex_size >> m) != 0 ? (k_tex_size >> m) : 1;
        p.subresources[m].pData = p.tex_mips.data() + p.mip_offsets[m];
        p.subresources[m].Stride = w * 4;
    }
    p.tex_data.pSubResources = p.subresources.data();
    p.tex_data.NumSubresources = k_mip_count;
}

//--------------------------------------------------------------------------
// 设备创建（四端；GL 需窗口）
//--------------------------------------------------------------------------
// `num_deferred > 0` 时额外创建 deferred contexts（GL 不支持 ⇒ 必须为 0）。
bool create_device(Backend backend, void* native_window, Uint32 window_width, Uint32 window_height,
                   Uint32 num_deferred, RefCntAutoPtr<IRenderDevice>& device,
                   RefCntAutoPtr<IDeviceContext>& immediate, std::vector<RefCntAutoPtr<IDeviceContext>>& deferred)
{
    std::vector<IDeviceContext*> raw(1 + num_deferred, nullptr);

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
            ci.NumDeferredContexts = num_deferred;
            factory->CreateDeviceAndContextsD3D11(ci, &device, raw.data());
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
            ci.NumDeferredContexts = num_deferred;
            factory->CreateDeviceAndContextsD3D12(ci, &device, raw.data());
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
            ci.NumDeferredContexts = num_deferred;
            factory->CreateDeviceAndContextsVk(ci, &device, raw.data());
            break;
        }
        case Backend::OpenGL:
        {
            // GL 无 deferred context（DG 既定：RenderDeviceGLImpl 断言 NumDeferredContexts == 0）；
            // 只能"连窗口一起建"，且必须给个交换链。
            if (native_window == nullptr)
            {
                std::printf("[probe] OpenGL backend needs a native window handle\n");
                return false;
            }
            auto* factory = GetEngineFactoryOpenGL();
            if (factory == nullptr)
            {
                std::printf("[probe] GetEngineFactoryOpenGL failed\n");
                return false;
            }
            EngineGLCreateInfo ci;
            ci.Window = NativeWindow{native_window};
            ci.Features.SeparablePrograms = DEVICE_FEATURE_STATE_ENABLED;
            SwapChainDesc sc_desc;
            sc_desc.Width = window_width;
            sc_desc.Height = window_height;
            sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM_SRGB;
            RefCntAutoPtr<ISwapChain> sc; // 本探针不画东西，交换链只为建出 GL context
            factory->CreateDeviceAndSwapChainGL(ci, &device, &immediate, sc_desc, &sc);
            return device && immediate;
        }
    }

    if (!device || raw[0] == nullptr)
    {
        return false;
    }
    immediate = raw[0];
    for (Uint32 i = 0; i < num_deferred; ++i)
    {
        if (raw[1 + i] != nullptr)
        {
            deferred.emplace_back();
            deferred.back() = raw[1 + i];
        }
    }
    return true;
}

//--------------------------------------------------------------------------
// 资源创建（= 上行本体）
//--------------------------------------------------------------------------
RefCntAutoPtr<IBuffer> create_vertex_buffer(IRenderDevice* device, const Payload& p, USAGE usage)
{
    BufferDesc bd;
    bd.Name = "upload probe vertex buffer";
    bd.Size = k_buffer_bytes;
    bd.Usage = usage;
    bd.BindFlags = BIND_VERTEX_BUFFER;

    BufferData bdata;
    bdata.pData = p.vertices.data();
    bdata.DataSize = k_buffer_bytes;

    RefCntAutoPtr<IBuffer> buffer;
    device->CreateBuffer(bd, &bdata, &buffer);
    return buffer;
}

RefCntAutoPtr<ITexture> create_texture(IRenderDevice* device, const Payload& p, USAGE usage)
{
    TextureDesc td;
    td.Name = "upload probe texture";
    td.Type = RESOURCE_DIM_TEX_2D;
    td.Width = k_tex_size;
    td.Height = k_tex_size;
    td.MipLevels = k_mip_count;
    td.Format = TEX_FORMAT_RGBA8_UNORM;
    td.BindFlags = BIND_SHADER_RESOURCE;
    td.Usage = usage;

    RefCntAutoPtr<ITexture> texture;
    device->CreateTexture(td, &p.tex_data, &texture);
    return texture;
}

// 一次 op 的两个资源（缓冲 + 纹理）。
struct ResourcePair
{
    RefCntAutoPtr<IBuffer>  buffer;
    RefCntAutoPtr<ITexture> texture;
};

ResourcePair create_pair(IRenderDevice* device, const Payload& p, USAGE usage)
{
    ResourcePair r;
    r.buffer = create_vertex_buffer(device, p, usage);
    r.texture = create_texture(device, p, usage);
    return r;
}

//--------------------------------------------------------------------------
// 读回校验（P2 的核心：真读回、逐字节 / 逐像素比对）
//--------------------------------------------------------------------------
struct Staging
{
    RefCntAutoPtr<IBuffer>  buffer;
    RefCntAutoPtr<ITexture> texture; // 只承接第 0 级
};

bool create_staging(IRenderDevice* device, Staging& s)
{
    BufferDesc bd;
    bd.Name = "upload probe staging buffer";
    bd.Size = k_buffer_bytes;
    bd.Usage = USAGE_STAGING;
    bd.CPUAccessFlags = CPU_ACCESS_READ;
    device->CreateBuffer(bd, nullptr, &s.buffer);
    if (!s.buffer)
    {
        return false;
    }

    TextureDesc td;
    td.Name = "upload probe staging texture";
    td.Type = RESOURCE_DIM_TEX_2D;
    td.Width = k_tex_size;
    td.Height = k_tex_size;
    td.MipLevels = 1;
    td.Format = TEX_FORMAT_RGBA8_UNORM;
    td.Usage = USAGE_STAGING;
    td.CPUAccessFlags = CPU_ACCESS_READ;
    device->CreateTexture(td, nullptr, &s.texture);
    return s.texture != nullptr;
}

// 返回：0 = 内容一致；1 = 不一致；2 = 读回链本身失败（Map 失败 / 资源不可拷贝）。
// v7 `V7.5` P3b：只校验**缓冲**（P9 用 —— 它只关心 VB 的 UpdateBuffer，不涉及纹理）。
bool verify_buffer_only(IDeviceContext* ctx, IBuffer* buffer, const Payload& p, const Staging& st)
{
    ctx->CopyBuffer(buffer, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, st.buffer, 0, k_buffer_bytes,
                    RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->WaitForIdle();

    void* mapped = nullptr;
    ctx->MapBuffer(st.buffer, MAP_READ, MAP_FLAG_NONE, mapped);
    if (mapped == nullptr)
    {
        return false;
    }
    const bool ok = std::memcmp(mapped, p.vertices.data(), static_cast<size_t>(k_buffer_bytes)) == 0;
    ctx->UnmapBuffer(st.buffer, MAP_READ);
    return ok;
}

int verify_pair(IDeviceContext* ctx, IBuffer* buffer, ITexture* texture, const Payload& p, const Staging& st)
{
    // ① 缓冲：资源 → staging → Map → 逐字节
    ctx->CopyBuffer(buffer, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, st.buffer, 0, k_buffer_bytes,
                    RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->WaitForIdle();
    {
        void* mapped = nullptr;
        ctx->MapBuffer(st.buffer, MAP_READ, MAP_FLAG_NONE, mapped);
        if (mapped == nullptr)
        {
            return 2;
        }
        const bool ok = std::memcmp(mapped, p.vertices.data(), static_cast<size_t>(k_buffer_bytes)) == 0;
        ctx->UnmapBuffer(st.buffer, MAP_READ);
        if (!ok)
        {
            return 1;
        }
    }

    // ② 纹理：只验第 0 级（全链成本 ×1.33、信息量相同；mip 是否对不是本探针的问题）
    CopyTextureAttribs copy(texture, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, st.texture,
                            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    ctx->CopyTexture(copy);
    ctx->WaitForIdle();
    {
        MappedTextureSubresource mapped;
        ctx->MapTextureSubresource(st.texture, 0, 0, MAP_READ, MAP_FLAG_NONE, nullptr, mapped);
        if (mapped.pData == nullptr)
        {
            return 2;
        }
        bool ok = true;
        for (Uint32 y = 0; y < k_tex_size && ok; ++y)
        {
            const auto* row = static_cast<const Uint8*>(mapped.pData) + static_cast<size_t>(y) * mapped.Stride;
            ok = std::memcmp(row, p.tex_level0.data() + static_cast<size_t>(y) * k_tex_size * 4,
                             static_cast<size_t>(k_tex_size) * 4) == 0;
        }
        ctx->UnmapTextureSubresource(st.texture, 0, 0);
        return ok ? 0 : 1;
    }
}

//--------------------------------------------------------------------------
// 一次「创建一批」的结果（每线程各持一份 ⇒ 无共享写）
//--------------------------------------------------------------------------
struct CreateOutcome
{
    std::vector<ResourcePair> pairs;
    Uint32                    device_failed = 0; // DG 返回空句柄的次数
};

CreateOutcome create_range(IRenderDevice* device, const std::vector<Payload>& payloads, USAGE usage, Uint32 begin,
                           Uint32 end)
{
    CreateOutcome out;
    out.pairs.resize(end - begin);
    for (Uint32 i = begin; i < end; ++i)
    {
        out.pairs[i - begin] = create_pair(device, payloads[i], usage);
        if (!out.pairs[i - begin].buffer || !out.pairs[i - begin].texture)
        {
            ++out.device_failed;
        }
    }
    return out;
}

// 返回"内容不一致或读回失败"的个数。
Uint32 verify_range(IDeviceContext* ctx, const std::vector<Payload>& payloads, const CreateOutcome& out,
                    const Staging& st, Uint32 begin, Uint32* out_readback_failed)
{
    Uint32     mismatched = 0;
    Uint32     unreadable = 0;
    const Uint32 count = static_cast<Uint32>(out.pairs.size());
    for (Uint32 i = 0; i < count; ++i)
    {
        if (!out.pairs[i].buffer || !out.pairs[i].texture)
        {
            ++mismatched; // 没建出来的资源同样算"内容不可信"
            continue;
        }
        const int r = verify_pair(ctx, out.pairs[i].buffer, out.pairs[i].texture, payloads[begin + i], st);
        if (r == 1)
        {
            ++mismatched;
        }
        else if (r == 2)
        {
            ++unreadable;
        }
    }
    if (out_readback_failed != nullptr)
    {
        *out_readback_failed = unreadable;
    }
    return mismatched;
}

//--------------------------------------------------------------------------
// 参数
//--------------------------------------------------------------------------
struct Options
{
    Backend backend = Backend::Vulkan;
    Uint32  threads = 4;
    Uint32  ops_per_thread = 16;
    double  speedup_floor_b = k_default_speedup_floor_b;
    double  speedup_floor_a = k_default_speedup_floor_a;
    std::string expect;
};

bool parse_args(int argc, char* argv[], Options& opt)
{
    for (int i = 1; i < argc; ++i)
    {
        const char* a = argv[i];
        if ((std::strcmp(a, "-m") == 0 || std::strcmp(a, "--mode") == 0) && i + 1 < argc)
        {
            const char* v = argv[++i];
            if (std::strcmp(v, "d3d11") == 0)
            {
                opt.backend = Backend::D3D11;
            }
            else if (std::strcmp(v, "d3d12") == 0)
            {
                opt.backend = Backend::D3D12;
            }
            else if (std::strcmp(v, "gl") == 0 || std::strcmp(v, "opengl") == 0)
            {
                opt.backend = Backend::OpenGL;
            }
            else if (std::strcmp(v, "vk") == 0 || std::strcmp(v, "vulkan") == 0)
            {
                opt.backend = Backend::Vulkan;
            }
            else
            {
                std::printf("[probe] unknown backend '%s'\n", v);
                return false;
            }
        }
        else if (std::strcmp(a, "--threads") == 0 && i + 1 < argc)
        {
            opt.threads = static_cast<Uint32>(std::atoi(argv[++i]));
            if (opt.threads == 0)
            {
                opt.threads = 1;
            }
        }
        else if (std::strcmp(a, "--ops") == 0 && i + 1 < argc)
        {
            opt.ops_per_thread = static_cast<Uint32>(std::atoi(argv[++i]));
            if (opt.ops_per_thread == 0)
            {
                opt.ops_per_thread = 1;
            }
        }
        else if (std::strcmp(a, "--speedup-floor") == 0 && i + 1 < argc)
        {
            opt.speedup_floor_b = std::atof(argv[++i]);
        }
        else if (std::strcmp(a, "--speedup-floor-a") == 0 && i + 1 < argc)
        {
            opt.speedup_floor_a = std::atof(argv[++i]);
        }
        else if (std::strcmp(a, "--expect") == 0 && i + 1 < argc)
        {
            opt.expect = argv[++i];
        }
        else
        {
            std::printf("[probe] unknown arg '%s'\n", a);
            return false;
        }
    }
    return true;
}

int check_expect(const std::string& spec, const std::vector<std::pair<std::string, bool>>& measured)
{
    int    mismatches = 0;
    size_t pos = 0;
    while (pos < spec.size())
    {
        const size_t      comma = spec.find(',', pos);
        const std::string item = spec.substr(pos, (comma == std::string::npos) ? std::string::npos : comma - pos);
        pos = (comma == std::string::npos) ? spec.size() : comma + 1;
        if (item.empty())
        {
            continue;
        }

        const size_t eq = item.find('=');
        if (eq == std::string::npos)
        {
            std::printf("[probe] expect item '%s' lacks '='\n", item.c_str());
            ++mismatches;
            continue;
        }
        const std::string key = item.substr(0, eq);
        const std::string want = item.substr(eq + 1);
        const bool        want_ok = (want == "ok");

        bool found = false;
        for (const auto& kv : measured)
        {
            if (kv.first == key)
            {
                found = true;
                if (kv.second != want_ok)
                {
                    std::printf("[probe] expect MISMATCH %s: want %s, got %s\n", key.c_str(),
                                want_ok ? "ok" : "fail", kv.second ? "ok" : "fail");
                    ++mismatches;
                }
                break;
            }
        }
        if (!found)
        {
            std::printf("[probe] expect MISMATCH %s: 未产生该判据键\n", key.c_str());
            ++mismatches;
        }
    }
    return mismatches;
}

} // namespace

int main(int argc, char* argv[])
{
    // 竞态可能直接把进程打崩 ⇒ 进度必须无缓冲，否则整段日志随崩溃一起丢（排障致命）。
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("[probe] start\n");

#if defined(_MSC_VER) && defined(_DEBUG)
    // ⚠️ DG 的 Debug 断言最终走 CRT `assert` ⇒ **默认弹模态对话框**，无人应答即永久挂起
    //    （实测：staging 误用 `MAP_FLAG_DISCARD` 那次就是被对话框卡住、只能强杀）。
    //    改道到 stderr + 中止进程：无缓冲的进度日志已足够定位，且不会卡死自动化门禁。
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif

    Options opt;
    if (!parse_args(argc, argv, opt))
    {
        return 1;
    }

    const bool  is_gl = (opt.backend == Backend::OpenGL);
    const Uint32 total_ops = opt.threads * opt.ops_per_thread;

    // GL 需要真实窗口（DG 的 GL 后端无"无窗口建设备"）。其余后端不需要 ⇒ 不开窗。
    GLFWwindow* window = nullptr;
    if (is_gl)
    {
        if (!glfwInit())
        {
            std::printf("[probe] glfwInit failed\n");
            return 1;
        }
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API); // DG 自管像素格式/surface
        window = glfwCreateWindow(128, 128, "ASG Upload Probe", nullptr, nullptr);
        if (window == nullptr)
        {
            std::printf("[probe] glfwCreateWindow failed\n");
            glfwTerminate();
            return 1;
        }
    }

    // deferred contexts 只为 P4 建；GL 不支持（必须为 0）。
    const Uint32 num_deferred = is_gl ? 0u : opt.threads;

    RefCntAutoPtr<IRenderDevice>               device;
    RefCntAutoPtr<IDeviceContext>              immediate;
    std::vector<RefCntAutoPtr<IDeviceContext>> deferred;

    // 窗口尺寸（GL 用；DG 的 GL 后端要求交换链与窗口客户区一致）
    Uint32 window_width = 128;
    Uint32 window_height = 128;
    void*  native_window = nullptr;
    if (window != nullptr)
    {
        native_window = glfwGetWin32Window(window);
        int fb_w = 0;
        int fb_h = 0;
        glfwGetFramebufferSize(window, &fb_w, &fb_h);
        window_width = (fb_w > 0) ? static_cast<Uint32>(fb_w) : 128u;
        window_height = (fb_h > 0) ? static_cast<Uint32>(fb_h) : 128u;
    }

    if (!create_device(opt.backend, native_window, window_width, window_height, num_deferred, device, immediate,
                       deferred))
    {
        std::printf("[probe] backend=%s device creation FAILED\n", backend_name(opt.backend));
        if (window)
        {
            glfwDestroyWindow(window);
            glfwTerminate();
        }
        return 1;
    }
    std::printf("[probe] backend=%s threads=%u ops/thread=%u total_ops=%u deferred=%u\n", backend_name(opt.backend),
                opt.threads, opt.ops_per_thread, total_ops, static_cast<Uint32>(deferred.size()));

    std::vector<std::pair<std::string, bool>> measured;

    // CPU 侧负载（共享的只读输入；每个线程只读自己那一段）。
    std::vector<Payload> payloads(total_ops);
    for (Uint32 i = 0; i < total_ops; ++i)
    {
        prepare_payload(payloads[i], i); // seed = 全局索引 ⇒ 每个 payload 内容互不相同
    }

    Staging staging;
    if (!create_staging(device, staging))
    {
        std::printf("[probe] staging 创建失败 ⇒ 无法做内容校验\n");
        if (window)
        {
            glfwDestroyWindow(window);
            glfwTerminate();
        }
        return 1;
    }

    //======================================================================
    // P1/P2 基线（**串行、主线程**）：既守"探针自身的读回链"，也作为 P3 的串行端
    //======================================================================
    bool baseline_ok = false;
    bool baseline_content_ok = false;
    {
        const Clock::time_point t0 = Clock::now();
        CreateOutcome           serial = create_range(device, payloads, USAGE_IMMUTABLE, 0, total_ops);
        const double            create_ms = ms_since(t0);

        Uint32     unreadable = 0;
        const Uint32 mismatched = verify_range(immediate, payloads, serial, staging, 0, &unreadable);
        baseline_ok = (serial.device_failed == 0 && serial.pairs.size() == total_ops);
        baseline_content_ok = (mismatched == 0 && unreadable == 0);
        std::printf("[probe] P1 串行基线（IMMUTABLE）：ops=%u device_failed=%u create=%.2f ms | 读回 不一致=%u "
                    "不可读=%u\n",
                    total_ops, serial.device_failed, create_ms, mismatched, unreadable);
    }
    measured.push_back({"P1-serial-baseline", baseline_ok});
    measured.push_back({"P2-serial-content", baseline_content_ok});

    //======================================================================
    // P9：**顶点缓冲的动态更新**（`UpdateBuffer` 写进 `USAGE_DEFAULT` 的 VB）。
    //
    // 为什么必须单独探：v7 `V7.5` 的 morph 动态权重（P3b）每帧要改顶点，
    // 而现有几何缓冲是 `USAGE_IMMUTABLE`。要改成 DEFAULT 就必须先确认
    // **四端**都能在"缓冲已经作为 VB 用过之后"再写进去并生效 ——
    // `modern_pipeline.h:22` 记录的那条"D3D11 更新已绑定 buffer 不生效"
    // 是 **CBV** 的实测结论，**顶点缓冲没有实证**。
    //======================================================================
    {
        Payload before = payloads[0];
        Payload after = payloads[0];
        prepare_payload(after, 0xA5A5u); // 换一份内容（与 before 必然不同）

        bool ok = false;
        RefCntAutoPtr<IBuffer> vb = create_vertex_buffer(device, before, USAGE_DEFAULT);
        if (vb)
        {
            immediate->UpdateBuffer(vb, 0, k_buffer_bytes, after.vertices.data(),
                                    RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            ok = verify_buffer_only(immediate, vb, after, staging);
        }
        std::printf("[probe] P9 顶点缓冲 UpdateBuffer（USAGE_DEFAULT）：%s\n", ok ? "ok" : "fail");
        measured.push_back({"P9-vb-updatebuffer", ok});
    }

    //======================================================================
    // 路线 B 的准入 = 并发创建：N 线程各自 create（**唯一被共享的对象 = device**）
    //======================================================================
    // ⚠️ **OpenGL 上这条路结构性不可行**（不是本探针的局限）：GL 的 context 只对"把它 current 的
    //    那个线程"有效（DG 建 GL 设备时就 current 在主线程上）⇒ 在工作线程创建 GL 对象 ⇒ GL 调用
    //    无效 ⇒ DG 的 GL 包装层断言 `Failed to initialize GL object`（2026-10-13 实测，见
    //    `docs/verification/upload_probe.md`）。⇒ **GL 端只能走路线 A**；B 档**跳过并打印原因**
    //    （不静默、也不产生对应判据键 —— 与"资产缺失即跳过并打印原因"同一约定）。
    const bool route_b_possible = !is_gl;
    if (!route_b_possible)
    {
        std::printf("[probe] SKIP 路线 B（并发创建）：OpenGL 的 context 线程绑定 ⇒ 工作线程创建 GL 对象无效\n");
    }

    // 两个 usage 分开跑：IMMUTABLE 不涉及 context；DEFAULT + 初始数据**可能**经 immediate context
    // 落地 ⇒ 若 DG 内部走后者，这一档更可能暴露"设备对象可并发、context 不可并发"。
    auto run_concurrent = [&](USAGE usage, const char* tag) {
        std::vector<CreateOutcome> outcomes(opt.threads);
        std::vector<std::thread>   workers;
        workers.reserve(opt.threads);

        const Clock::time_point t0 = Clock::now();
        for (Uint32 t = 0; t < opt.threads; ++t)
        {
            const Uint32 begin = t * opt.ops_per_thread;
            const Uint32 end = begin + opt.ops_per_thread;
            workers.emplace_back([&, t, begin, end]() { outcomes[t] = create_range(device, payloads, usage, begin, end); });
        }
        for (auto& w : workers)
        {
            w.join();
        }
        const double wall_ms = ms_since(t0);

        Uint32 created = 0;
        Uint32 device_failed = 0;
        for (const auto& o : outcomes)
        {
            created += static_cast<Uint32>(o.pairs.size());
            device_failed += o.device_failed;
        }

        Uint32 mismatched = 0;
        Uint32 unreadable = 0;
        for (Uint32 t = 0; t < opt.threads; ++t)
        {
            Uint32 u = 0;
            mismatched += verify_range(immediate, payloads, outcomes[t], staging, t * opt.ops_per_thread, &u);
            unreadable += u;
        }

        const bool create_ok = (created == total_ops && device_failed == 0);
        const bool content_ok = (mismatched == 0 && unreadable == 0);
        std::printf("[probe] P1 并发创建（%s）：threads=%u created=%u/%u device_failed=%u wall=%.2f ms | "
                    "读回 不一致=%u 不可读=%u\n",
                    tag, opt.threads, created, total_ops, device_failed, wall_ms, mismatched, unreadable);
        return std::pair<bool, bool>{create_ok, content_ok};
    };

    if (route_b_possible)
    {
        const auto imm = run_concurrent(USAGE_IMMUTABLE, "IMMUTABLE");
        const auto def = run_concurrent(USAGE_DEFAULT, "DEFAULT+初始数据");
        measured.push_back({"P1-concurrent-create", imm.first && def.first});
        measured.push_back({"P2-content-intact", imm.second && def.second});
    }

    //======================================================================
    // P3 成本拆分 + **两条路线的加速比**
    //======================================================================
    // 三个配置，工作总量完全一致（同样的 payload、同样的操作数）：
    //   · 串行（S）  ：主线程顺序做完全部 —— CPU 准备与 GPU 创建**分别计时**（这就是现状）。
    //   · 路线 A     ：CPU 准备放 N 个 worker，**GPU 创建仍在主线程**（任何后端都能做，GL 唯一可行）。
    //                  ⚠️ 这里按"两段相加"计（**不重叠**）= **保守下界**：真实实现会让 worker 在
    //                  第 N 帧准备、渲染线程在第 N+1 帧创建（流水线重叠 ⇒ 只会更快）。
    //   · 路线 B     ：CPU 准备 + GPU 创建**都**在 N 个 worker 上（需要并发创建可行）。
    // ⚠️ 计时口径：本探针只测**提交侧墙钟**，不含 GPU 执行完成时间（对"主线程卡多久"这个问题而言，
    //    提交侧才是被移除的阻塞）。
    {
        std::vector<Payload> timed(total_ops);

        // ⚠️ **预热（不计时）**：`timed` 的堆缓冲若是第一次写入，会额外付"缺页 + 首次分配"的代价，
        //    而后面两档复写的是**已分配**的同一批缓冲 ⇒ 不预热就比不出真实差异（实测教训：
        //    首轮串行 cpu 计时被缺页抬高，两档路线看起来"更划算"）。
        for (Uint32 i = 0; i < total_ops; ++i)
        {
            prepare_payload(timed[i], i);
        }
        // ⚠️ 每档开始/结束都**把 GPU 队列清空**：D3D12 下分配器状态会跨轮留存（上一轮刚释放的
        //    内存要重新获取）⇒ 不清空则第 2/3 档的计时被上一轮污染（实测教训：D3D12 上路线 A
        //    一度测出 0.80x 的荒谬值）。
        immediate->Flush();
        immediate->WaitForIdle();

        // ---- 串行（现状）----
        const Clock::time_point t_cpu0 = Clock::now();
        for (Uint32 i = 0; i < total_ops; ++i)
        {
            prepare_payload(timed[i], i);
        }
        const double cpu_ms = ms_since(t_cpu0);

        const Clock::time_point   t_gpu0 = Clock::now();
        std::vector<ResourcePair> serial_res;
        serial_res.reserve(total_ops);
        for (Uint32 i = 0; i < total_ops; ++i)
        {
            serial_res.push_back(create_pair(device, timed[i], USAGE_IMMUTABLE));
        }
        const double gpu_ms = ms_since(t_gpu0);
        serial_res.clear(); // 释放，避免与后面两档叠加占内存
        immediate->Flush();
        immediate->WaitForIdle(); // 档间静默：不让上一轮的资源释放影响下一档的计时

        const double serial_ms = cpu_ms + gpu_ms;
        const double cpu_share = (serial_ms > 0.0) ? (cpu_ms / serial_ms) * 100.0 : 0.0;

        // ---- 路线 A：准备并行 / 创建串行 ----
        std::vector<std::thread> workers;
        workers.reserve(opt.threads);
        const Clock::time_point t_a0 = Clock::now();
        for (Uint32 t = 0; t < opt.threads; ++t)
        {
            const Uint32 begin = t * opt.ops_per_thread;
            const Uint32 end = begin + opt.ops_per_thread;
            workers.emplace_back([&, begin, end]() {
                for (Uint32 i = begin; i < end; ++i)
                {
                    prepare_payload(timed[i], i); // 覆盖写同值：各档工作量完全一致
                }
            });
        }
        for (auto& w : workers)
        {
            w.join();
        }
        std::vector<ResourcePair> route_a_res;
        route_a_res.reserve(total_ops);
        for (Uint32 i = 0; i < total_ops; ++i)
        {
            route_a_res.push_back(create_pair(device, timed[i], USAGE_IMMUTABLE));
        }
        const double route_a_ms = ms_since(t_a0);
        const double route_a_speedup = (route_a_ms > 0.0) ? serial_ms / route_a_ms : 0.0;
        route_a_res.clear();
        immediate->Flush();
        immediate->WaitForIdle();
        measured.push_back({"P3-routeA-speedup", route_a_speedup >= opt.speedup_floor_a});

        // ---- 路线 B：准备 + 创建都并行 ----
        double route_b_ms = 0.0;
        double route_b_speedup = 0.0;
        if (route_b_possible)
        {
            std::vector<std::vector<ResourcePair>> par_res(opt.threads);
            workers.clear();
            const Clock::time_point t_b0 = Clock::now();
            for (Uint32 t = 0; t < opt.threads; ++t)
            {
                const Uint32 begin = t * opt.ops_per_thread;
                const Uint32 end = begin + opt.ops_per_thread;
                workers.emplace_back([&, t, begin, end]() {
                    std::vector<ResourcePair> local;
                    local.reserve(end - begin);
                    for (Uint32 i = begin; i < end; ++i)
                    {
                        prepare_payload(timed[i], i);
                        local.push_back(create_pair(device, timed[i], USAGE_IMMUTABLE));
                    }
                    par_res[t] = std::move(local);
                });
            }
            for (auto& w : workers)
            {
                w.join();
            }
            route_b_ms = ms_since(t_b0);
            route_b_speedup = (route_b_ms > 0.0) ? serial_ms / route_b_ms : 0.0;
            measured.push_back({"P3-routeB-speedup", route_b_speedup >= opt.speedup_floor_b});
        }

        std::printf("[probe] P3 串行 S：cpu=%.2f ms gpu=%.2f ms total=%.2f ms（cpu 占比 %.1f%%）\n", cpu_ms,
                    gpu_ms, serial_ms, cpu_share);
        std::printf("[probe] P3 路线 A（准备并行/%ut，创建串行）：%.2f ms ⇒ 加速比 %.2fx（下限 %.2fx）\n",
                    opt.threads, route_a_ms, route_a_speedup, opt.speedup_floor_a);
        if (route_b_possible)
        {
            std::printf("[probe] P3 路线 B（准备+创建并行/%ut）：%.2f ms ⇒ 加速比 %.2fx（下限 %.2fx）\n",
                        opt.threads, route_b_ms, route_b_speedup, opt.speedup_floor_b);
        }
        else
        {
            std::printf("[probe] P3 路线 B：SKIPPED（同上：GL context 线程绑定）\n");
        }
    }

    //======================================================================
    // P4 真·后台上行：deferred context 录制上传命令 → immediate 提交 → 读回
    //======================================================================
    if (is_gl)
    {
        std::printf("[probe] P4 SKIPPED：OpenGL 无 deferred context（DG 既定：NumDeferredContexts 必须为 0）\n");
    }
    else
    {
        bool p4_ok = false;
        if (deferred.size() < opt.threads)
        {
            std::printf("[probe] P4 SKIPPED：只拿到 %u 个 deferred context（需要 %u）\n",
                        static_cast<Uint32>(deferred.size()), opt.threads);
        }
        else
        {
            // 目的地：DEFAULT 缓冲（可被 context 拷贝）；源：staging（CPU 可写）。
            std::vector<RefCntAutoPtr<IBuffer>> dst(opt.threads);
            std::vector<RefCntAutoPtr<IBuffer>> src(opt.threads);
            // ⚠️ 用**裸指针**数组接 `FinishCommandList(ICommandList**)`：命令行一旦被提交即失效，
            //    由本探针显式 `Release()`（DG 的约定），不交给 RefCntAutoPtr 管理。
            std::vector<ICommandList*> cmd(opt.threads, nullptr);

            bool created = true;
            for (Uint32 t = 0; t < opt.threads; ++t)
            {
                BufferDesc bd;
                bd.Name = "upload probe deferred dst";
                bd.Size = k_buffer_bytes;
                bd.Usage = USAGE_DEFAULT;
                bd.BindFlags = BIND_NONE;
                device->CreateBuffer(bd, nullptr, &dst[t]);
                created = created && (dst[t] != nullptr);

                BufferDesc sd;
                sd.Name = "upload probe deferred src(staging)";
                sd.Size = k_buffer_bytes;
                sd.Usage = USAGE_STAGING;
                sd.CPUAccessFlags = CPU_ACCESS_WRITE;
                device->CreateBuffer(sd, nullptr, &src[t]);
                created = created && (src[t] != nullptr);
            }

            if (!created)
            {
                std::printf("[probe] P4 FAIL：DEFAULT/staging 缓冲创建失败\n");
            }
            else
            {
                // 源数据（每个线程用自己的 payload）
                for (Uint32 t = 0; t < opt.threads; ++t)
                {
                    void* mapped = nullptr;
                    // ⚠️ STAGING 缓冲只能 `MAP_FLAG_NONE`（`MAP_FLAG_DISCARD` 是给 USAGE_DYNAMIC 的
                    //    「整块重写」语义用的；对 staging 用会被 D3D11 直接断言拒绝 —— 实测踩过）。
                    immediate->MapBuffer(src[t], MAP_WRITE, MAP_FLAG_NONE, mapped);
                    if (mapped != nullptr)
                    {
                        std::memcpy(mapped, payloads[t * opt.ops_per_thread].vertices.data(),
                                    static_cast<size_t>(k_buffer_bytes));
                        immediate->UnmapBuffer(src[t], MAP_WRITE);
                    }
                }

                // 每个线程用**自己**的 deferred context 录制（不共享 context，DG 要求）。
                std::vector<std::thread> workers;
                workers.reserve(opt.threads);
                for (Uint32 t = 0; t < opt.threads; ++t)
                {
                    workers.emplace_back([&, t]() {
                        // ⚠️ `Begin(ImmediateContextId)` 是 deferred context 的**必调前置**：不调则
                        //    队列类型是 UNKNOWN，VK 后端在第一条命令上直接断言拒绝（实测踩过）。
                        //    D3D11 是原生 deferred context、不调也能跑 ⇒ 这个差异只能靠四端实测发现。
                        deferred[t]->Begin(0);
                        deferred[t]->CopyBuffer(src[t], 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, dst[t], 0,
                                                k_buffer_bytes, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                        deferred[t]->FinishCommandList(&cmd[t]);
                    });
                }
                for (auto& w : workers)
                {
                    w.join();
                }

                // immediate 提交全部命令列表（提交后命令行即失效 ⇒ 显式释放）。
                Uint32 produced = 0;
                for (Uint32 t = 0; t < opt.threads; ++t)
                {
                    if (cmd[t] != nullptr)
                    {
                        ++produced;
                    }
                }
                if (produced != opt.threads)
                {
                    std::printf("[probe] P4 FAIL：只有 %u/%u 个线程产出了命令行\n", produced, opt.threads);
                }
                else
                {
                    immediate->ExecuteCommandLists(produced, cmd.data());
                    immediate->WaitForIdle();

                    // 读回校验（借 P2 的 staging）
                    Uint32 mismatched = 0;
                    for (Uint32 t = 0; t < opt.threads; ++t)
                    {
                        immediate->CopyBuffer(dst[t], 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, staging.buffer,
                                              0, k_buffer_bytes, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                        immediate->WaitForIdle();
                        void* mapped = nullptr;
                        immediate->MapBuffer(staging.buffer, MAP_READ, MAP_FLAG_NONE, mapped);
                        if (mapped == nullptr ||
                            std::memcmp(mapped, payloads[t * opt.ops_per_thread].vertices.data(),
                                        static_cast<size_t>(k_buffer_bytes)) != 0)
                        {
                            ++mismatched;
                        }
                        if (mapped != nullptr)
                        {
                            immediate->UnmapBuffer(staging.buffer, MAP_READ);
                        }
                    }
                    p4_ok = (mismatched == 0);
                    std::printf("[probe] P4 deferred 上传：threads=%u lists=%u 读回 不一致=%u\n", opt.threads,
                                produced, mismatched);
                }

                // 提交后（或出错路径）命令行都必须释放，否则泄漏。
                for (Uint32 t = 0; t < opt.threads; ++t)
                {
                    if (cmd[t] != nullptr)
                    {
                        cmd[t]->Release();
                        cmd[t] = nullptr;
                    }
                }
            }
        }
        measured.push_back({"P4-deferred-upload", p4_ok});
    }

    //======================================================================
    // 判据汇总
    //======================================================================
    std::printf("[probe] ===== 事实表 =====\n");
    std::printf("[probe] backend=%s threads=%u total_ops=%u\n", backend_name(opt.backend), opt.threads, total_ops);
    for (const auto& kv : measured)
    {
        std::printf("[probe]   %-28s = %s\n", kv.first.c_str(), kv.second ? "ok" : "fail");
    }

    int exit_code = 0;
    // 自判（硬不变量）：
    //   · 串行基线必须过 —— 否则"并发档没问题"这个结论本身不可信（读回链或创建本身就坏）；
    //   · 串行内容必须对 —— 否则 P2 的比对口径不成立；
    //   · 并发创建 / 并发内容必须过 —— 它们是 V6.3 路线的准入条件；
    //   · P4 deferred 必须过（若跑了）。
    // ⚠️ `P3-parallel-speedup` **不进自判**：它是"收益量化"，不是不变量；门限随机器/负载变化
    //    ⇒ 只经 `--expect` 固化（同 ddx_probe 的 `P3-ydown` / `P4-yup` 那种"事实表"用法）。
    if (!baseline_ok)
    {
        std::printf("[probe] 自判 FAIL: 串行基线创建失败 ⇒ 「该端并发创建没问题」的结论不可信\n");
        exit_code = 1;
    }
    if (!baseline_content_ok)
    {
        std::printf("[probe] 自判 FAIL: 串行内容读回不一致 ⇒ 探针的读回链本身有问题\n");
        exit_code = 1;
    }
    for (const auto& kv : measured)
    {
        if ((kv.first == "P1-concurrent-create" || kv.first == "P2-content-intact" ||
             kv.first == "P4-deferred-upload") &&
            !kv.second)
        {
            std::printf("[probe] 自判 FAIL: %s\n", kv.first.c_str());
            exit_code = 1;
        }
    }

    if (!opt.expect.empty())
    {
        const int mismatches = check_expect(opt.expect, measured);
        if (mismatches != 0)
        {
            std::printf("[probe] --expect 不符：%d 项\n", mismatches);
            exit_code = 2;
        }
    }

    if (window)
    {
        glfwDestroyWindow(window);
        glfwTerminate();
    }
    std::printf("[probe] exit=%d\n", exit_code);
    return exit_code;
}
