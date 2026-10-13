// ---------------------------------------------------------------------------
// `ddx / ddy` 导数约定 + derivative-TBN 前置探针
//
// 为什么存在（`docs/planning/normal_ao.md` §3 把这条列为步 2「动手前必做」）：
//   步 2「法线贴图（`B` 路线）」要在 PS 里**用屏幕导数**推出 TBN 基向量，而四后端的着色器
//   转译路径互不相同：D3D11 走 FXC、D3D12 走 DXC（直接吃 HLSL），VK 走 glslang
//   （HLSL→SPIR-V），**GL 走 glslang → SPIRV-Cross（HLSL→SPIR-V→GLSL）**，`ddy` 变成 `dFdy`。
//   偏偏**窗口 y 方向三家不同**：D3D 与 VK 的窗口坐标 y **向下**，GL 的 y **向上**
//   ⇒ 若转译没做符号补偿，GL 的 `ddy` 整体取反，推出的 T / B 两个基向量**同时**反向
//   ⇒ 切线空间扰动在 GL 上镜像（"绿通道反了"），且跨端对拍必红。
//   这是**只能实测、不能推断**的事实（DG 的 GL 后端还额外做 D3D 风格的 y 翻转模拟，
//   与转译器版本共同决定结果）—— 实测到手就固化成断言：DG 一升级、转译器一换就报警。
//
// 与 `dg_array_probe` / `ibl_probe` / `gl_minimal` 同分类：**直链 DG 四后端、不经 asg 封装**
// （问的是 DG / 图形 API 的约定，不是 asg 的行为，故必须绕开 asg 以免把 asg 的实现选择卷进结论）。
//
// 探针做法（**解析参考 + 像素级断言**，不是"没崩就算过"）：
//   全屏三角形（`SV_VertexID`）＋三项**屏幕仿射**的顶点属性（`uv` / `world` / `nrm`）
//   ⇒ 导数在解析上有闭式解。CPU 侧用**同一组公式**（只把导数输入换成解析值）算出参考值，
//   于是"公式对不对"被消掉，**只剩导数符号/数值这一个变量**。
//   5 个 mode 各渲一遍到 `RGBA32_FLOAT` 离屏靶（浮点靶 ⇒ 不引入 8 bit 量化误差），
//   各回读 3 个内部像素：
//     P0-ddx-world   `float4(ddx(world), 0)`
//     P1-ddy-world   `float4(ddy(world), 0)`
//     P2-duv         `float4(ddx(uv), ddy(uv))`
//     P3-tangent     `float4(normalize(T), dot(cross(T,B), N))`
//     P4-bitangent   `float4(normalize(B), dot(T,B))`
//   五项输出**与像素位置无关**（仿射 ⇒ 处处恒定）⇒ 与"GL 回读行序上下颠倒"天然解耦。
//   `--msaa 4` 时同一组 mode 再在 4× MSAA 靶上跑一遍并 resolve，逐值比对 ⇒ 回答
//   §3 里的"GL 端 multi-sample / 非 multi-sample 是否一致"。
//
// 判据键（供 `--expect` 钉死，也是要写进文档的**事实表**）：
//   P0-ddx-world        `ddx(world)` 与解析值一致（**与 y 约定无关**；失败 = 探针自身故障）
//   P1-duvdx            `ddx(uv)`   与解析值一致（同上）
//   P2-tbn-orthonormal  `|T|≈|B|≈1`、`T·B≈0`、`|手性|≈1`（**与 y 约定无关**）
//   P3-ydown            `ddy` / `duv` / `T` / `B` **同时**符合「y 向下」（D3D / VK 约定）
//   P4-yup              同上，但符合「y 向上」（GL 窗口约定）
//     ⚠️ P3 / P4 **必须恰好一个**成立：两个都不成立 = 导数不可信；两个都成立 = 探针自身有 bug。
//   P5-msaa4-identical  （仅 `--msaa N`）MSAA 的 5 个 mode 结果与非 MSAA **逐值一致**
//
// 用法：
//   ddx_probe -m d3d11|d3d12|gl|vk [--msaa 4] [--expect P0-ddx-world=ok,P3-ydown=ok,...]
//
// 退出码：0 = 自判通过且 `--expect` 全符；1 = 自判失败（P0/P1/P2 不过，或 y 约定二者皆非）；
//         2 = `--expect` 与实测不符。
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
// 尺寸、仿射系数、容差
//--------------------------------------------------------------------------
constexpr Uint32 k_width  = 128;
constexpr Uint32 k_height = 64;

constexpr Uint32 k_mode_count = 5;

