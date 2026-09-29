// ---------------------------------------------------------------------------
// DiligentFX IBL 四端**实跑**探针（v5 G2 收尾，见 decisions.md D89）
//
// 为什么存在：D89 决定「接入 DiligentFX，用其 IBL」，但当时的依据是**静态源码判定**
// （`backlog.md` 2026-09-14「IBL 探针结论」）：FX 的 IBL 预计算全是 pixel shader、无 compute、
// 无几何着色器、无 `SV_RenderTargetArrayIndex`。**静态判定不等于能跑**——本探针把两个"未核"
// 变成实测事实：
//   ① cube render target（`RESOURCE_DIM_TEX_CUBE` + RT + SRV）四端能否创建；
//   ② FX 的 IBL 预计算在**四端**（尤其 GL）能否实跑，且**输出数值正确**。
//
// 每一级都做**像素级数值断言**，不是"没崩就算过"（同 dg_array_probe 的口径）。
//
// 级别（每级独立判定，前级失败通常会导致后级失败）：
//   P0-renderer        : `PBR_Renderer` 构造成功 —— 它内部就会跑 `PrecomputeBRDF.psh`
//                        产出 BRDF LUT，故这一步已覆盖"FX 的 shader 在四端可编译 + 可跑"。
//   P1-brdf-lut        : 回读 BRDF LUT，断言**非平凡且在物理区间**（全 0 / 全 1 / 垃圾都会失败）。
//   P2-cube-rt         : `CreateIrradianceCube` / `CreatePrefilteredEnvMap`（cube RT+SRV）创建成功。
//   P3-precompute      : `PrecomputeCubemaps`（`ComputeIrradianceMap.psh` + `PrefilterEnvMap.psh`）实跑。
//   P4-irradiance      : **白色均匀环境** → 六面中心值 > 0 且**彼此一致**（各向同性 ⇒ 辐照度与
//                        方向无关）+ 落在合理量级 → 证明积分方向/归一化没错（丢了 env、朝向搞反、
//                        全黑、未初始化都会在此暴露）。**该断言不依赖 equirect 约定**。
//   P5-prefilter       : 白环境 → 预过滤 mip0 与**最粗 mip** 六面中心 ≈ 同一常数（同一套理由）。
//
// 用法：
//   ibl_probe -m d3d11|d3d12|gl|vk [--expect P0-renderer=ok,P1-brdf-lut=ok,...]
//   --expect : 断言实测结果（ok|fail）。任一不符 → 退出码 2（用于固化成回归用例）。
//
// 退出码：0 = 全部 ok 且 --expect 相符；1 = 探针自身故障（设备/资产建不起来）；2 = --expect 不符。
// ---------------------------------------------------------------------------

// NOMINMAX 必须在**任何** include 之前：GLFW 的 glfw3native.h 会拉进 windows.h，
// 其 min/max 宏会破坏 std::min/std::max（登记在 troubleshooting/gl_backend.md §8.20）。
#define NOMINMAX

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <string>
#include <vector>

// GLFW：仅 OpenGL 后端需要原生窗口（DG 的 GL 后端无"无窗口建设备"API）。
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

// Diligent：内部私有引用（本工具直接测 DG + FX，不走 asg 封装）。
#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/Texture.h"
#include "Graphics/GraphicsEngine/interface/TextureView.h"
#include "Graphics/GraphicsEngineD3D11/interface/EngineFactoryD3D11.h"
#include "Graphics/GraphicsEngineD3D12/interface/EngineFactoryD3D12.h"
#include "Graphics/GraphicsEngineOpenGL/interface/EngineFactoryOpenGL.h"
#include "Graphics/GraphicsEngineVulkan/interface/EngineFactoryVk.h"
#include "Platforms/interface/NativeWindow.h"

// DiligentFX（D89 正式接入的那一个模块）——IBL 的预计算与产物。
// 注意：本工具把 include 目录指到 `include/DiligentFX`，故这里用相对它的路径。
#include "PBR/interface/PBR_Renderer.hpp"

