// ---------------------------------------------------------------------------
// MSAA 语义探针（v6 `V6.4`，见 `docs/planning/msaa.md` §4 的 `P1` / `P2`）
//
// 回答两个**只能实测**的问题：
//
//   P1  `RGBA8_UNORM_SRGB` 上的 MSAA resolve **在哪个空间平均**？线性空间（`sRGB(mean)`）
//       还是编码空间（`mean(sRGB)`）？四端是否一致？
//       —— 几何：清成黑 + 只画"左下三角"（斜边 = 过屏幕中心的对角线，x+y=0）。
//          斜边上的像素只被**部分覆盖** ⇒ resolve 必然产生中间值。
//       判据**位置无关**（不依赖覆盖率分布，也不受 GL 回读行序翻转影响）：
//          取"非 0 / 255 的像素的均值"与阈值 158 比 —— sRGB 是**凹函数** ⇒
//          `sRGB(mean) > mean(sRGB)`（Jensen 不等式），且**逐覆盖率 k 都有** L(k) > E(k)：
//              k=1/4 → 线性 137 / 编码 64；k=2/4 → 188 / 128；k=3/4 → 225 / 191
//          ⇒ **任意覆盖率分布下** `mean_linear > mean_encoded` 恒成立（间隙 ≥34）。
//          `> 158` ⇒ 线性空间（`P1-resolve-linear`）；`< 158` ⇒ 编码空间（`P1-resolve-encoded`）。
//       两个键**互斥**（与 ddx_probe 的 P3/P4 同一手法）：两个都真 = 判据有 bug。
//
//   P2  多采样**深度靶 + DSV** 四端能否建出，且 MSAA 下深度测试是否真的生效？
//       —— 几何：同一**全屏**三角形画两遍，**先近（z=0.3，红）后远（z=0.7，蓝）**。
//          深度测试正常 ⇒ 远的被剔除 ⇒ **全红**；深度测试失效 ⇒ 后画的覆盖 ⇒ **全蓝**。
//          ⚠️ **顺序敏感正是判别力所在**（若"先远后近"，两种情况都是全红，就什么都测不出来）。
//          ⚠️ 必须**全屏覆盖** —— 第一版用了半屏三角形，未覆盖区是清屏黑，被 `analyze_p2`
//             判成"非红非蓝"，于是把"遮挡其实是对的"误报成 FAIL。**这是探针自身的 bug，不是 DG 的。**
//       配套跑一条非 MSAA 基线（`P2-base-occlusion`，同样"先近后远"）守探针自身不假阳。
//
//   P4   读回口径：`1×` 直渲 vs `N×` resolve 后读回，**非边缘区域是否逐位相同**？
//       —— 用同 `P1` 几何跑两遍（1× 直渲 / N× resolve 到单采样靶），逐像素比对。
//          判据：差异必须**只**落在几何边缘（对角线两侧 ~2 px）内 + 差异占比 ≤ 2%。
//          为什么能要求"逐位相同"：MSAA 未开 sample shading ⇒ 每像素仍在**像素中心**着色一次，
//          全覆盖像素的所有采样同值 ⇒ resolve 出的字节与 1× 一致；只有部分覆盖的边缘像素会变。
//          这条直接回答"上 MSAA 后既有对拍基线要不要重建"。
//
//   P3   **窗口路径**（默认 FBO / 交换链后备缓冲）上的 sRGB + MSAA resolve —— 与 `P1` 同判据，
//       但目的地是后备缓冲（GL 端即默认 FBO 0），正是 DG 自己注明的坏区（issue #124，
//       见 `msaa.md` §3.5.5 发现 B）。**只有 `--window` 才跑**（需要真实窗口 + 交换链）。
//       原理与读回细节见下方 `P3` 段落头注释。
//
//   P4-window  窗口路径的读回口径：`1×` 直渲读回 vs `N×` resolve 后读回 ⇒ **非边缘逐位相同**
//       + 占比 ≤ 2%（与离屏 `P4` 同判据、同几何）。与离屏 `P4` 的**唯一区别是 resolve 目的地**：
//       离屏 resolve 到普通纹理，窗口 resolve 到**后备缓冲**（= DG 自认坏区那条路）。
//       复用 `P3` 已有的 1× 读回 ⇒ **零额外渲染开销** ⇒ 不新增门禁用例（加固既有 `*_window` 用例）。
//
// 与 ddx_probe / dg_array_probe / ibl_probe 同分类：**不经 asg 封装、直链 DG 四后端**。只测、不改 asg。
//
// 用法：
//   msaa_probe -m d3d11|d3d12|gl|vk [--msaa 4] [--expect P1-resolve-linear=ok,...]      # P1 / P2（离屏）
//   msaa_probe --window -m d3d11|d3d12|gl|vk [--msaa 4] [--hold 300] [--expect ...]     # P3 + P4-window
//
// 退出码：0 = 自判通过且 `--expect` 全符；1 = 自判失败（P1 无中间像素 / 判定含糊 / P2 遮挡错 /
//         P3 基线读回错 / P4-window 非边缘不一致）；2 = `--expect` 与实测不符。
// ---------------------------------------------------------------------------

#include <cmath>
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
#include "Platforms/interface/NativeWindow.h"

namespace
{
using namespace Diligent;

//--------------------------------------------------------------------------
// 尺寸与判据阈值
//--------------------------------------------------------------------------
// 128×64：斜边跨越 ~64 个像素 ⇒ 中间值样本充足；尺寸小 ⇒ 四端跑得快。
constexpr Uint32 k_width  = 128;
constexpr Uint32 k_height = 64;

// `P3`（窗口路径）用的窗口尺寸 —— 只是"开窗时申请的客户区大小"，实际以
// `glfwGetFramebufferSize` 为准（DPI 缩放下可能不同）。P1 几何由 SV_VertexID 程序化生成，
// 与分辨率无关 ⇒ 320×180 既保证斜边上有足够多的部分覆盖像素，又足够小。
constexpr Uint32 k_window_width  = 320;
constexpr Uint32 k_window_height = 180;

// P1 判定阈值：线性空间的**最低**可能值 137 与编码空间的**最高**可能值 191 之间。
// 逐覆盖率比较（见文件头）保证任意分布下线性侧均值恒更高，故阈值取两者均值的中间。
constexpr double k_srgb_linear_threshold = 158.0;

// P2 的 z（近 0.3 / 远 0.7）与颜色（红 = 近，蓝 = 远）都写死在各自的 VS 里（无常量缓冲）。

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
// 设备创建（建立参数逐项照抄 src/backend/render_engine.cpp，与 ddx_probe / dg_array_probe 同源）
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
            RefCntAutoPtr<ISwapChain> sc; // GL 后端只能"连窗口一起建"；交换链本身不用
            SwapChainDesc sc_desc;
            sc_desc.Width = k_width;
            sc_desc.Height = k_height;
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
// Shader
//--------------------------------------------------------------------------
// P1：左下三角。顶点 (-1,-1) / (1,-1) / (-1,1) ⇒ 覆盖半平面 x+y<=0，斜边为过中心的对角线。
// ⚠️ 该三角在 D3D/VK（y 向下映射）与 GL（y 向上）上落在**不同半边** —— 但探针只看"是否出现
//    中间值"与"中间值的均值"，与落哪半边无关 ⇒ 天然位置无关。
const char* const k_p1_vs = R"(
struct VSOutput
{
    float4 pos : SV_Position;
};

void main(in uint vid : SV_VertexID, out VSOutput o)
{
    const float2 k_xy[3] = { float2(-1.0, -1.0), float2(1.0, -1.0), float2(-1.0, 1.0) };
    o.pos = float4(k_xy[vid], 0.0, 1.0);
}
)";

const char* const k_p1_ps = R"(
struct PSOutput
{
    float4 color : SV_Target;
};

void main(out PSOutput o)
{
    // 纯白（线性 1.0）：sRGB 靶上编码为 255；未覆盖样本保持清屏黑（0）
    o.color = float4(1.0, 1.0, 1.0, 1.0);
}
)";

// P2：**两次绘制**，同一"全屏三角形"，先近（红，z=0.3）后远（蓝，z=0.7）。
// ⚠️ 必须**全屏覆盖**（否则未覆盖区是清屏黑，会把"遮挡正确"误判成错 —— 第一版就栽在这上面）。
// ⚠️ **顺序敏感正是判别力所在**：深度生效 ⇒ 远的被剔除 ⇒ 全红；深度失效 ⇒ 后画的覆盖 ⇒ 全蓝。
//    若反过来"先远后近"，两种情况都会是全红，就什么都测不出来。
const char* const k_p2_near_vs = R"(
struct VSOutput
{
    float4 pos   : SV_Position;
    float4 color : COLOR0;
};