// mode 序号（与 k_ps_body 一一对应）
enum Mode : Uint32
{
    ModeDdxWorld  = 0,
    ModeDdyWorld  = 1,
    ModeDuv       = 2,
    ModeTangent   = 3,
    ModeBitangent = 4,
};

const char* const k_mode_tag[k_mode_count] = {
    "P0-ddx-world",
    "P1-ddy-world",
    "P2-duv",
    "P3-tangent",
    "P4-bitangent",
};

// 顶点属性 `world` 的仿射系数（**改这里必须同步改 k_ps_head 注释与 k_vs_source**）：
//   world = ( kx*uv.x, ky*uv.y, 1 + kzx*uv.x + kzy*uv.y )
constexpr float k_kx  = 3.0f;
constexpr float k_ky  = 2.0f;
constexpr float k_kzx = 0.5f;
constexpr float k_kzy = 0.25f;

// 顶点属性 `nrm`（全屏常数）：取 (0,0,-1)。与 dp1 / dp2 不平行 ⇒ TBN 非退化。
constexpr float k_nx = 0.0f;
constexpr float k_ny = 0.0f;
constexpr float k_nz = -1.0f;

// 导数幅值量级 ~2e-2 ⇒ 1e-4 约为 0.5% 相对容差（远小于"符号翻转"造成的 2 倍幅值误差）
constexpr float k_tol_deriv = 1.0e-4f;
// 单位向量 / 正交性
constexpr float k_tol_unit = 1.0e-3f;
// MSAA 与非 MSAA 的逐值差（按"应当一模一样"要求）
constexpr float k_tol_msaa = 1.0e-6f;

// 3 个内部取样点：NDC 均为 (0,0)±0.5 且 (ndc.x + ndc.y) == 0 ⇒ 距三角形斜边 x+y=2 有 ~90 px
constexpr Uint32 k_sample_x[3] = {32, 64, 96};
constexpr Uint32 k_sample_y[3] = {16, 32, 48};
constexpr Uint32 k_sample_count = 3;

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

//--------------------------------------------------------------------------
// 极小向量工具 + CPU 侧解析参考
//--------------------------------------------------------------------------
struct F2
{
    float x = 0.0f;
    float y = 0.0f;
};

struct F3
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct F4
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;
};