namespace
{
using namespace Diligent;

//--------------------------------------------------------------------------
// 环境贴图（测试输入）：等距柱状 2D，**纯白**。
//
// 为什么用"白色均匀"当输入：白环境是唯一能让结论**与 equirect 约定无关**的输入 ——
// 无论 FX 把哪一行当北极、无论它的方向映射怎么写，物理上正确的输出都必须是**各向同性**的
// 常数。于是断言可以写成"六面中心彼此一致且量级合理"，不需要先猜透它的约定。
//--------------------------------------------------------------------------
constexpr Uint32 k_env_width = 64;
constexpr Uint32 k_env_height = 32;

//--------------------------------------------------------------------------
// 后端与设备创建（建立参数逐项照抄 src/backend/render_engine.cpp 的 create_*）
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
        case Backend::D3D11: return "D3D11";
        case Backend::D3D12: return "D3D12";
        case Backend::OpenGL: return "OpenGL";
        case Backend::Vulkan: return "Vulkan";
    }
    return "Unknown";
}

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
                std::printf("[ibl] GetEngineFactoryD3D11 failed\n");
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
                std::printf("[ibl] GetEngineFactoryD3D12 failed\n");
                return false;
            }
            if (!factory->LoadD3D12())
            {
                std::printf("[ibl] LoadD3D12 failed\n");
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
                std::printf("[ibl] GetEngineFactoryVk failed\n");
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
                std::printf("[ibl] GetEngineFactoryOpenGL failed\n");
                return false;
            }
            if (native_window == nullptr)
            {
                std::printf("[ibl] OpenGL backend needs a native window handle\n");
                return false;
            }
            EngineGLCreateInfo ci;
            ci.Window = NativeWindow{native_window};
            ci.ZeroToOneNDZ = true;
            RefCntAutoPtr<ISwapChain> sc; // GL 后端只能"连窗口一起建"；交换链本身不用
            SwapChainDesc sc_desc;
            sc_desc.Width = k_env_width;
            sc_desc.Height = k_env_height;
            sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM_SRGB;
            factory->CreateDeviceAndSwapChainGL(ci, &device, &context, sc_desc, &sc);
            return device && context;
        }
    }

    if (!device || !contexts[0])
    {
        return false;
    }
    context = contexts[0];
    return true;
}

//--------------------------------------------------------------------------
// 半精度解码（cube 与 BRDF LUT 都是 *_FLOAT 格式，回读需要手工解码）
//--------------------------------------------------------------------------
float half_to_float(std::uint16_t bits)
{
    const std::uint32_t sign = static_cast<std::uint32_t>(bits >> 15) & 0x1u;
    const std::uint32_t exp = static_cast<std::uint32_t>(bits >> 10) & 0x1Fu;
    const std::uint32_t mant = static_cast<std::uint32_t>(bits) & 0x3FFu;

    std::uint32_t f = 0;
    if (exp == 0)
    {
        if (mant == 0)
        {
            f = sign << 31; // ±0
        }
        else
        {
            // 非规格化：规格化到 2^-14 量级
            std::uint32_t e = 127 - 15 + 1;
            std::uint32_t m = mant;
            while ((m & 0x400u) == 0)
            {
                m <<= 1;
                --e;
            }
            m &= 0x3FFu;
            f = (sign << 31) | (e << 23) | (m << 13);
        }
    }
    else if (exp == 0x1Fu)
    {
        f = (sign << 31) | 0x7F800000u | (mant << 13); // Inf / NaN
    }
    else
    {
        f = (sign << 31) | ((exp + (127 - 15)) << 23) | (mant << 13);
    }
    float out = 0.0f;
    std::memcpy(&out, &f, sizeof(out));
    return out;
}

// 通道数（用于把不同格式的回读字节解释成 float 分量）。
Uint32 format_channels(TEXTURE_FORMAT fmt)
{
    switch (fmt)
    {
        case TEX_FORMAT_R16_FLOAT:
        case TEX_FORMAT_R32_FLOAT:
        case TEX_FORMAT_R8_UNORM: return 1;
        case TEX_FORMAT_RG16_FLOAT:
        case TEX_FORMAT_RG32_FLOAT: return 2;
        case TEX_FORMAT_RGBA16_FLOAT:
        case TEX_FORMAT_RGBA32_FLOAT:
        case TEX_FORMAT_RGBA8_UNORM:
        case TEX_FORMAT_RGBA8_UNORM_SRGB: return 4;
        default: return 0;
    }
}