void main(in uint vid : SV_VertexID, out VSOutput o)
{
    // 全屏三角形：uv (0,0)/(2,0)/(0,2) ⇒ NDC (-1,-1)/(3,-1)/(-1,3)
    const float2 k_uv[3] = { float2(0.0, 0.0), float2(2.0, 0.0), float2(0.0, 2.0) };
    o.pos   = float4(k_uv[vid] * 2.0 - 1.0, 0.3, 1.0);
    o.color = float4(1.0, 0.0, 0.0, 1.0);
}
)";

const char* const k_p2_far_vs = R"(
struct VSOutput
{
    float4 pos   : SV_Position;
    float4 color : COLOR0;
};

void main(in uint vid : SV_VertexID, out VSOutput o)
{
    const float2 k_uv[3] = { float2(0.0, 0.0), float2(2.0, 0.0), float2(0.0, 2.0) };
    o.pos   = float4(k_uv[vid] * 2.0 - 1.0, 0.7, 1.0);
    o.color = float4(0.0, 0.0, 1.0, 1.0);
}
)";

const char* const k_p2_ps = R"(
struct PSInput
{
    float4 pos   : SV_Position;
    float4 color : COLOR0;
};

struct PSOutput
{
    float4 color : SV_Target;
};

void main(in PSInput i, out PSOutput o)
{
    o.color = i.color;
}
)";

//--------------------------------------------------------------------------
// PSO
//--------------------------------------------------------------------------
RefCntAutoPtr<IPipelineState> create_pso(IRenderDevice* device, const char* name, const char* vs_src,
                                         const char* ps_src, TEXTURE_FORMAT rtv_format,
                                         TEXTURE_FORMAT dsv_format, Uint32 sample_count,
                                         bool combined_samplers)
{
    ShaderCreateInfo shader_ci;
    shader_ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    shader_ci.EntryPoint = "main";
    // ⚠️ GL 后端**无条件要求**该标志（`BuildGLSLSourceString: Combined texture samplers are required
    //    to convert HLSL source to GLSL`）—— 即使本探针一个纹理都没有，漏了它连 VS 都建不出来。
    shader_ci.Desc.UseCombinedTextureSamplers = combined_samplers;

    RefCntAutoPtr<IShader> vs;
    RefCntAutoPtr<IShader> ps;

    shader_ci.Desc.ShaderType = SHADER_TYPE_VERTEX;
    shader_ci.Desc.Name = "msaa probe VS";
    shader_ci.Source = vs_src;
    device->CreateShader(shader_ci, &vs);

    shader_ci.Desc.ShaderType = SHADER_TYPE_PIXEL;
    shader_ci.Desc.Name = "msaa probe PS";
    shader_ci.Source = ps_src;
    device->CreateShader(shader_ci, &ps);

    if (!vs || !ps)
    {
        return {};
    }

    GraphicsPipelineStateCreateInfo pso_ci;
    pso_ci.PSODesc.Name = name;
    pso_ci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pso_ci.GraphicsPipeline.NumRenderTargets = 1;
    pso_ci.GraphicsPipeline.RTVFormats[0] = rtv_format;
    pso_ci.GraphicsPipeline.DSVFormat = dsv_format;
    pso_ci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    // 不剔除（三角绕序按 D3D 约定，GL 侧可能相反 ⇒ 开剔除会整片丢失）
    pso_ci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pso_ci.GraphicsPipeline.SmplDesc.Count = static_cast<Uint8>(sample_count);
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = (dsv_format != TEX_FORMAT_UNKNOWN);
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = (dsv_format != TEX_FORMAT_UNKNOWN);
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthFunc = COMPARISON_FUNC_LESS;
    pso_ci.pVS = vs;
    pso_ci.pPS = ps;

    RefCntAutoPtr<IPipelineState> pso;
    device->CreateGraphicsPipelineState(pso_ci, &pso);
    return pso;
}

//--------------------------------------------------------------------------
// 靶创建
//--------------------------------------------------------------------------
// 返回：非 MSAA 颜色靶（也是 resolve 目标）+ 可选 MSAA 颜色靶 + staging。
bool create_color_targets(IRenderDevice* device, TEXTURE_FORMAT format, Uint32 sample_count,
                          RefCntAutoPtr<ITexture>& target, RefCntAutoPtr<ITexture>& msaa_target,
                          RefCntAutoPtr<ITexture>& staging)
{
    TextureDesc rt_desc;
    rt_desc.Name = "msaa probe color";
    rt_desc.Type = RESOURCE_DIM_TEX_2D;
    rt_desc.Width = k_width;
    rt_desc.Height = k_height;
    rt_desc.MipLevels = 1;
    rt_desc.Format = format;
    rt_desc.BindFlags = BIND_RENDER_TARGET;
    rt_desc.Usage = USAGE_DEFAULT;

    device->CreateTexture(rt_desc, nullptr, &target);
    if (!target)
    {
        std::printf("[probe] CreateTexture(color) failed (fmt=%d)\n", static_cast<int>(format));
        return false;
    }

    if (sample_count > 1)
    {
        // 不预查能力位（DG master 的 `RenderDeviceInfo` 不再携带纹理能力表）——
        // **直接尝试创建**，创建结果就是最权威的能力答案（失败会打印并由判据报 fail，不静默跳过）。
        TextureDesc msaa_desc = rt_desc;
        msaa_desc.Name = "msaa probe color (msaa)";
        msaa_desc.SampleCount = sample_count;
        device->CreateTexture(msaa_desc, nullptr, &msaa_target);
        if (!msaa_target)
        {
            std::printf("[probe] CreateTexture(color, SampleCount=%u, fmt=%d) FAILED\n", sample_count,
                        static_cast<int>(format));
            return false;
        }
    }

    TextureDesc st_desc = rt_desc;
    st_desc.Name = "msaa probe staging";
    st_desc.BindFlags = BIND_NONE;
    st_desc.Usage = USAGE_STAGING;
    st_desc.CPUAccessFlags = CPU_ACCESS_READ;
    device->CreateTexture(st_desc, nullptr, &staging);
    if (!staging)
    {
        std::printf("[probe] CreateTexture(staging) failed\n");
        return false;
    }
    return true;
}

// 多采样深度靶 + DSV。`out_ok` 为创建结果（供 P2 判据）。
RefCntAutoPtr<ITexture> create_depth_target(IRenderDevice* device, Uint32 sample_count, bool& out_ok)
{
    TextureDesc desc;
    desc.Name = "msaa probe depth";
    desc.Type = RESOURCE_DIM_TEX_2D;
    desc.Width = k_width;
    desc.Height = k_height;
    desc.MipLevels = 1;
    desc.Format = TEX_FORMAT_D32_FLOAT;
    desc.BindFlags = BIND_DEPTH_STENCIL;
    desc.Usage = USAGE_DEFAULT;
    desc.SampleCount = sample_count;

    RefCntAutoPtr<ITexture> depth;
    device->CreateTexture(desc, nullptr, &depth);
    out_ok = (depth != nullptr);
    if (!out_ok)
    {
        std::printf("[probe] CreateTexture(depth D32_FLOAT, SampleCount=%u) FAILED\n", sample_count);
    }
    return depth;
}

//--------------------------------------------------------------------------
// 回读
//--------------------------------------------------------------------------
struct Pixels
{
    bool                ok = false;
    std::string         note;
    std::vector<Uint8>  rgba; // k_width*k_height*4，行主序
};