F3 cross_f3(F3 a, F3 b)
{
    return F3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float dot_f3(F3 a, F3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

F3 add_f3(F3 a, F3 b)
{
    return F3{a.x + b.x, a.y + b.y, a.z + b.z};
}

F3 scale_f3(F3 a, float s)
{
    return F3{a.x * s, a.y * s, a.z * s};
}

F3 normalize_f3(F3 v)
{
    const float len = std::sqrt(dot_f3(v, v));
    return (len > 0.0f) ? scale_f3(v, 1.0f / len) : F3{};
}

float abs_f(float v)
{
    return (v < 0.0f) ? -v : v;
}

float max_abs_diff(F2 a, F2 b)
{
    return std::fmax(abs_f(a.x - b.x), abs_f(a.y - b.y));
}

float max_abs_diff(F3 a, F3 b)
{
    return std::fmax(std::fmax(abs_f(a.x - b.x), abs_f(a.y - b.y)), abs_f(a.z - b.z));
}

float max_abs_diff(F4 a, F4 b)
{
    return std::fmax(std::fmax(abs_f(a.x - b.x), abs_f(a.y - b.y)),
                     std::fmax(abs_f(a.z - b.z), abs_f(a.w - b.w)));
}

// 屏幕导数的解析值。
//   y_down = true  ⇒ D3D / VK 约定（`ddy` 沿屏幕 y **向下**）
//   y_down = false ⇒ GL 窗口约定（沿窗口 y 向上，即 `dFdy`）
// 二者的表达式只差一个整体符号 —— 这正是探针要分辨的那一个变量。
struct Reference
{
    F2    duvdx;
    F2    duvdy;
    F3    dpdx;
    F3    dpdy;
    F3    t;
    F3    b;
    float hand = 0.0f;
};

Reference make_reference(bool y_down)
{
    // uv 与像素的关系（由 VS 的仿射插值决定）：uv.x = px / W；uv.y = 1 - py / H（y 向下）
    // ⇒ d(uv.y)/d(屏幕 y) = -1/H（y 向下）/ +1/H（y 向上）
    const float sy = y_down ? -1.0f : 1.0f;
    const float iw = 1.0f / static_cast<float>(k_width);
    const float ih = 1.0f / static_cast<float>(k_height);

    Reference r;
    r.duvdx = F2{iw, 0.0f};
    r.duvdy = F2{0.0f, sy * ih};

    // world 是 uv 的仿射函数 ⇒ 链式法则直接得导数（与 shader 里 k_kx/k_ky/k_kzx/k_kzy 同步）
    r.dpdx = F3{k_kx * r.duvdx.x, k_ky * r.duvdx.y, k_kzx * r.duvdx.x + k_kzy * r.duvdx.y};
    r.dpdy = F3{k_kx * r.duvdy.x, k_ky * r.duvdy.y, k_kzx * r.duvdy.x + k_kzy * r.duvdy.y};

    // 与 derive_tbn 同形的 Schüler 形态
    const F3 n        = F3{k_nx, k_ny, k_nz};
    const F3 dp2_perp = cross_f3(r.dpdy, n);
    const F3 dp1_perp = cross_f3(n, r.dpdx);

    const F3 t_raw = add_f3(scale_f3(dp2_perp, r.duvdx.x), scale_f3(dp1_perp, r.duvdy.x));
    const F3 b_raw = add_f3(scale_f3(dp2_perp, r.duvdx.y), scale_f3(dp1_perp, r.duvdy.y));

    r.t    = normalize_f3(t_raw);
    r.b    = normalize_f3(b_raw);
    r.hand = dot_f3(cross_f3(r.t, r.b), n);
    return r;
}

//--------------------------------------------------------------------------
// 着色器源码
//--------------------------------------------------------------------------

// VS：全屏三角形 + 三项屏幕仿射属性（对照 dg_array_probe 的同一 `SV_VertexID` 用法）
const char* const k_vs_source = R"(
struct VSInput
{
    uint vid : SV_VertexID;
};

struct VSOutput
{
    float4 pos   : SV_Position;
    float2 uv    : TEXCOORD0;
    float3 world : TEXCOORD1;
    float3 nrm   : TEXCOORD2;
};

void main(in VSInput vin, out VSOutput vout)
{
    // 全屏三角形：(-1,-1) / (3,-1) / (-1,3)，覆盖整个视口
    const float2 p = float2((vin.vid << 1) & 2, vin.vid & 2);
    vout.uv    = p;
    vout.pos   = float4(p * 2.0 - 1.0, 0.0, 1.0);
    // world / nrm 都必须是屏幕仿射（world 的系数与 CPU 侧 k_kx/k_ky/k_kzx/k_kzy 同步）
    vout.world = float3(vout.uv.x * 3.0, vout.uv.y * 2.0, 1.0 + vout.uv.x * 0.5 + vout.uv.y * 0.25);
    vout.nrm   = float3(0.0, 0.0, -1.0);
}
)";

// PS 公共头：PSInput + derive_tbn（步 2 将采用的形态；放这里保证 P3/P4 与 P0/P1 用同一套导数）
const char* const k_ps_head = R"(
struct PSInput
{
    float4 pos   : SV_Position;
    float2 uv    : TEXCOORD0;
    float3 world : TEXCOORD1;
    float3 nrm   : TEXCOORD2;
};

struct PSOutput
{
    float4 color : SV_Target;
};

// Christian Schüler 的"无预计算切线"TBN：位姿与 uv 的屏幕导数 ⇒ 切 / 副切
struct Tbn
{
    float3 t;
    float3 b;
    float hand;
};

Tbn derive_tbn(in PSInput i)
{
    const float3 N    = normalize(i.nrm);
    const float3 dp1  = ddx(i.world);
    const float3 dp2  = ddy(i.world);
    const float2 duv1 = ddx(i.uv);
    const float2 duv2 = ddy(i.uv);

    const float3 dp2_perp = cross(dp2, N);
    const float3 dp1_perp = cross(N, dp1);

    Tbn o;
    o.t    = normalize(dp2_perp * duv1.x + dp1_perp * duv2.x);
    o.b    = normalize(dp2_perp * duv1.y + dp1_perp * duv2.y);
    o.hand = dot(cross(o.t, o.b), N);
    return o;
}
)";

// 5 个 mode 的 body（与 k_mode_tag 一一对应）
const char* const k_ps_body[k_mode_count] = {
    // P0：ddx(world)
    R"(
void main(in PSInput i, out PSOutput o)
{
    o.color = float4(ddx(i.world), 0.0);
}
)",
    // P1：ddy(world)
    R"(
void main(in PSInput i, out PSOutput o)
{
    o.color = float4(ddy(i.world), 0.0);
}
)",
    // P2：ddx(uv) 与 ddy(uv)
    R"(
void main(in PSInput i, out PSOutput o)
{
    o.color = float4(ddx(i.uv), ddy(i.uv));
}
)",
    // P3：单位切向量 + 手性
    R"(