bool format_is_half(TEXTURE_FORMAT fmt)
{
    return fmt == TEX_FORMAT_R16_FLOAT || fmt == TEX_FORMAT_RG16_FLOAT || fmt == TEX_FORMAT_RGBA16_FLOAT;
}

bool format_is_float32(TEXTURE_FORMAT fmt)
{
    return fmt == TEX_FORMAT_R32_FLOAT || fmt == TEX_FORMAT_RG32_FLOAT || fmt == TEX_FORMAT_RGBA32_FLOAT;
}

//--------------------------------------------------------------------------
// 子资源回读：copy → staging → map → 取指定像素（返回已解码的 float 分量）
//
// 为什么回读而不是"再写一个 PS 采样出图"：回读直接检查 FX 的**产物数值**，少一层自己的
// shader/PSO/SRB 代码（少一层可能出错的地方），断言也更直接。
//--------------------------------------------------------------------------
bool read_subresource_texel(IRenderDevice* device, IDeviceContext* context, ITexture* src,
                            Uint32 mip, Uint32 slice, Uint32 x, Uint32 y, std::vector<float>& out,
                            std::string& note)
{
    const TextureDesc& src_desc = src->GetDesc();
    const Uint32 channels = format_channels(src_desc.Format);
    if (channels == 0)
    {
        note = "unsupported readback format";
        return false;
    }

    TextureDesc st_desc;
    st_desc.Name = "ibl probe staging";
    st_desc.Type = RESOURCE_DIM_TEX_2D;
    st_desc.Width = std::max(src_desc.Width >> mip, 1u);
    st_desc.Height = std::max(src_desc.Height >> mip, 1u);
    st_desc.Format = src_desc.Format;
    st_desc.MipLevels = 1;
    st_desc.Usage = USAGE_STAGING;
    st_desc.BindFlags = BIND_NONE;
    st_desc.CPUAccessFlags = CPU_ACCESS_READ;

    RefCntAutoPtr<ITexture> staging;
    device->CreateTexture(st_desc, nullptr, &staging);
    if (!staging)
    {
        note = "staging texture creation failed";
        return false;
    }

    CopyTextureAttribs copy;
    copy.pSrcTexture = src;
    copy.SrcMipLevel = mip;
    copy.SrcSlice = slice;
    copy.pDstTexture = staging;
    copy.DstMipLevel = 0;
    copy.DstSlice = 0;
    copy.SrcTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
    copy.DstTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
    context->CopyTexture(copy);
    context->WaitForIdle();

    MappedTextureSubresource mapped;
    context->MapTextureSubresource(staging, 0, 0, MAP_READ, MAP_FLAG_NONE, nullptr, mapped);
    if (mapped.pData == nullptr)
    {
        note = "map staging failed";
        return false;
    }

    const Uint8* base = static_cast<const Uint8*>(mapped.pData);
    const size_t stride = static_cast<size_t>(mapped.Stride);
    const Uint8* px = base + static_cast<size_t>(y) * stride + static_cast<size_t>(x) * (channels * (format_is_half(src_desc.Format) ? 2u : 4u));
    if (src_desc.Format == TEX_FORMAT_RGBA8_UNORM || src_desc.Format == TEX_FORMAT_RGBA8_UNORM_SRGB)
    {
        px = base + static_cast<size_t>(y) * stride + static_cast<size_t>(x) * 4u;
    }

    out.resize(channels, 0.0f);
    if (format_is_half(src_desc.Format))
    {
        for (Uint32 c = 0; c < channels; ++c)
        {
            std::uint16_t bits = 0;
            std::memcpy(&bits, px + c * 2u, sizeof(bits));
            out[c] = half_to_float(bits);
        }
    }
    else if (format_is_float32(src_desc.Format))
    {
        for (Uint32 c = 0; c < channels; ++c)
        {
            float v = 0.0f;
            std::memcpy(&v, px + c * 4u, sizeof(v));
            out[c] = v;
        }
    }
    else
    {
        for (Uint32 c = 0; c < channels; ++c)
        {
            out[c] = static_cast<float>(px[c]) / 255.0f;
        }
    }

    context->UnmapTextureSubresource(staging, 0, 0);
    return true;
}