Pixels render_and_readback(IDeviceContext* context, IPipelineState* pso, IPipelineState* second_pso,
                           ITextureView* rtv, ITextureView* dsv, ITexture* target,
                           ITexture* msaa_target, ITexture* staging, Uint32 num_vertices,
                           bool clear_depth)
{
    Pixels out;

    // ⚠️ GL 后端要求"RTV / DSV **已绑定**才执行清屏"（见 DeviceContext.h:3177 / :3144）⇒ 先绑后清。
    ITextureView* rtvs[1] = {rtv};
    context->SetRenderTargets(1, rtvs, dsv, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

    const float clear[4] = {0.0f, 0.0f, 0.0f, 0.0f}; // 线性 0 ⇒ sRGB 靶上编码为 0（任何约定下都是 0）
    // ⚠️ 方法名是 `ClearRenderTarget`（不是 `ClearRenderTargetView`），且颜色参数是 `const void*`
    //    （见 DeviceContext.h:3194-3197）。
    context->ClearRenderTarget(rtv, clear, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    if (dsv != nullptr && clear_depth)
    {
        context->ClearDepthStencil(dsv, CLEAR_DEPTH_FLAG, 1.0f, 0,
                                   RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }

    context->SetPipelineState(pso);
    DrawAttribs draw;
    draw.NumVertices = num_vertices;
    context->Draw(draw);

    // P2 用：第二遍 Draw（先近后远 —— 远的这一遍必须真的被深度测试剔除，否则"全蓝"）
    if (second_pso != nullptr)
    {
        context->SetPipelineState(second_pso);
        context->Draw(draw);
    }

    // MSAA 靶先 resolve 到非 MSAA 靶，再统一走"拷到 staging → Map"（探针不追求性能）
    ITexture* color_source = target;
    if (msaa_target != nullptr)
    {
        ResolveTextureSubresourceAttribs attribs;
        attribs.SrcTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
        attribs.DstTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
        context->ResolveTextureSubresource(msaa_target, target, attribs);
    }

    CopyTextureAttribs copy(color_source, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, staging,
                            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    context->CopyTexture(copy);
    context->WaitForIdle();

    // 注意：MapHelper 只覆盖 buffer；纹理子资源必须走 MapTextureSubresource（见 DeviceContext.h）。
    MappedTextureSubresource mapped;
    context->MapTextureSubresource(staging, 0, 0, MAP_READ, MAP_FLAG_NONE, nullptr, mapped);
    if (mapped.pData == nullptr)
    {
        out.note = "map staging failed";
        return out;
    }

    const auto* base = static_cast<const Uint8*>(mapped.pData);
    out.rgba.resize(static_cast<size_t>(k_width) * k_height * 4);
    for (Uint32 y = 0; y < k_height; ++y)
    {
        const auto* src_row = base + static_cast<size_t>(y) * mapped.Stride;
        std::memcpy(out.rgba.data() + static_cast<size_t>(y) * k_width * 4, src_row,
                    static_cast<size_t>(k_width) * 4);
    }
    context->UnmapTextureSubresource(staging, 0, 0);

    out.ok = true;
    return out;
}

//--------------------------------------------------------------------------
// P1 分析：非端点像素的直方图 + 均值 ⇒ 线性 / 编码空间
//--------------------------------------------------------------------------
struct P1Result
{
    bool              has_intermediate = false; // 存在非 0 / 255 的像素 ⇒ MSAA 的 resolve 确实发生了
    Uint32            intermediate_count = 0;
    double            intermediate_mean = 0.0;
    Uint32            distinct[256] = {}; // 仅统计"非端点"值的分布（写入文档用的事实表）
    std::string       verdict;            // "linear" / "encoded" / "ambiguous"
};

P1Result analyze_p1(const Pixels& px, Uint32 width, Uint32 height)
{
    P1Result r;
    double   sum = 0.0;
    for (Uint32 y = 0; y < height; ++y)
    {
        for (Uint32 x = 0; x < width; ++x)
        {
            const Uint8 v = px.rgba[(static_cast<size_t>(y) * width + x) * 4 + 0];
            if (v == 0 || v == 255)
            {
                continue;
            }
            ++r.intermediate_count;
            ++r.distinct[v];
            sum += static_cast<double>(v);
        }
    }

    if (r.intermediate_count == 0)
    {
        r.verdict = "none";
        return r;
    }

    r.has_intermediate = true;
    r.intermediate_mean = sum / static_cast<double>(r.intermediate_count);
    if (r.intermediate_mean > k_srgb_linear_threshold)
    {
        r.verdict = "linear";
    }
    else if (r.intermediate_mean < k_srgb_linear_threshold)
    {
        r.verdict = "encoded";
    }
    else
    {
        r.verdict = "ambiguous";
    }
    return r;
}

//--------------------------------------------------------------------------
// P2 分析：中心区域是否全为"近"色（红）⇒ 深度测试在 MSAA 下生效
//--------------------------------------------------------------------------
struct P2Result
{
    bool        occlusion_ok = false;
    Uint32      red = 0;
    Uint32      blue = 0;
    Uint32      other = 0;
};

P2Result analyze_p2(const Pixels& px)
{
    P2Result r;
    // 取中心 1/2 区域统计（避开边缘覆盖不全带来的过渡像素）
    for (Uint32 y = k_height / 4; y < k_height * 3 / 4; ++y)
    {
        for (Uint32 x = k_width / 4; x < k_width * 3 / 4; ++x)
        {
            const auto* p = px.rgba.data() + (static_cast<size_t>(y) * k_width + x) * 4;
            if (p[0] > 200 && p[2] < 55)
            {
                ++r.red;
            }
            else if (p[2] > 200 && p[0] < 55)
            {
                ++r.blue;
            }
            else
            {
                ++r.other;
            }
        }
    }
    // 全红 ⇒ 远的被深度剔除 ⇒ 生效
    r.occlusion_ok = (r.red > 0 && r.blue == 0 && r.other == 0);
    return r;
}

//--------------------------------------------------------------------------
// P4 分析：`1×` 直渲 vs `N×` resolve 后读回 —— 差异必须**只**出现在几何边缘（对角线）附近
//--------------------------------------------------------------------------
// 判据（读回口径，见 `planning/msaa.md` §4 的 `P4`）：
//   ① **非边缘区域逐位相同** —— 差异像素必须全部落在对角线两侧 ~2 px 的带内；
//   ② 差异占比 ≤ **2%**（沿用跨实现档阈值）。
// 为什么"非边缘逐位相同"成立：MSAA（未开 sample shading）**每像素仍只在像素中心着色一次**，
// 全覆盖像素的所有采样拿到同一个值 ⇒ resolve 出的字节与 1× 直渲**逐位一致**；只有"部分覆盖"
// 的边缘像素会与背景平均 ⇒ 必然不同。
// ⚠️ 几何在**图像空间**是 u+v=0 或 u−v=0 之一（取决于该端是否做 y 翻转）⇒ 判据对**两条对角线**
//    取最小距离，天然与翻转无关（v→−v 只会把两者互换）。
struct P4Result
{
    bool   sizes_ok = false;
    Uint32 total = 0;           // 参与比较的像素数
    Uint32 diff = 0;            // 与 1× 不同的像素数
    Uint32 out_of_band = 0;     // 差异中**不在**对角线邻域内的（应为 0）
    double worst_band_px = 0.0; // 差异像素里离最近对角线的**最大**距离（像素，供记录/定阈值）
};

P4Result analyze_p4(const Pixels& a, const Pixels& b, Uint32 width, Uint32 height)
{
    P4Result r;
    const size_t expected = static_cast<size_t>(width) * height * 4;
    if (a.rgba.size() != expected || b.rgba.size() != expected)
    {
        return r;
    }
    r.sizes_ok = true;

    // 1 px 的 NDC 步长取**较短边**的 2/min(W,H)（较粗的那个）⇒ 换算成"像素距离"时偏**严格**。
    const double pixel_ndc = 2.0 / static_cast<double>(width < height ? width : height);
    constexpr double k_band_px = 2.0; // 允许差异落在对角线两侧 2 px 内

    for (Uint32 y = 0; y < height; ++y)
    {
        for (Uint32 x = 0; x < width; ++x)
        {
            const size_t i = (static_cast<size_t>(y) * width + x) * 4;
            ++r.total;
            if (a.rgba[i + 0] == b.rgba[i + 0] && a.rgba[i + 1] == b.rgba[i + 1] &&
                a.rgba[i + 2] == b.rgba[i + 2] && a.rgba[i + 3] == b.rgba[i + 3])
            {
                continue;
            }
            ++r.diff;

            // 像素中心 → NDC（翻转与否不影响 min(|u+v|,|u−v|)）。
            const double u = (static_cast<double>(x) + 0.5) / width * 2.0 - 1.0;
            const double v = (static_cast<double>(y) + 0.5) / height * 2.0 - 1.0;
            const double su = std::abs(u + v);
            const double sv = std::abs(u - v);
            const double d  = (su < sv ? su : sv) / 1.4142135623730951; // 到最近对角线的垂距（NDC）
            const double d_px = d / pixel_ndc;
            if (d_px > r.worst_band_px)
            {
                r.worst_band_px = d_px;
            }
            if (d_px > k_band_px)
            {
                ++r.out_of_band;
            }
        }
    }
    return r;
}

//--------------------------------------------------------------------------
// P3：窗口路径（默认 FBO / 交换链后备缓冲）上的 sRGB + MSAA resolve
//--------------------------------------------------------------------------
// 与 `P1` 同判据，但 resolve 的**目的地是交换链后备缓冲**（GL 端即默认 FBO 0）—— 正是 DG 在
// 源码里自己注明的坏区（`DeviceContextGLImpl::CommitDefaultFramebuffer`：
// "sRGB conversion control for default framebuffers is totally broken"，issue #124，
// 见 `docs/planning/msaa.md` §3.5.5 发现 B）。若 GL 在这里多做/少做一次 sRGB 编码，症状是
// 画面发灰或过亮；数值上表现为斜边中间值不再是线性侧的 188 附近（或退化为编码侧 128 附近）。
// 读回：resolve 到后备缓冲后，再 `CopyTexture(后备缓冲 → staging)` —— DG 的 GL 后端**显式支持**
// 从默认 FBO 读（`DeviceContextGLImpl::CopyTexture` 里 `GetGLTextureHandle() == 0` 的分支会绑
// `GetDefaultFBO()` 作 read framebuffer）。
// ⚠️ 唯一偏离生产配置之处：为让 VK 能把后备缓冲当 copy 源，交换链 `Usage` 显式加了
//    `SWAP_CHAIN_USAGE_COPY_SOURCE`（默认只有 `RENDER_TARGET`）。该位不影响 sRGB 语义。
//
// 用法：msaa_probe --window -m d3d11|d3d12|gl|vk [--msaa 4] [--hold N]

// 四后端「设备 + 交换链」创建（逐分支照抄 gl_minimal 的 create_device_and_swap_chain，
// 只多 `Usage` 里的 `COPY_SOURCE` 与 GL 的 separable programs）。
bool create_device_and_swap_chain(Backend backend, void* native_window, Uint32 width, Uint32 height,
                                  RefCntAutoPtr<IRenderDevice>& device,
                                  RefCntAutoPtr<IDeviceContext>& context,
                                  RefCntAutoPtr<ISwapChain>& swap_chain)
{
    SwapChainDesc sc_desc;
    sc_desc.Width = width;
    sc_desc.Height = height;
    // 生产路径（asg render_engine）只有 RENDER_TARGET；这里加 COPY_SOURCE 纯粹为了能读回后备缓冲。
    sc_desc.ColorBufferFormat = TEX_FORMAT_RGBA8_UNORM_SRGB; // 要测的就是 sRGB 表面
    sc_desc.Usage = SWAP_CHAIN_USAGE_RENDER_TARGET | SWAP_CHAIN_USAGE_COPY_SOURCE;

    NativeWindow window{native_window};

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
            factory->CreateDeviceAndContextsD3D11(ci, &device, &context);
            if (!device || !context)
            {
                std::printf("[probe] D3D11 device/context failed\n");
                return false;
            }
            factory->CreateSwapChainD3D11(device, context, sc_desc, FullScreenModeDesc{}, window, &swap_chain);
            return swap_chain != nullptr;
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
            factory->CreateDeviceAndContextsD3D12(ci, &device, &context);
            if (!device || !context)
            {
                std::printf("[probe] D3D12 device/context failed\n");
                return false;
            }
            factory->CreateSwapChainD3D12(device, context, sc_desc, FullScreenModeDesc{}, window, &swap_chain);
            return swap_chain != nullptr;
        }
        case Backend::OpenGL:
        {
            auto* factory = GetEngineFactoryOpenGL();
            if (factory == nullptr)
            {
                std::printf("[probe] GetEngineFactoryOpenGL failed\n");
                return false;
            }
            EngineGLCreateInfo ci;
            ci.Window = window;
            ci.Features.SeparablePrograms = DEVICE_FEATURE_STATE_ENABLED;
            factory->CreateDeviceAndSwapChainGL(ci, &device, &context, sc_desc, &swap_chain);
            return device && context && swap_chain;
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
            factory->CreateDeviceAndContextsVk(ci, &device, &context);
            if (!device || !context)
            {
                std::printf("[probe] Vulkan device/context failed\n");
                return false;
            }
            factory->CreateSwapChainVk(device, context, sc_desc, window, &swap_chain);
            return swap_chain != nullptr;
        }
    }
    return false;
}

// 窗口路径的一次性资源（建一次、多帧复用 —— 免得每帧重编 PSO）。
struct WindowPath
{
    RefCntAutoPtr<ITexture>       msaa_color;     // `sample_count > 1` 才有
    RefCntAutoPtr<ITextureView>   msaa_color_rtv; // 显式 sRGB 视图（D3D 下靶是 typeless，见下）
    RefCntAutoPtr<ITexture>       msaa_depth;     // 同上
    RefCntAutoPtr<ITexture>       staging;        // 后备缓冲的读回落点（格式随后备缓冲）
    RefCntAutoPtr<IPipelineState> pso;
};

bool create_window_path(Backend backend, IRenderDevice* device, Uint32 sample_count, Uint32 width,
                        Uint32 height, TEXTURE_FORMAT backbuffer_format, WindowPath& path,
                        std::string& note)
{
    if (sample_count > 1)
    {
        // ⚠️ **本探针发现的关键约束**：D3D 的交换链图像**本身不是 sRGB**（sRGB 只在 RTV 视图上，
        //    见 `SwapChainD3D11Impl::CreateRTVandDSV` 的 `RTVDesc.Format = ColorBufferFormat`），
        //    而 `ResolveSubresource` 要求源/目标格式**精确相同或 typeless**
        //    （`VerifyResolveTextureSubresourceAttribs`）⇒ D3D 端多采样靶必须建成 **typeless**，
        //    再用 sRGB 的 RTV 视图渲染（与 DG 官方 `Tutorial17_MSAA` 同处理）。
        //    VK / GL 的交换链图像**就是** sRGB ⇒ 直接按 sRGB 建、用默认视图即可。
        const bool is_d3d = (backend == Backend::D3D11 || backend == Backend::D3D12);

        TextureDesc c;
        c.Name = "msaa probe P3 color(msaa)";
        c.Type = RESOURCE_DIM_TEX_2D;
        c.Width = width;
        c.Height = height;
        c.MipLevels = 1;
        c.Format = is_d3d ? TEX_FORMAT_RGBA8_TYPELESS : TEX_FORMAT_RGBA8_UNORM_SRGB;
        c.ClearValue.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
        c.BindFlags = BIND_RENDER_TARGET;
        c.SampleCount = sample_count;
        device->CreateTexture(c, nullptr, &path.msaa_color);
        if (!path.msaa_color)
        {
            note = "多采样颜色靶创建失败";
            return false;
        }

        // 显式建 sRGB 的 RTV 视图（typeless 靶必须给定视图格式；非 D3D 端等价于默认视图）。
        TextureViewDesc color_view;
        color_view.ViewType = TEXTURE_VIEW_RENDER_TARGET;
        color_view.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
        path.msaa_color->CreateView(color_view, &path.msaa_color_rtv);
        if (!path.msaa_color_rtv)
        {
            note = "多采样颜色靶 RTV 创建失败";
            return false;
        }

        TextureDesc d;
        d.Name = "msaa probe P3 depth(msaa)";
        d.Type = RESOURCE_DIM_TEX_2D;
        d.Width = width;
        d.Height = height;
        d.MipLevels = 1;
        d.Format = TEX_FORMAT_D32_FLOAT;
        d.ClearValue.Format = TEX_FORMAT_D32_FLOAT;
        d.BindFlags = BIND_DEPTH_STENCIL;
        d.SampleCount = sample_count;
        device->CreateTexture(d, nullptr, &path.msaa_depth);
        if (!path.msaa_depth)
        {
            note = "多采样深度靶创建失败";
            return false;
        }
    }

    TextureDesc st;
    st.Name = "msaa probe P3 staging";
    st.Type = RESOURCE_DIM_TEX_2D;
    st.Width = width;
    st.Height = height;
    st.MipLevels = 1;
    // staging 必须与后备缓冲纹理**同格式**（`CopyTexture` 不做格式转换）：D3D 端后备缓冲纹理是
    // `RGBA8_UNORM`（sRGB 只在 RTV 视图上），GL / VK 端是 `RGBA8_UNORM_SRGB`。
    st.Format = backbuffer_format;
    st.Usage = USAGE_STAGING;
    st.CPUAccessFlags = CPU_ACCESS_READ;
    device->CreateTexture(st, nullptr, &path.staging);
    if (!path.staging)
    {
        note = "staging 创建失败";
        return false;
    }

    // GL 后端用 HLSL 源时**无条件要求** combined texture samplers（见 create_pso 注释）。
    path.pso = create_pso(device, "msaa probe P3", k_p1_vs, k_p1_ps, TEX_FORMAT_RGBA8_UNORM_SRGB,
                          TEX_FORMAT_D32_FLOAT, sample_count, backend == Backend::OpenGL);
    if (!path.pso)
    {
        note = "PSO 创建失败";
        return false;
    }
    return true;
}

// 画一帧 P1 几何：`sample_count > 1` 时画到多采样靶、再 resolve 到后备缓冲；否则直接画到后备缓冲。
void draw_window_frame(IDeviceContext* context, ISwapChain* swap_chain, const WindowPath& path)
{
    ITextureView* backbuffer_rtv = swap_chain->GetCurrentBackBufferRTV();
    ITextureView* rtv = backbuffer_rtv;
    if (path.msaa_color_rtv != nullptr)
    {
        rtv = path.msaa_color_rtv; // 显式 sRGB 视图（D3D 下靶是 typeless）
    }
    ITextureView* dsv = (path.msaa_depth != nullptr)
                            ? path.msaa_depth->GetDefaultView(TEXTURE_VIEW_DEPTH_STENCIL)
                            : swap_chain->GetDepthBufferDSV();

    // ⚠️ GL 要求「RTV / DSV 已绑定才执行清屏」⇒ 先绑后清（同 render_and_readback）。
    ITextureView* rtvs[1] = {rtv};
    context->SetRenderTargets(1, rtvs, dsv, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    const float clear[4] = {0.0f, 0.0f, 0.0f, 0.0f}; // 线性 0（任何约定下编码后都是 0）
    context->ClearRenderTarget(rtv, clear, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    context->ClearDepthStencil(dsv, CLEAR_DEPTH_FLAG, 1.0f, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

    context->SetPipelineState(path.pso);
    DrawAttribs draw;
    draw.NumVertices = 3;
    context->Draw(draw);

    if (path.msaa_color != nullptr)
    {
        ResolveTextureSubresourceAttribs attribs;
        attribs.SrcTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
        attribs.DstTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
        // ⚠️ 必须**显式**指定 resolve 格式为 sRGB：D3D 端源是 typeless、目标是 `RGBA8_UNORM`，
        //    若不指定 DG 会退化为按 `RGBA8_UNORM` 解析（编码空间平均 ⇒ 中间值变 128）。
        //    指定 sRGB 后 D3D11 才用 `DXGI_FORMAT_*_UNORM_SRGB` 做**线性空间**平均。
        attribs.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
        context->ResolveTextureSubresource(path.msaa_color, backbuffer_rtv->GetTexture(), attribs);
    }
}

// 读回当前后备缓冲（`CopyTexture` → staging → `Map`）。
bool readback_backbuffer(IDeviceContext* context, ISwapChain* swap_chain, ITexture* staging,
                         Uint32 width, Uint32 height, std::vector<Uint8>& out_rgba, std::string& note)
{
    CopyTextureAttribs copy(swap_chain->GetCurrentBackBufferRTV()->GetTexture(),
                            RESOURCE_STATE_TRANSITION_MODE_TRANSITION, staging,
                            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    context->CopyTexture(copy);
    context->WaitForIdle();

    MappedTextureSubresource mapped;
    context->MapTextureSubresource(staging, 0, 0, MAP_READ, MAP_FLAG_NONE, nullptr, mapped);
    if (mapped.pData == nullptr)
    {
        note = "map staging failed";
        return false;
    }

    const auto* base = static_cast<const Uint8*>(mapped.pData);
    out_rgba.resize(static_cast<size_t>(width) * height * 4);
    for (Uint32 y = 0; y < height; ++y)
    {
        std::memcpy(out_rgba.data() + static_cast<size_t>(y) * width * 4,
                    base + static_cast<size_t>(y) * mapped.Stride, static_cast<size_t>(width) * 4);
    }
    context->UnmapTextureSubresource(staging, 0, 0);
    return true;
}

// P3 汇总：1× 基线（守"窗口读回链"本身）+ MSAA 档判据。
void run_window_probe(Backend backend, IRenderDevice* device, IDeviceContext* context,
                      ISwapChain* swap_chain, Uint32 sample_count, Uint32 width, Uint32 height,
                      std::vector<std::pair<std::string, bool>>& measured)
{
    // 后备缓冲**纹理**的格式（D3D 端是 `RGBA8_UNORM`，GL / VK 端是 `RGBA8_UNORM_SRGB`）——
    // staging 必须与之一致（`CopyTexture` 不做格式转换）。
    const TEXTURE_FORMAT backbuffer_format =
        swap_chain->GetCurrentBackBufferRTV()->GetTexture()->GetDesc().Format;

    // 1× 基线的读回像素要**留住**：后面 `P4-window-*` 拿它与 `N×` resolve 后的读回逐像素比对。
    Pixels base_px;

    // ---- 1× 基线：直接画到后备缓冲。1× 无 MSAA ⇒ 边缘只应是 0/255，不该有中间值 ----
    {
        bool base_ok = false;
        WindowPath path;
        std::string note;
        if (!create_window_path(backend, device, 1, width, height, backbuffer_format, path, note))
        {
            std::printf("[probe] P3-base FAIL: %s\n", note.c_str());
        }
        else
        {
            draw_window_frame(context, swap_chain, path);
            std::vector<Uint8> rgba;
            if (!readback_backbuffer(context, swap_chain, path.staging, width, height, rgba, note))
            {
                std::printf("[probe] P3-base FAIL: %s\n", note.c_str());
            }
            else
            {
                Pixels px;
                px.ok = true;
                px.rgba = std::move(rgba);
                const P1Result b = analyze_p1(px, width, height);
                base_ok = (b.intermediate_count == 0);
                std::printf("[probe] P3-base intermediate=%u mean=%.2f ok=%s\n", b.intermediate_count,
                            b.intermediate_mean, base_ok ? "ok" : "FAIL");
                base_px = std::move(px); // analyze_p1 取 const& ⇒ 此处 px 仍完整
            }
        }
        measured.push_back({"P3-window-base", base_ok});
    }

    if (sample_count <= 1)
    {
        std::printf("[probe] P3 SKIPPED（--msaa 1 无多重采样）\n");
        return;
    }

    // ---- MSAA 档：resolve 到后备缓冲 → 读回 → 同 P1 判据 ----
    WindowPath path;
    std::string note;
    if (!create_window_path(backend, device, sample_count, width, height, backbuffer_format, path, note))
    {
        std::printf("[probe] P3 FAIL: %s\n", note.c_str());
        measured.push_back({"P3-window-resolve-linear", false});
        return;
    }

    draw_window_frame(context, swap_chain, path);
    std::vector<Uint8> rgba;
    if (!readback_backbuffer(context, swap_chain, path.staging, width, height, rgba, note))
    {
        std::printf("[probe] P3 FAIL: %s\n", note.c_str());
        measured.push_back({"P3-window-resolve-linear", false});
        return;
    }

    Pixels px;
    px.ok = true;
    px.rgba = std::move(rgba);
    const P1Result r = analyze_p1(px, width, height);
    std::printf("[probe] P3 intermediate_pixels=%u mean=%.2f verdict=%s\n", r.intermediate_count,
                r.intermediate_mean, r.verdict.c_str());
    std::printf("[probe] P3 histogram(non-endpoint value:count)=");
    for (Uint32 v = 1; v < 255; ++v)
    {
        if (r.distinct[v] != 0)
        {
            std::printf("%u:%u ", v, r.distinct[v]);
        }
    }
    std::printf("\n");

    measured.push_back({"P3-window-intermediate-pixels", r.has_intermediate});
    measured.push_back({"P3-window-resolve-linear", r.verdict == "linear"});
    measured.push_back({"P3-window-resolve-encoded", r.verdict == "encoded"});

    // ---- P4（窗口路径）：`1×` 直渲读回 vs `N×` resolve 后读回 ⇒ **非边缘必须逐位相同** ----
    // 与离屏 P4 同判据（几何 = 同一条对角线 ⇒ 判据天然与翻转无关），但**目的地是交换链后备缓冲**
    // （GL 端即默认 FBO 0）。为什么值得在窗口路径再测一遍：离屏走的是"多采样靶 → resolve 到**普通纹理**"，
    // 窗口走的是"多采样靶 → resolve 到**后备缓冲**"，后者正是 DG 自认的坏区（issue #124）；
    // 若某端在后备缓冲这条路上多做一次 sRGB 编码、或 resolve 污染了内部像素，这里会报警 ——
    // 而不是等到"窗口里画面发灰"或"对拍基线莫名其妙红了"才发现。
    // 复用同一趟读回 ⇒ **零额外渲染开销**（这也是本档不新增门禁用例的原因）。
    if (!base_px.ok)
    {
        std::printf("[probe] P4-window SKIPPED（1× 基线读回失败 ⇒ 无对照）\n");
        measured.push_back({"P4-window-interior-identical", false});
        measured.push_back({"P4-window-edge-only", false});
        return;
    }
    {
        const P4Result r4 = analyze_p4(base_px, px, width, height);
        const double ratio =
            (r4.total != 0) ? static_cast<double>(r4.diff) / static_cast<double>(r4.total) : 0.0;
        const bool interior_identical = r4.sizes_ok && (r4.out_of_band == 0);
        const bool edge_only = r4.sizes_ok && (ratio <= 0.02);
        std::printf("[probe] P4-window diff=%u/%u (%.2f%%) out_of_band=%u worst_band=%.2fpx\n", r4.diff,
                    r4.total, ratio * 100.0, r4.out_of_band, r4.worst_band_px);
        measured.push_back({"P4-window-interior-identical", interior_identical});
        measured.push_back({"P4-window-edge-only", edge_only});
    }
}

//--------------------------------------------------------------------------
// 参数
//--------------------------------------------------------------------------
bool parse_args(int argc, char* argv[], Backend& backend, Uint32& sample_count, std::string& expect,
                bool& window_mode, Uint32& hold_frames)
{
    backend = Backend::Vulkan;
    sample_count = 4; // 本探针的主题就是多采样；`--msaa 1` 可跑基线对照
    window_mode = false;
    hold_frames = 0;

    for (int i = 1; i < argc; ++i)
    {
        if ((std::strcmp(argv[i], "-m") == 0 || std::strcmp(argv[i], "--mode") == 0) && i + 1 < argc)
        {
            const char* value = argv[++i];
            if (std::strcmp(value, "d3d11") == 0)
            {
                backend = Backend::D3D11;
            }
            else if (std::strcmp(value, "d3d12") == 0)
            {
                backend = Backend::D3D12;
            }
            else if (std::strcmp(value, "gl") == 0 || std::strcmp(value, "opengl") == 0)
            {
                backend = Backend::OpenGL;
            }
            else if (std::strcmp(value, "vk") == 0 || std::strcmp(value, "vulkan") == 0)
            {
                backend = Backend::Vulkan;
            }
            else
            {
                std::printf("[probe] unknown backend '%s'\n", value);
                return false;
            }
        }
        else if (std::strcmp(argv[i], "--msaa") == 0 && i + 1 < argc)
        {
            sample_count = static_cast<Uint32>(std::atoi(argv[++i]));
        }
        else if (std::strcmp(argv[i], "--expect") == 0 && i + 1 < argc)
        {
            expect = argv[++i];
        }
        else if (std::strcmp(argv[i], "--window") == 0)
        {
            window_mode = true; // 跑 P3（窗口路径），而不是离屏的 P1 / P2
        }
        else if (std::strcmp(argv[i], "--hold") == 0 && i + 1 < argc)
        {
            hold_frames = static_cast<Uint32>(std::atoi(argv[++i])); // 供人工肉眼比对的呈现帧数
        }
        else
        {
            std::printf("[probe] unknown arg '%s'\n", argv[i]);
            return false;
        }
    }
    return true;
}

int check_expect(const std::string& spec, const std::vector<std::pair<std::string, bool>>& measured)
{
    int mismatches = 0;
    size_t pos = 0;
    while (pos < spec.size())
    {
        const size_t comma = spec.find(',', pos);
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
        const bool want_ok = (want == "ok");
        if (!want_ok && want != "fail")
        {
            std::printf("[probe] expect '%s' value must be ok/fail\n", item.c_str());
            ++mismatches;
            continue;
        }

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

//--------------------------------------------------------------------------
// P3 主流程（窗口路径）：开窗 → 建设备/交换链 → 跑判据 → （可选）保持呈现供肉眼比对
//--------------------------------------------------------------------------
int run_window_mode(Backend backend, Uint32 sample_count, const std::string& expect, Uint32 hold_frames)
{
    if (!glfwInit())
    {
        std::printf("[probe] glfwInit failed\n");
        return 1;
    }
    // 与 msaa_probe 的离屏路径不同：窗口路径需要真实窗口（四端都要，交换链依附于它）。
    // 可见窗口是刻意的 —— 这也是"手动档"用途（必要时人工看 GL 是否发灰/过亮）。
    glfwWindowHint(GLFW_VISIBLE, GLFW_TRUE);
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API); // DG 自管像素格式/surface
    GLFWwindow* window = glfwCreateWindow(static_cast<int>(k_window_width),
                                          static_cast<int>(k_window_height),
                                          "DG MSAA Probe (P3 window)", nullptr, nullptr);
    if (window == nullptr)
    {
        std::printf("[probe] glfwCreateWindow failed\n");
        glfwTerminate();
        return 1;
    }

    int fb_width = static_cast<int>(k_window_width);
    int fb_height = static_cast<int>(k_window_height);
    glfwGetFramebufferSize(window, &fb_width, &fb_height);
    if (fb_width <= 0 || fb_height <= 0)
    {
        std::printf("[probe] framebuffer size is 0\n");
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }
    const auto width = static_cast<Uint32>(fb_width);
    const auto height = static_cast<Uint32>(fb_height);

    RefCntAutoPtr<IRenderDevice>  device;
    RefCntAutoPtr<IDeviceContext> context;
    RefCntAutoPtr<ISwapChain>     swap_chain;
    if (!create_device_and_swap_chain(backend, glfwGetWin32Window(window), width, height, device, context,
                                      swap_chain))
    {
        std::printf("[probe] P3 backend=%s device/swap_chain creation FAILED\n", backend_name(backend));
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }
    std::printf("[probe] P3 backend=%s msaa=%u window=%ux%u\n", backend_name(backend), sample_count, width,
                height);

    std::vector<std::pair<std::string, bool>> measured;
    run_window_probe(backend, device, context, swap_chain, sample_count, width, height, measured);

    std::printf("[probe] ===== 事实表（P3 窗口路径）=====\n");
    for (const auto& kv : measured)
    {
        std::printf("[probe]   %-30s = %s\n", kv.first.c_str(), kv.second ? "ok" : "fail");
    }

    int exit_code = 0;
    // 自判：1× 基线必须过（守"窗口读回链"本身）；MSAA 档必须出现中间值（否则 resolve 没发生）；
    // P4-window 的非边缘逐位相同是**硬不变量**（破了 ⇒ 对拍基线口径被打破）。
    for (const auto& kv : measured)
    {
        if (kv.first == "P3-window-base" && !kv.second)
        {
            std::printf("[probe] 自判 FAIL: P3 基线（1×）窗口读回错 ⇒ 该端结论不可信\n");
            exit_code = 1;
        }
        if (kv.first == "P3-window-intermediate-pixels" && !kv.second)
        {
            std::printf("[probe] 自判 FAIL: P3 未出现中间值 —— 窗口路径的 resolve 未按预期发生\n");
            exit_code = 1;
        }
        // 硬不变量（同离屏 P4）：resolve 只能改**被部分覆盖的边缘像素** ⇒ 非边缘必须逐位相同。
        // 破了就意味着"上 MSAA 后既有对拍基线口径被打破"，任何阈值都不该容忍 ⇒ 直接判 FAIL。
        if (kv.first == "P4-window-interior-identical" && !kv.second)
        {
            std::printf("[probe] 自判 FAIL: P4-window resolve 污染了非边缘像素（超出对角线 %.0f px 带）\n",
                        2.0);
            exit_code = 1;
        }
    }
    if (!expect.empty())
    {
        const int mismatches = check_expect(expect, measured);
        if (mismatches != 0)
        {
            std::printf("[probe] --expect 不符：%d 项\n", mismatches);
            exit_code = 2;
        }
    }

    // 可选：保持窗口呈现若干帧，供人工肉眼比对（`--hold N`）。复用同一套资源，不重编 PSO。
    if (hold_frames > 0)
    {
        WindowPath path;
        std::string note;
        const TEXTURE_FORMAT backbuffer_format =
            swap_chain->GetCurrentBackBufferRTV()->GetTexture()->GetDesc().Format;
        if (create_window_path(backend, device, sample_count, width, height, backbuffer_format, path, note))
        {
            std::printf("[probe] hold %u frames for visual inspection...\n", hold_frames);
            for (Uint32 i = 0; i < hold_frames; ++i)
            {
                glfwPollEvents();
                draw_window_frame(context, swap_chain, path);
                swap_chain->Present();
            }
        }
        else
        {
            std::printf("[probe] hold skipped: %s\n", note.c_str());
        }
    }

    glfwDestroyWindow(window);
    glfwTerminate();
    std::printf("[probe] exit=%d\n", exit_code);
    return exit_code;
}

} // namespace

int main(int argc, char* argv[])
{
    // 探针要在崩溃时也能看到进度：stdout 走管道时全缓冲，崩了会整段丢；这里改为无缓冲。
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("[probe] start\n");

    Backend     backend = Backend::Vulkan;
    Uint32      sample_count = 4;
    std::string expect;
    bool        window_mode = false;
    Uint32      hold_frames = 0;
    if (!parse_args(argc, argv, backend, sample_count, expect, window_mode, hold_frames))
    {
        return 1;
    }

    // P3：窗口路径走独立流程（需要真实窗口 + 交换链，与离屏的 P1 / P2 不同构）。
    if (window_mode)
    {
        return run_window_mode(backend, sample_count, expect, hold_frames);
    }

    // 仅 OpenGL 需要窗口
    GLFWwindow* window = nullptr;
    if (backend == Backend::OpenGL)
    {
        if (!glfwInit())
        {
            std::printf("[probe] glfwInit failed\n");
            return 1;
        }
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        window = glfwCreateWindow(static_cast<int>(k_width), static_cast<int>(k_height),
                                  "DG MSAA Probe", nullptr, nullptr);
        if (window == nullptr)
        {
            std::printf("[probe] glfwCreateWindow failed\n");
            glfwTerminate();
            return 1;
        }
    }

    RefCntAutoPtr<IRenderDevice>  device;
    RefCntAutoPtr<IDeviceContext> context;
    const bool created = create_device(backend, window ? glfwGetWin32Window(window) : nullptr, device,
                                       context);
    if (!created || !device || !context)
    {
        std::printf("[probe] backend=%s device creation FAILED\n", backend_name(backend));
        if (window)
        {
            glfwDestroyWindow(window);
            glfwTerminate();
        }
        return 1;
    }

    std::printf("[probe] backend=%s msaa=%u\n", backend_name(backend), sample_count);
    const auto& caps = device->GetDeviceInfo();
    std::printf("[probe] caps NDC.MinZ=%.3f NDC.YtoVScale=%.3f\n", static_cast<double>(caps.NDC.MinZ),
                static_cast<double>(caps.NDC.YtoVScale));

    //==========================================================================
    // P1：sRGB 靶上的 MSAA resolve 在哪个空间平均
    //==========================================================================
    std::vector<std::pair<std::string, bool>> measured;
    bool p1_ran = false;
    std::string p1_verdict;

    if (sample_count <= 1)
    {
        // 无 MSAA ⇒ 斜边像素只会是 0 或 255，"中间值"这一现象本身不存在 ⇒ P1 不适用。
        std::printf("[probe] P1 SKIPPED（--msaa 1 无多重采样；P1 只在 --msaa > 1 时有意义）\n");
    }
    else
    {
        RefCntAutoPtr<ITexture> target;
        RefCntAutoPtr<ITexture> msaa_target;
        RefCntAutoPtr<ITexture> staging;
        if (!create_color_targets(device, TEX_FORMAT_RGBA8_UNORM_SRGB, sample_count, target,
                                  msaa_target, staging))
        {
            std::printf("[probe] P1 FAIL: 创建 %u× RGBA8_UNORM_SRGB 靶失败\n", sample_count);
        }
        else
        {
            const bool combined_samplers = (backend == Backend::OpenGL);
            auto       pso = create_pso(device, "msaa probe P1", k_p1_vs, k_p1_ps,
                                        TEX_FORMAT_RGBA8_UNORM_SRGB, TEX_FORMAT_UNKNOWN, sample_count,
                                        combined_samplers);
            if (!pso)
            {
                std::printf("[probe] P1 FAIL: PSO 创建失败（SampleCount=%u）\n", sample_count);
            }
            else
            {
                auto* rtv = (msaa_target ? msaa_target : target)->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
                const Pixels px = render_and_readback(context, pso, nullptr, rtv, nullptr, target,
                                                      msaa_target, staging, 3, false);
                if (!px.ok)
                {
                    std::printf("[probe] P1 FAIL: %s\n", px.note.c_str());
                }
                else
                {
                    p1_ran = true;
                    const P1Result r = analyze_p1(px, k_width, k_height);
                    p1_verdict = r.verdict;

                    std::printf("[probe] P1 intermediate_pixels=%u mean=%.2f verdict=%s\n",
                                r.intermediate_count, r.intermediate_mean, r.verdict.c_str());
                    std::printf("[probe] P1 histogram(non-endpoint value:count)=");
                    Uint32 printed = 0;
                    for (Uint32 v = 1; v < 255; ++v)
                    {
                        if (r.distinct[v] != 0)
                        {
                            std::printf("%u:%u ", v, r.distinct[v]);
                            ++printed;
                        }
                    }
                    if (printed == 0)
                    {
                        std::printf("(空)");
                    }
                    std::printf("\n");

                    measured.push_back({"P1-intermediate-pixels", r.has_intermediate});
                    measured.push_back({"P1-resolve-linear", r.verdict == "linear"});
                    measured.push_back({"P1-resolve-encoded", r.verdict == "encoded"});
                }
            }
        }
    }

    //==========================================================================
    // P2：多采样深度靶 + DSV 能否建出，且 MSAA 下深度测试是否生效
    //==========================================================================
    bool p2_create_ok = false;
    bool p2_occlusion_ok = false;
    bool p2_base_ok = false;

    {
        const bool combined_samplers = (backend == Backend::OpenGL);

        // ---- 基线：非 MSAA（1 采样）——守探针自身（若这条都错，说明探针逻辑有问题）----
        {
            RefCntAutoPtr<ITexture> target;
            RefCntAutoPtr<ITexture> msaa_target;
            RefCntAutoPtr<ITexture> staging;
            bool                    depth_ok = false;
            auto                    depth = create_depth_target(device, 1, depth_ok);
            if (!depth_ok ||
                !create_color_targets(device, TEX_FORMAT_RGBA8_UNORM, 1, target, msaa_target, staging))
            {
                std::printf("[probe] P2-base SKIPPED（1× 颜色/深度靶创建失败）\n");
            }
            else
            {
                auto pso_near = create_pso(device, "msaa probe P2 base near", k_p2_near_vs, k_p2_ps,
                                           TEX_FORMAT_RGBA8_UNORM, TEX_FORMAT_D32_FLOAT, 1,
                                           combined_samplers);
                auto pso_far = create_pso(device, "msaa probe P2 base far", k_p2_far_vs, k_p2_ps,
                                          TEX_FORMAT_RGBA8_UNORM, TEX_FORMAT_D32_FLOAT, 1,
                                          combined_samplers);
                if (!pso_near || !pso_far)
                {
                    std::printf("[probe] P2-base SKIPPED（PSO 创建失败）\n");
                }
                else
                {
                    auto* dsv = depth->GetDefaultView(TEXTURE_VIEW_DEPTH_STENCIL);
                    auto* rtv = target->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
                    const Pixels px = render_and_readback(context, pso_near, pso_far, rtv, dsv, target,
                                                          nullptr, staging, 3, true);
                    if (!px.ok)
                    {
                        std::printf("[probe] P2-base FAIL: %s\n", px.note.c_str());
                    }
                    else
                    {
                        const P2Result r = analyze_p2(px);
                        p2_base_ok = r.occlusion_ok;
                        std::printf("[probe] P2-base red=%u blue=%u other=%u occlusion=%s\n", r.red,
                                    r.blue, r.other, r.occlusion_ok ? "ok" : "FAIL");
                    }
                }
            }
            measured.push_back({"P2-base-occlusion", p2_base_ok});
        }

        // ---- MSAA：多采样深度靶 + DSV ----
        if (sample_count <= 1)
        {
            std::printf("[probe] P2 SKIPPED（--msaa 1 无多重采样）\n");
        }
        else
        {
            RefCntAutoPtr<ITexture> target;
            RefCntAutoPtr<ITexture> msaa_target;
            RefCntAutoPtr<ITexture> staging;
            bool                    depth_ok = false;
            auto                    depth = create_depth_target(device, sample_count, depth_ok);
            p2_create_ok = depth_ok;
            if (!depth_ok)
            {
                std::printf("[probe] P2 FAIL: %u× D32_FLOAT 深度靶创建失败\n", sample_count);
            }
            else if (!create_color_targets(device, TEX_FORMAT_RGBA8_UNORM, sample_count, target,
                                           msaa_target, staging))
            {
                std::printf("[probe] P2 FAIL: %u× 颜色靶创建失败\n", sample_count);
            }
            else
            {
                auto pso_near = create_pso(device, "msaa probe P2 near", k_p2_near_vs, k_p2_ps,
                                           TEX_FORMAT_RGBA8_UNORM, TEX_FORMAT_D32_FLOAT, sample_count,
                                           combined_samplers);
                auto pso_far = create_pso(device, "msaa probe P2 far", k_p2_far_vs, k_p2_ps,
                                          TEX_FORMAT_RGBA8_UNORM, TEX_FORMAT_D32_FLOAT, sample_count,
                                          combined_samplers);
                if (!pso_near || !pso_far)
                {
                    std::printf("[probe] P2 FAIL: PSO 创建失败（SampleCount=%u + DSVFormat=D32）\n",
                                sample_count);
                }
                else
                {
                    auto* dsv = depth->GetDefaultView(TEXTURE_VIEW_DEPTH_STENCIL);
                    auto* rtv = (msaa_target ? msaa_target : target)->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
                    const Pixels px = render_and_readback(context, pso_near, pso_far, rtv, dsv, target,
                                                          msaa_target, staging, 3, true);
                    if (!px.ok)
                    {
                        std::printf("[probe] P2 FAIL: %s\n", px.note.c_str());
                    }
                    else
                    {
                        const P2Result r = analyze_p2(px);
                        p2_occlusion_ok = r.occlusion_ok;
                        std::printf("[probe] P2 red=%u blue=%u other=%u occlusion=%s\n", r.red, r.blue,
                                    r.other, r.occlusion_ok ? "ok" : "FAIL");
                    }
                }
            }
            measured.push_back({"P2-msaa-depth-create", p2_create_ok});
            measured.push_back({"P2-msaa-depth-occlusion", p2_occlusion_ok});
        }
    }

    //==========================================================================
    // P4：读回口径 —— `1×` 直渲 vs `N×` resolve 后读回，非边缘区域必须逐位一致
    //==========================================================================
    // 生产的 `render_to_image` 是"单采样靶 → CopyTexture → staging → Map"；上 MSAA 后必须变成
    // "多采样靶 → resolve 到单采样靶 → CopyTexture → …"。本档回答：这一改动会不会**改变非边缘像素**
    // （会 ⇒ 既有对拍基线全要重建）。
    bool p4_interior_identical = false;
    bool p4_edge_only = false;
    if (sample_count <= 1)
    {
        std::printf("[probe] P4 SKIPPED（--msaa 1 无多重采样）\n");
    }
    else
    {
        const bool combined_samplers = (backend == Backend::OpenGL);
        RefCntAutoPtr<ITexture> target;
        RefCntAutoPtr<ITexture> msaa_target;
        RefCntAutoPtr<ITexture> staging;
        if (!create_color_targets(device, TEX_FORMAT_RGBA8_UNORM_SRGB, sample_count, target, msaa_target,
                                  staging))
        {
            std::printf("[probe] P4 FAIL: 颜色靶创建失败\n");
        }
        else
        {
            auto pso1x = create_pso(device, "msaa probe P4 1x", k_p1_vs, k_p1_ps,
                                    TEX_FORMAT_RGBA8_UNORM_SRGB, TEX_FORMAT_UNKNOWN, 1, combined_samplers);
            auto psoNx = create_pso(device, "msaa probe P4 Nx", k_p1_vs, k_p1_ps,
                                    TEX_FORMAT_RGBA8_UNORM_SRGB, TEX_FORMAT_UNKNOWN, sample_count,
                                    combined_samplers);
            if (!pso1x || !psoNx)
            {
                std::printf("[probe] P4 FAIL: PSO 创建失败（1× 与 %u× 都需可建）\n", sample_count);
            }
            else
            {
                // A：1× **直接**渲到单采样靶（= 今天的 render_to_image 口径）
                const Pixels pa =
                    render_and_readback(context, pso1x, nullptr,
                                        target->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET), nullptr, target,
                                        nullptr, staging, 3, false);
                // B：N× 渲到多采样靶 → resolve 到同一单采样靶 → 读回（= 上 MSAA 后的口径）
                const Pixels pb = render_and_readback(
                    context, psoNx, nullptr, msaa_target->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET),
                    nullptr, target, msaa_target, staging, 3, false);
                if (!pa.ok || !pb.ok)
                {
                    std::printf("[probe] P4 FAIL: 读回失败（A=%s B=%s）\n", pa.ok ? "ok" : "fail",
                                pb.ok ? "ok" : "fail");
                }
                else
                {
                    const P4Result r4 = analyze_p4(pa, pb, k_width, k_height);
                    const double ratio =
                        (r4.total != 0) ? static_cast<double>(r4.diff) / static_cast<double>(r4.total) : 0.0;
                    p4_interior_identical = r4.sizes_ok && (r4.out_of_band == 0);
                    p4_edge_only = r4.sizes_ok && (ratio <= 0.02);
                    std::printf("[probe] P4 diff=%u/%u (%.2f%%) out_of_band=%u worst_band=%.2fpx\n", r4.diff,
                                r4.total, ratio * 100.0, r4.out_of_band, r4.worst_band_px);
                }
            }
        }
        measured.push_back({"P4-interior-identical", p4_interior_identical});
        measured.push_back({"P4-edge-only", p4_edge_only});
    }

    //==========================================================================
    // 判据汇总
    //==========================================================================
    std::printf("[probe] ===== 事实表 =====\n");
    std::printf("[probe] backend=%-5s msaa=%u\n", backend_name(backend), sample_count);
    if (p1_ran)
    {
        std::printf("[probe] P1 sRGB-resolve-space=%s\n", p1_verdict.c_str());
    }
    std::printf("[probe] P2 msaa-depth-create=%s msaa-depth-occlusion=%s base=%s\n",
                p2_create_ok ? "ok" : "fail", p2_occlusion_ok ? "ok" : "fail",
                p2_base_ok ? "ok" : "fail");
    if (sample_count > 1)
    {
        std::printf("[probe] P4 interior-identical=%s edge-only=%s\n",
                    p4_interior_identical ? "ok" : "fail", p4_edge_only ? "ok" : "fail");
    }
    for (const auto& kv : measured)
    {
        std::printf("[probe]   %-28s = %s\n", kv.first.c_str(), kv.second ? "ok" : "fail");
    }

    int exit_code = 0;
    // 自判：P1 必须出现中间值且判定不"含糊"；P2 基线必须通过（守探针自身）。
    if (p1_ran && (p1_verdict != "linear" && p1_verdict != "encoded"))
    {
        std::printf("[probe] 自判 FAIL: P1 判定含糊（%s）\n", p1_verdict.c_str());
        exit_code = 1;
    }
    if (sample_count > 1 && p1_ran)
    {
        for (const auto& kv : measured)
        {
            if (kv.first == "P1-intermediate-pixels" && !kv.second)
            {
                std::printf("[probe] 自判 FAIL: P1 未出现中间值 —— MSAA 的 resolve 未按预期发生\n");
                exit_code = 1;
            }
        }
    }
    if (!p2_base_ok)
    {
        std::printf("[probe] 自判 FAIL: P2 基线（1×）深度遮挡错 ⇒ 探针自身有问题，MSAA 结论不可信\n");
        exit_code = 1;
    }
    if (sample_count > 1 && !p4_interior_identical)
    {
        std::printf("[probe] 自判 FAIL: P4 非边缘像素与 1× 不一致 —— resolve 改变了内部像素，"
                    "既有对拍基线需重建\n");
        exit_code = 1;
    }
    if (sample_count > 1 && !p4_edge_only)
    {
        std::printf("[probe] 自判 FAIL: P4 差异占比 > 2%%（差异不只在几何边缘）\n");
        exit_code = 1;
    }

    if (!expect.empty())
    {
        const int mismatches = check_expect(expect, measured);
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