void main(in PSInput i, out PSOutput o)
{
    const Tbn tbn = derive_tbn(i);
    o.color = float4(tbn.t, tbn.hand);
}
)",
    // P4：单位副切向量 + T·B（正交性）
    R"(
void main(in PSInput i, out PSOutput o)
{
    const Tbn tbn = derive_tbn(i);
    o.color = float4(tbn.b, dot(tbn.t, tbn.b));
}
)",
};

//--------------------------------------------------------------------------
// 设备创建（建立参数逐项照抄 src/backend/render_engine.cpp，与 dg_array_probe 同源）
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
// PSO：一个 mode 一个（无资源、无顶点缓冲 ⇒ 不需要 SRB）
//--------------------------------------------------------------------------
RefCntAutoPtr<IPipelineState> create_mode_pso(IRenderDevice* device, Uint32 mode, Uint32 sample_count,
                                              bool combined_samplers)
{
    const std::string ps_source = std::string(k_ps_head) + k_ps_body[mode];

    ShaderCreateInfo shader_ci;
    shader_ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    shader_ci.EntryPoint = "main";
    // ⚠️ GL 后端**无条件要求**该标志（`BuildGLSLSourceString: Combined texture samplers are required
    //    to convert HLSL source to GLSL`）—— 即使本探针一个纹理都没有，漏了它连 VS 都建不出来。
    shader_ci.Desc.UseCombinedTextureSamplers = combined_samplers;

    RefCntAutoPtr<IShader> vs;
    RefCntAutoPtr<IShader> ps;

    shader_ci.Desc.ShaderType = SHADER_TYPE_VERTEX;
    shader_ci.Desc.Name = "ddx probe VS";
    shader_ci.Source = k_vs_source;
    device->CreateShader(shader_ci, &vs);

    shader_ci.Desc.ShaderType = SHADER_TYPE_PIXEL;
    shader_ci.Desc.Name = "ddx probe PS";
    shader_ci.Source = ps_source.c_str();
    device->CreateShader(shader_ci, &ps);

    if (!vs || !ps)
    {
        return {};
    }

    GraphicsPipelineStateCreateInfo pso_ci;
    pso_ci.PSODesc.Name = k_mode_tag[mode];
    pso_ci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    pso_ci.GraphicsPipeline.NumRenderTargets = 1;
    pso_ci.GraphicsPipeline.RTVFormats[0] = TEX_FORMAT_RGBA32_FLOAT;
    pso_ci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    // 不剔除（全屏三角形的绕序按 D3D 约定，GL 侧可能相反 ⇒ 开剔除会整片丢失）
    pso_ci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    pso_ci.GraphicsPipeline.SmplDesc.Count = static_cast<Uint8>(sample_count);
    pso_ci.pVS = vs;
    pso_ci.pPS = ps;

    RefCntAutoPtr<IPipelineState> pso;
    device->CreateGraphicsPipelineState(pso_ci, &pso);
    return pso;
}

//--------------------------------------------------------------------------
// 渲染 + 回读
//--------------------------------------------------------------------------
struct RenderOutcome
{
    bool ok = false;
    F4   value[k_sample_count];
    std::string note;
};