//--------------------------------------------------------------------------
// 断言辅助
//--------------------------------------------------------------------------
struct Measured
{
    std::string key;
    bool ok = false;
    std::string note;
};

// 一组"应彼此一致且量级合理"的样本（白环境 → 各向同性）：
//   min > k_min_value（不是黑）、极差/均值 < k_spread（方向无关）、均值落在 [k_lo, k_hi]（量级合理）。
bool assert_uniform_positive(const std::vector<float>& samples, float min_value, float spread_limit,
                             float mean_lo, float mean_hi, std::string& note)
{
    if (samples.empty())
    {
        note = "no samples";
        return false;
    }
    float lo = samples[0];
    float hi = samples[0];
    float sum = 0.0f;
    for (const float v : samples)
    {
        if (!std::isfinite(v))
        {
            note = "non-finite sample";
            return false;
        }
        lo = std::min(lo, v);
        hi = std::max(hi, v);
        sum += v;
    }
    const float mean = sum / static_cast<float>(samples.size());
    const float spread = (mean > 1e-6f) ? (hi - lo) / mean : (hi - lo);

    char buf[192];
    std::snprintf(buf, sizeof(buf), "min=%.4f max=%.4f mean=%.4f spread=%.3f (%zu samples)", lo, hi, mean,
                  spread, samples.size());
    note = buf;

    if (!(lo > min_value))
    {
        return false;
    }
    if (!(spread < spread_limit))
    {
        return false;
    }
    return mean >= mean_lo && mean <= mean_hi;
}

//--------------------------------------------------------------------------
// 命令行
//--------------------------------------------------------------------------
bool parse_args(int argc, char* argv[], Backend& backend, std::string& expect)
{
    backend = Backend::Vulkan;
    expect.clear();
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "-m") == 0 && i + 1 < argc)
        {
            const char* mode = argv[++i];
            if (std::strcmp(mode, "d3d11") == 0)
            {
                backend = Backend::D3D11;
            }
            else if (std::strcmp(mode, "d3d12") == 0)
            {
                backend = Backend::D3D12;
            }
            else if (std::strcmp(mode, "gl") == 0)
            {
                backend = Backend::OpenGL;
            }
            else if (std::strcmp(mode, "vk") == 0)
            {
                backend = Backend::Vulkan;
            }
            else
            {
                std::printf("[ibl] unknown backend '%s'\n", mode);
                return false;
            }
        }
        else if (std::strcmp(argv[i], "--expect") == 0 && i + 1 < argc)
        {
            expect = argv[++i];
        }
    }
    return true;
}

// `--expect k=ok,k2=fail` → 逐项与实测比对，返回不符项数。
int check_expect(const std::string& expect, const std::vector<Measured>& measured)
{
    if (expect.empty())
    {
        return 0;
    }
    int mismatches = 0;
    size_t pos = 0;
    while (pos < expect.size())
    {
        const size_t comma = expect.find(',', pos);
        const std::string item = expect.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
        pos = (comma == std::string::npos) ? expect.size() : comma + 1;
        if (item.empty())
        {
            continue;
        }
        const size_t eq = item.find('=');
        if (eq == std::string::npos)
        {
            std::printf("[ibl] ASSERT FAIL malformed --expect item '%s'\n", item.c_str());
            ++mismatches;
            continue;
        }
        const std::string key = item.substr(0, eq);
        const bool want_ok = item.substr(eq + 1) == "ok";

        bool found = false;
        for (const auto& m : measured)
        {
            if (m.key != key)
            {
                continue;
            }
            found = true;
            if (m.ok != want_ok)
            {
                std::printf("[ibl] ASSERT FAIL %s: measured=%s expected=%s\n", key.c_str(),
                            m.ok ? "ok" : "fail", want_ok ? "ok" : "fail");
                ++mismatches;
            }
            break;
        }
        if (!found)
        {
            std::printf("[ibl] ASSERT FAIL %s: no such stage\n", key.c_str());
            ++mismatches;
        }
    }
    return mismatches;
}

} // namespace