RenderOutcome render_mode(IRenderDevice* device, IDeviceContext* context, IPipelineState* pso,
                          ITexture* render_target, ITexture* msaa_target, ITexture* staging,
                          ITextureView* rtv)
{
    (void)device;
    RenderOutcome outcome;

    ITextureView* rtvs[1] = {rtv};
    context->SetRenderTargets(1, rtvs, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    context->SetPipelineState(pso);

    DrawAttribs draw;
    draw.NumVertices = 3;
    context->Draw(draw);

    // MSAA 靶先 resolve 到非 MSAA 靶，再统一走"拷到 staging → Map"（探针不追求性能）
    ITexture* color_source = render_target;
    if (msaa_target != nullptr)
    {
        ResolveTextureSubresourceAttribs attribs;
        attribs.SrcTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
        attribs.DstTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
        context->ResolveTextureSubresource(msaa_target, render_target, attribs);
    }

    CopyTextureAttribs copy(color_source, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, staging,
                            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    context->CopyTexture(copy);
    context->WaitForIdle();

    {
        // 注意：MapHelper 只覆盖 buffer；纹理子资源必须走 MapTextureSubresource（见 DeviceContext.h）。
        MappedTextureSubresource mapped;
        context->MapTextureSubresource(staging, 0, 0, MAP_READ, MAP_FLAG_NONE, nullptr, mapped);
        if (mapped.pData == nullptr)
        {
            outcome.note = "map staging failed";
            return outcome;
        }

        const auto* row = static_cast<const float*>(mapped.pData);
        const size_t stride_floats = static_cast<size_t>(mapped.Stride / 4);
        for (Uint32 i = 0; i < k_sample_count; ++i)
        {
            const size_t index = static_cast<size_t>(k_sample_y[i]) * stride_floats + k_sample_x[i] * 4;
            outcome.value[i] = F4{row[index + 0], row[index + 1], row[index + 2], row[index + 3]};
            if (!std::isfinite(outcome.value[i].x) || !std::isfinite(outcome.value[i].y) ||
                !std::isfinite(outcome.value[i].z) || !std::isfinite(outcome.value[i].w))
            {
                outcome.note = "non-finite value";
                context->UnmapTextureSubresource(staging, 0, 0);
                return outcome;
            }
        }
        context->UnmapTextureSubresource(staging, 0, 0);
    }

    outcome.ok = true;
    return outcome;
}

//--------------------------------------------------------------------------
// 参数
//--------------------------------------------------------------------------
bool parse_args(int argc, char* argv[], Backend& backend, Uint32& msaa_sample_count, std::string& expect)
{
    backend = Backend::Vulkan;
    msaa_sample_count = 1;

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
            else if (std::strcmp(value, "gl") == 0)
            {
                backend = Backend::OpenGL;
            }
            else if (std::strcmp(value, "vk") == 0)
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
            msaa_sample_count = static_cast<Uint32>(std::atoi(argv[++i]));
        }
        else if (std::strcmp(argv[i], "--expect") == 0 && i + 1 < argc)
        {
            expect = argv[++i];
        }
    }
    return true;
}

int check_expect(const std::string& spec, const std::vector<std::pair<std::string, bool>>& measured)
{
    int mismatches = 0;
    size_t pos = 0;
    while (pos <= spec.size())
    {
        const size_t comma = spec.find(',', pos);
        const std::string item = spec.substr(pos, comma == std::string::npos ? std::string::npos
                                                                           : comma - pos);
        pos = (comma == std::string::npos) ? spec.size() + 1 : comma + 1;
        if (item.empty())
        {
            continue;
        }
        const size_t eq = item.find('=');
        if (eq == std::string::npos)
        {
            std::printf("[probe] bad --expect item '%s' (want KEY=ok|fail)\n", item.c_str());
            ++mismatches;
            continue;
        }
        const std::string key = item.substr(0, eq);
        const bool want_ok = item.substr(eq + 1) == "ok";
        bool found = false;
        for (const auto& m : measured)
        {
            if (m.first == key)
            {
                found = true;
                if (m.second != want_ok)
                {
                    std::printf("[probe] ASSERT FAIL %s: measured=%s expected=%s\n", key.c_str(),
                                m.second ? "ok" : "fail", want_ok ? "ok" : "fail");
                    ++mismatches;
                }
                break;
            }
        }
        if (!found)
        {
            std::printf("[probe] ASSERT FAIL %s: no such key\n", key.c_str());
            ++mismatches;
        }
    }
    return mismatches;
}

} // namespace

int main(int argc, char* argv[])
{
    // 探针要在崩溃时也能看到进度：stdout 走管道时全缓冲，崩了会整段丢；这里改为无缓冲。
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("[probe] start\n");

    Backend backend = Backend::Vulkan;
    Uint32 msaa_sample_count = 1;
    std::string expect;
    if (!parse_args(argc, argv, backend, msaa_sample_count, expect))
    {
        return 1;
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
                                  "DG ddx Probe", nullptr, nullptr);
        if (window == nullptr)
        {
            std::printf("[probe] glfwCreateWindow failed\n");
            glfwTerminate();
            return 1;
        }
    }

    RefCntAutoPtr<IRenderDevice> device;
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

    const auto& caps = device->GetDeviceInfo();
    std::printf("[probe] backend=%s msaa_requested=%u\n", backend_name(backend), msaa_sample_count);
    // DG 自述的 NDC 约定：`NDC.YtoVScale` = 把 NDC 的 y 变成纹理 V 的缩放系数。
    // 负值 ⇒ 该后端把 NDC y 往下映射（D3D / VK 风格），正值 ⇒ 往上（GL 风格）。
    // 它是**旁证**：与下面实测的导数符号互相印证 —— 两者不一致本身就是发现
    // （说明该后端的"NDC / 栅格 y 约定"与"导数 y 约定"被分开处理了）。
    std::printf("[probe] caps NDC.MinZ=%.3f NDC.YtoVScale=%.3f\n", static_cast<double>(caps.NDC.MinZ),
                static_cast<double>(caps.NDC.YtoVScale));

    //--------------------------------------------------------------------------
    // 离屏靶：非 MSAA 颜色靶（RGBA32_FLOAT）+ 可选 MSAA 靶 + staging 回读靶
    //--------------------------------------------------------------------------
    TextureDesc rt_desc;
    rt_desc.Name = "ddx probe target";
    rt_desc.Type = RESOURCE_DIM_TEX_2D;
    rt_desc.Width = k_width;
    rt_desc.Height = k_height;
    rt_desc.Format = TEX_FORMAT_RGBA32_FLOAT; // 浮点靶：不让 8 bit 量化混进导数判定
    rt_desc.BindFlags = BIND_RENDER_TARGET;
    rt_desc.Usage = USAGE_DEFAULT;

    RefCntAutoPtr<ITexture> target;
    device->CreateTexture(rt_desc, nullptr, &target);
    if (!target)
    {
        std::printf("[probe] CreateTexture(target) failed\n");
        return 1;
    }
    auto* target_rtv = target->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);

    RefCntAutoPtr<ITexture> msaa_target;
    auto* msaa_rtv = target_rtv;
    bool msaa_available = false;
    if (msaa_sample_count > 1)
    {
        // 不预查能力位（DG master 的 `RenderDeviceInfo` 不再携带纹理能力表）——
        // **直接尝试创建**，创建结果就是最权威的能力答案（失败会打印并让 P5 判 fail，不静默跳过）。
        TextureDesc msaa_desc = rt_desc;
        msaa_desc.Name = "ddx probe msaa target";
        msaa_desc.SampleCount = msaa_sample_count;
        msaa_desc.BindFlags = BIND_RENDER_TARGET;
        device->CreateTexture(msaa_desc, nullptr, &msaa_target);
        if (msaa_target)
        {
            msaa_rtv = msaa_target->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
            msaa_available = true;
        }
        else
        {
            std::printf("[probe] CreateTexture(msaa %u, %s) failed —— 该后端不支持该采样数的 2D MSAA 靶\n",
                        msaa_sample_count, "RGBA32_FLOAT");
        }
    }

    TextureDesc st_desc = rt_desc;
    st_desc.Name = "ddx probe staging";
    st_desc.BindFlags = BIND_NONE;
    st_desc.Usage = USAGE_STAGING;
    st_desc.CPUAccessFlags = CPU_ACCESS_READ;
    RefCntAutoPtr<ITexture> staging;
    device->CreateTexture(st_desc, nullptr, &staging);
    if (!staging)
    {
        std::printf("[probe] CreateTexture(staging) failed\n");
        return 1;
    }

    //--------------------------------------------------------------------------
    // 跑 5 个 mode（非 MSAA）+ 可选 MSAA 对照
    //--------------------------------------------------------------------------
    const bool combined_samplers = (backend == Backend::OpenGL);

    std::vector<RefCntAutoPtr<IPipelineState>> psos(k_mode_count);
    for (Uint32 mode = 0; mode < k_mode_count; ++mode)
    {
        psos[mode] = create_mode_pso(device, mode, 1, combined_samplers);
        if (!psos[mode])
        {
            std::printf("[probe] PSO creation failed for %s\n", k_mode_tag[mode]);
            if (window)
            {
                glfwDestroyWindow(window);
                glfwTerminate();
            }
            return 1;
        }
    }

    std::vector<RefCntAutoPtr<IPipelineState>> msaa_psos(k_mode_count);
    if (msaa_available)
    {
        for (Uint32 mode = 0; mode < k_mode_count; ++mode)
        {
            msaa_psos[mode] = create_mode_pso(device, mode, msaa_sample_count, combined_samplers);
        }
    }

    F4 baseline[k_mode_count][k_sample_count];
    bool ran[k_mode_count] = {};
    std::string render_note;
    for (Uint32 mode = 0; mode < k_mode_count; ++mode)
    {
        const RenderOutcome outcome =
            render_mode(device, context, psos[mode], target, nullptr, staging, target_rtv);
        if (!outcome.ok)
        {
            render_note = outcome.note;
            break;
        }
        ran[mode] = true;
        for (Uint32 i = 0; i < k_sample_count; ++i)
        {
            baseline[mode][i] = outcome.value[i];
        }
    }

    if (render_note.empty())
    {
        for (Uint32 mode = 0; mode < k_mode_count; ++mode)
        {
            std::printf("[probe] %-14s = (%.9f, %.9f, %.9f, %.9f)\n", k_mode_tag[mode],
                        static_cast<double>(baseline[mode][0].x), static_cast<double>(baseline[mode][0].y),
                        static_cast<double>(baseline[mode][0].z), static_cast<double>(baseline[mode][0].w));
        }
    }
    else
    {
        std::printf("[probe] render failed: %s\n", render_note.c_str());
    }

    //--------------------------------------------------------------------------
    // 判定
    //--------------------------------------------------------------------------
    const Reference ref_down = make_reference(true);
    const Reference ref_up = make_reference(false);

    auto check_baseline_uniform = [&](Uint32 mode) {
        // 解析上处处恒定 ⇒ 3 个取样点必须一致（抓"某处走了怪异路径"的脏情况）
        float worst = 0.0f;
        for (Uint32 i = 1; i < k_sample_count; ++i)
        {
            worst = std::fmax(worst, max_abs_diff(baseline[mode][0], baseline[mode][i]));
        }
        return worst;
    };

    const bool have_all = render_note.empty() && ran[0] && ran[1] && ran[2] && ran[3] && ran[4];

    bool p0 = false;
    bool p1 = false;
    bool p2 = false;
    bool p3 = false;
    bool p4 = false;
    float err[5] = {};
    if (have_all)
    {
        const F4 ddx_world = baseline[ModeDdxWorld][0];
        const F4 ddy_world = baseline[ModeDdyWorld][0];
        const F4 duv = baseline[ModeDuv][0];
        const F4 tangent = baseline[ModeTangent][0];
        const F4 bitangent = baseline[ModeBitangent][0];

        const F3 measured_ddx{ddx_world.x, ddx_world.y, ddx_world.z};
        const F3 measured_ddy{ddy_world.x, ddy_world.y, ddy_world.z};
        const F2 measured_duvdx{duv.x, duv.y};
        const F2 measured_duvdy{duv.z, duv.w};
        const F3 measured_t{tangent.x, tangent.y, tangent.z};
        const F3 measured_b{bitangent.x, bitangent.y, bitangent.z};
        const float measured_hand = tangent.w;
        const float measured_tb = bitangent.w;

        // P0 / P1：**与 y 约定无关**的绝对检查（导数确实在被计算且数值正确）
        err[0] = max_abs_diff(measured_ddx, ref_down.dpdx);
        err[1] = max_abs_diff(measured_duvdx, ref_down.duvdx);
        p0 = err[0] <= k_tol_deriv;
        p1 = err[1] <= k_tol_deriv;

        // P2：**与 y 约定无关**的结构检查（单位长、正交、手性幅值为 1）
        const float t_len = std::sqrt(dot_f3(measured_t, measured_t));
        const float b_len = std::sqrt(dot_f3(measured_b, measured_b));
        const float ortho = dot_f3(measured_t, measured_b);
        p2 = (std::fabs(t_len - 1.0f) <= k_tol_unit) && (std::fabs(b_len - 1.0f) <= k_tol_unit) &&
             (std::fabs(ortho) <= k_tol_unit) && (std::fabs(std::fabs(measured_hand) - 1.0f) <= k_tol_unit);

        // P3 / P4：分辨 y 约定（ddy / duvdy / T / B 四者必须**同时**成立）
        auto matches_convention = [&](const Reference& r) {
            return max_abs_diff(measured_ddy, r.dpdy) <= k_tol_deriv &&
                   max_abs_diff(measured_duvdy, r.duvdy) <= k_tol_deriv &&
                   max_abs_diff(measured_t, r.t) <= k_tol_unit &&
                   max_abs_diff(measured_b, r.b) <= k_tol_unit &&
                   std::fabs(measured_hand - r.hand) <= k_tol_unit &&
                   std::fabs(measured_tb) <= k_tol_unit;
        };
        p3 = matches_convention(ref_down);
        p4 = matches_convention(ref_up);

        std::printf("[probe] ref(y-down) ddy_world=(%.9f, %.9f, %.9f)  duvdy=(%.9f, %.9f)\n",
                    static_cast<double>(ref_down.dpdy.x), static_cast<double>(ref_down.dpdy.y),
                    static_cast<double>(ref_down.dpdy.z), static_cast<double>(ref_down.duvdy.x),
                    static_cast<double>(ref_down.duvdy.y));
        std::printf("[probe] ref(y-down) T=(%.6f, %.6f, %.6f) B=(%.6f, %.6f, %.6f) hand=%.6f\n",
                    static_cast<double>(ref_down.t.x), static_cast<double>(ref_down.t.y),
                    static_cast<double>(ref_down.t.z), static_cast<double>(ref_down.b.x),
                    static_cast<double>(ref_down.b.y), static_cast<double>(ref_down.b.z),
                    static_cast<double>(ref_down.hand));
        std::printf("[probe] err ddx_world=%.3e duvdx=%.3e\n", static_cast<double>(err[0]),
                    static_cast<double>(err[1]));
        for (Uint32 mode = 0; mode < k_mode_count; ++mode)
        {
            const float worst = check_baseline_uniform(mode);
            if (worst > k_tol_deriv)
            {
                std::printf("[probe] NOTE %s: 3 个取样点不一致（max=%.3e）\n", k_mode_tag[mode],
                            static_cast<double>(worst));
            }
        }
    }

    // P5：MSAA 与非 MSAA 逐值一致
    bool p5 = false;
    std::string p5_note;
    if (msaa_sample_count > 1)
    {
        if (!msaa_available)
        {
            p5_note = "MSAA 靶不可用（创建失败）";
        }
        else if (!have_all)
        {
            p5_note = "非 MSAA 基线未取到";
        }
        else
        {
            p5 = true;
            for (Uint32 mode = 0; mode < k_mode_count && p5; ++mode)
            {
                if (!msaa_psos[mode])
                {
                    p5 = false;
                    p5_note = "MSAA PSO 创建失败";
                    break;
                }
                const RenderOutcome outcome =
                    render_mode(device, context, msaa_psos[mode], target, msaa_target, staging, msaa_rtv);
                if (!outcome.ok)
                {
                    p5 = false;
                    p5_note = outcome.note;
                    break;
                }
                for (Uint32 i = 0; i < k_sample_count; ++i)
                {
                    const float diff = max_abs_diff(baseline[mode][i], outcome.value[i]);
                    if (diff > k_tol_msaa)
                    {
                        p5 = false;
                        p5_note = std::string("mode ") + k_mode_tag[mode] + " 逐值不同";
                        std::printf("[probe] %s msaa%u = (%.9f, %.9f, %.9f, %.9f) vs msaa1 (%.9f, %.9f, "
                                    "%.9f, %.9f) diff=%.3e\n",
                                    k_mode_tag[mode], msaa_sample_count,
                                    static_cast<double>(outcome.value[i].x),
                                    static_cast<double>(outcome.value[i].y),
                                    static_cast<double>(outcome.value[i].z),
                                    static_cast<double>(outcome.value[i].w),
                                    static_cast<double>(baseline[mode][i].x),
                                    static_cast<double>(baseline[mode][i].y),
                                    static_cast<double>(baseline[mode][i].z),
                                    static_cast<double>(baseline[mode][i].w), static_cast<double>(diff));
                        break;
                    }
                }
            }
        }
    }

    std::vector<std::pair<std::string, bool>> measured;
    measured.emplace_back("P0-ddx-world", p0);
    measured.emplace_back("P1-duvdx", p1);
    measured.emplace_back("P2-tbn-orthonormal", p2);
    measured.emplace_back("P3-ydown", p3);
    measured.emplace_back("P4-yup", p4);
    if (msaa_sample_count > 1)
    {
        measured.emplace_back("P5-msaa4-identical", p5);
    }

    int summary_ok = 0;
    for (const auto& m : measured)
    {
        std::printf("[probe] %-22s : %s\n", m.first.c_str(), m.second ? "ok" : "FAIL");
        if (m.second)
        {
            ++summary_ok;
        }
    }
    if (!p5_note.empty())
    {
        std::printf("[probe] P5 note: %s\n", p5_note.c_str());
    }
    std::printf("[probe] summary backend=%s ok=%d/%zu\n", backend_name(backend), summary_ok,
                measured.size());

    if (window)
    {
        glfwDestroyWindow(window);
        glfwTerminate();
    }

    // P0 / P1 / P2 是探针自身的健全性检查：它们失败则其余结果（尤其 P3/P4）不可信。
    if (!have_all || !p0 || !p1 || !p2)
    {
        std::printf("[probe] 探针自身健全性检查失败 —— 其余结论不可信\n");
        return 1;
    }
    // P3 / P4 必须**恰好一个**成立。
    if (p3 == p4)
    {
        std::printf("[probe] y 约定判定不成立（P3=%d P4=%d）—— 期望恰好一个\n", p3 ? 1 : 0, p4 ? 1 : 0);
        return 1;
    }

    const int mismatches = check_expect(expect, measured);
    if (mismatches != 0)
    {
        std::printf("[probe] --expect 不符 %d 处\n", mismatches);
        return 2;
    }

    std::printf("[probe] done\n");
    return 0;
}