int main(int argc, char* argv[])
{
    // 探针要在崩溃时也能看到进度：stdout 走管道时是全缓冲，崩了会整段丢；这里改为无缓冲。
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("[ibl] start\n");

    Backend backend = Backend::Vulkan;
    std::string expect;
    if (!parse_args(argc, argv, backend, expect))
    {
        return 1;
    }

    // 仅 OpenGL 需要窗口
    GLFWwindow* window = nullptr;
    if (backend == Backend::OpenGL)
    {
        if (!glfwInit())
        {
            std::printf("[ibl] glfwInit failed\n");
            return 1;
        }
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        window = glfwCreateWindow(64, 64, "IBL Probe", nullptr, nullptr);
        if (window == nullptr)
        {
            std::printf("[ibl] glfwCreateWindow failed\n");
            glfwTerminate();
            return 1;
        }
    }

    RefCntAutoPtr<IRenderDevice> device;
    RefCntAutoPtr<IDeviceContext> context;
    if (!create_device(backend, window ? glfwGetWin32Window(window) : nullptr, device, context))
    {
        std::printf("[ibl] backend=%s device creation FAILED\n", backend_name(backend));
        if (window)
        {
            glfwDestroyWindow(window);
            glfwTerminate();
        }
        return 1;
    }
    std::printf("[ibl] backend=%s device ready\n", backend_name(backend));

    std::vector<Measured> measured;

    // ----------------------------------------------------------------------
    // P0-renderer：构造 PBR_Renderer（内部含 PrecomputeBRDF.psh → BRDF LUT）
    // ----------------------------------------------------------------------
    PBR_Renderer::CreateInfo ci;
    ci.EnableIBL = true;
    ci.EnableAO = false;         // 探针只验 IBL，关掉无关特性以缩小 shader 组合面
    ci.EnableEmissive = false;
    ci.EnableShadows = false;
    ci.CreateDefaultTextures = true;
    ci.NumBRDFSamples = 128;     // 探针不追求 LUT 精度，只要"算出来了"

    // ⚠️ `PBR_Renderer` 是**普通类**（非引用计数，DG 样例用 unique_ptr 持有），不是 RefCntAutoPtr。
    std::unique_ptr<PBR_Renderer> renderer;
    {
        Measured m;
        m.key = "P0-renderer";
        try
        {
            // ⚠️ `IRenderStateCache*` 传 nullptr：DG 的缓存是可选的（见 RenderDeviceWithCache 的
            //    `m_pCache ? ... : TBase::...`）。若 FX 实现内部强解引用，本步会崩 → 探针会暴露，
            //    届时改为建一个 RenderStateCache 即可。
            renderer = std::make_unique<PBR_Renderer>(device, nullptr, context, ci);
        }
        catch (const std::exception& ex)
        {
            m.note = ex.what();
        }
        catch (...)
        {
            m.note = "unknown exception";
        }
        m.ok = renderer != nullptr;
        if (!m.note.empty() && !m.ok)
        {
            std::printf("[ibl] P0 exception: %s\n", m.note.c_str());
        }
        std::printf("[ibl] %-16s : %s\n", m.key.c_str(), m.ok ? "ok" : "FAIL");
        measured.push_back(std::move(m));
    }
    if (!renderer)
    {
        std::printf("[ibl] aborting: renderer creation failed\n");
        if (window)
        {
            glfwDestroyWindow(window);
            glfwTerminate();
        }
        return check_expect(expect, measured) == 0 ? 0 : 2;
    }

    // ----------------------------------------------------------------------
    // P1-brdf-lut：回读 BRDF LUT（split-sum 的 DFG 项），断言非平凡 + 物理区间
    //   DG 的 LUT：x = NdotV，y = roughness；取值约 (0.3~0.9, 0.0~0.2)。
    //   全 0（没算）/ 全 1（清屏）/ 垃圾（未初始化）都会失败。
    // ----------------------------------------------------------------------
    {
        Measured m;
        m.key = "P1-brdf-lut";
        ITextureView* srv = renderer->GetPreintegratedGGX_SRV();
        if (srv == nullptr || srv->GetTexture() == nullptr)
        {
            m.note = "no BRDF LUT srv";
        }
        else
        {
            ITexture* lut = srv->GetTexture();
            const TextureDesc& d = lut->GetDesc();
            std::vector<float> s0;
            std::vector<float> s1;
            std::string note0;
            std::string note1;
            const Uint32 mx = d.Width / 2;
            const Uint32 my = d.Height / 2;
            if (d.Usage != USAGE_STAGING &&
                (lut->GetDesc().BindFlags & BIND_RENDER_TARGET) != 0 &&
                read_subresource_texel(device, context, lut, 0, 0, mx, my, s0, note0) &&
                read_subresource_texel(device, context, lut, 0, 0, mx / 2, my / 2, s1, note1))
            {
                const float x_hi = s0.size() > 0 ? s0[0] : 0.0f;
                const float y_hi = s0.size() > 1 ? s0[1] : 0.0f;
                const float x_lo = s1.size() > 0 ? s1[0] : 0.0f;
                const float y_lo = s1.size() > 1 ? s1[1] : 0.0f;
                char buf[192];
                std::snprintf(buf, sizeof(buf),
                              "fmt=%u dim=%ux%u  center=(%.4f,%.4f) quarter=(%.4f,%.4f)", d.Format, d.Width,
                              d.Height, x_hi, y_hi, x_lo, y_lo);
                m.note = buf;
                // 物理区间（宽松但足以排除"全 0 / 全 1 / 垃圾"）
                const bool in_range = x_hi > 0.15f && x_hi <= 1.05f && y_hi >= 0.0f && y_hi < 0.6f;
                m.ok = in_range;
            }
            else
            {
                m.note = note0.empty() ? (note1.empty() ? "readback unavailable" : note1) : note0;
            }
        }
        std::printf("[ibl] %-16s : %s%s%s\n", m.key.c_str(), m.ok ? "ok" : "FAIL", m.ok ? " — " : " — ",
                    m.note.c_str());
        measured.push_back(std::move(m));
    }

    // ----------------------------------------------------------------------
    // 白色均匀环境（等距柱状 2D）——P4/P5 的输入
    // ----------------------------------------------------------------------
    RefCntAutoPtr<ITexture> env;
    ITextureView* env_srv = nullptr;
    {
        TextureDesc td;
        td.Name = "probe white env (equirect)";
        td.Type = RESOURCE_DIM_TEX_2D;
        td.Width = k_env_width;
        td.Height = k_env_height;
        td.Format = TEX_FORMAT_RGBA8_UNORM;
        td.BindFlags = BIND_SHADER_RESOURCE;
        td.Usage = USAGE_IMMUTABLE;

        std::vector<Uint32> white(k_env_width * k_env_height, 0xFFFFFFFFu);
        TextureSubResData sub;
        sub.pData = white.data();
        sub.Stride = k_env_width * 4;
        TextureData data;
        data.NumSubresources = 1;
        data.pSubResources = &sub;

        device->CreateTexture(td, &data, &env);
        if (env)
        {
            env_srv = env->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
        }
        if (env_srv == nullptr)
        {
            std::printf("[ibl] white env creation FAILED — cannot run P4/P5\n");
        }
    }

    // ----------------------------------------------------------------------
    // P2-cube-rt：cube render target 创建（未核项①）
    // ----------------------------------------------------------------------
    RefCntAutoPtr<ITexture> irradiance;
    RefCntAutoPtr<ITexture> prefiltered;
    {
        Measured m;
        m.key = "P2-cube-rt";
        irradiance = renderer->CreateIrradianceCube(context, "probe irradiance", PBR_Renderer::IrradianceCubeFmt,
                                                    /*Dimension=*/8);
        prefiltered = renderer->CreatePrefilteredEnvMap(context, "probe prefiltered env",
                                                        PBR_Renderer::PrefilteredEnvMapFmt,
                                                        /*Dimension=*/16);
        char buf[160];
        std::snprintf(buf, sizeof(buf), "irradiance=%s prefiltered=%s",
                      irradiance != nullptr ? "ok" : "null", prefiltered != nullptr ? "ok" : "null");
        m.note = buf;
        m.ok = irradiance != nullptr && prefiltered != nullptr;
        std::printf("[ibl] %-16s : %s — %s\n", m.key.c_str(), m.ok ? "ok" : "FAIL", m.note.c_str());
        measured.push_back(std::move(m));
    }

    // ----------------------------------------------------------------------
    // P3-precompute：PrecomputeCubemaps 实跑（未核项②，尤其 GL）
    // ----------------------------------------------------------------------
    bool precompute_ran = false;
    if (env_srv != nullptr && irradiance != nullptr && prefiltered != nullptr)
    {
        Measured m;
        m.key = "P3-precompute";
        PBR_Renderer::PrecomputeCubemapsAttribs attribs;
        attribs.pEnvironmentMapSRV = env_srv;
        attribs.pIrradianceCube = irradiance;
        attribs.pPrefilteredEnvMap = prefiltered;
        try
        {
            renderer->PrecomputeCubemaps(context, attribs);
            context->WaitForIdle();
            precompute_ran = true;
            m.ok = true;
            m.note = "ran without error";
        }
        catch (const std::exception& ex)
        {
            m.note = ex.what();
        }
        catch (...)
        {
            m.note = "unknown exception";
        }
        std::printf("[ibl] %-16s : %s — %s\n", m.key.c_str(), m.ok ? "ok" : "FAIL", m.note.c_str());
        measured.push_back(std::move(m));
    }

    // ----------------------------------------------------------------------
    // P4-irradiance：白环境 → 六面中心彼此一致且量级合理
    // P5-prefilter ：白环境 → mip0 与最粗 mip 六面中心 ≈ 同一常数
    // ----------------------------------------------------------------------
    if (precompute_ran)
    {
        {
            Measured m;
            m.key = "P4-irradiance";
            std::vector<float> samples;
            std::string note;
            bool read_ok = true;
            for (Uint32 face = 0; face < 6 && read_ok; ++face)
            {
                std::vector<float> texel;
                read_ok = read_subresource_texel(device, context, irradiance, 0, face, 2, 2, texel, note);
                if (read_ok && !texel.empty())
                {
                    samples.push_back(texel[0]); // 白环境 → R=G=B，取 R 即可
                }
            }
            m.ok = read_ok && assert_uniform_positive(samples, /*min=*/0.05f, /*spread=*/0.15f,
                                                     /*mean_lo=*/0.5f, /*mean_hi=*/3.5f, m.note);
            std::printf("[ibl] %-16s : %s — %s\n", m.key.c_str(), m.ok ? "ok" : "FAIL", m.note.c_str());
            measured.push_back(std::move(m));
        }
        {
            Measured m;
            m.key = "P5-prefilter";
            const TextureDesc& d = prefiltered->GetDesc();
            const Uint32 last_mip = d.MipLevels > 0 ? d.MipLevels - 1 : 0;
            std::vector<float> samples;
            std::string note;
            bool read_ok = true;
            // mip0 + 最粗 mip，各取六面中心：白环境 → 全部应 ≈ 同一常数
            for (Uint32 pass = 0; pass < 2 && read_ok; ++pass)
            {
                const Uint32 mip = (pass == 0) ? 0u : last_mip;
                const Uint32 dim = std::max(d.Width >> mip, 1u);
                for (Uint32 face = 0; face < 6 && read_ok; ++face)
                {
                    std::vector<float> texel;
                    read_ok = read_subresource_texel(device, context, prefiltered, mip, face, dim / 2, dim / 2,
                                                     texel, note);
                    if (read_ok && !texel.empty())
                    {
                        samples.push_back(texel[0]);
                    }
                }
            }
            m.ok = read_ok && assert_uniform_positive(samples, /*min=*/0.05f, /*spread=*/0.25f,
                                                     /*mean_lo=*/0.3f, /*mean_hi=*/3.5f, m.note);
            std::printf("[ibl] %-16s : %s — %s\n", m.key.c_str(), m.ok ? "ok" : "FAIL", m.note.c_str());
            measured.push_back(std::move(m));
        }
    }

    int ok_count = 0;
    for (const auto& m : measured)
    {
        if (m.ok)
        {
            ++ok_count;
        }
    }
    std::printf("[ibl] summary backend=%s ok=%d/%zu\n", backend_name(backend), ok_count, measured.size());

    if (window)
    {
        glfwDestroyWindow(window);
        glfwTerminate();
    }

    const int mismatches = check_expect(expect, measured);
    if (mismatches != 0)
    {
        return 2;
    }
    return (ok_count == static_cast<int>(measured.size())) ? 0 : 2;
}
