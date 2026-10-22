// ---------------------------------------------------------------------------
// 实例化语义探针（v6 `V6.5` 的 `I0` 硬前置，见 `docs/planning/instancing.md` §11）
//
// 回答五个**只能实测**的问题（都发生在 DG 层，不经 asg 封装）：
//
//   P1  逐实例元素（`INPUT_ELEMENT_FREQUENCY_PER_INSTANCE`）+ `DrawIndexed(NumInstances=3)`
//       四端能否真跑通，且**逐实例数据被正确读取**（像素级判据）？
//       —— 几何：一个 16×16 像素的小方块（NDC 半边长 0.25），三个实例各自平移到
//          左 / 中 / 右，颜色红 / 绿 / 蓝（颜色也是逐实例属性，两槽分开传）。
//          判据：三色**都出现**且**各自的 x 重心**落在期望位置（±3 px）。
//          ⚠️ 只看"没崩"不算过 —— 必须像素级对上（与 upload_probe P2 同一纪律）。
//
//   P2  同一 PSO 连续两次实例化 draw、各自换**实例缓冲** —— 第二次是否生效？（GL 专项）
//       —— 这正是 `docs/troubleshooting/gl_backend.md` §8.3 那条已知限制
//          （DG GL 后端对同 PSO 的连续 draw **不按 draw 重放**：per-draw 换纹理 / dynamic
//          offset / `SetBufferRange` / inline constants 四路全失效）**是否也覆盖顶点缓冲**。
//          几何：缓冲 A（左、红）→ 缓冲 B（右、蓝），**只清屏一次**、`SetPipelineState` 只调一次。
//          判据：图上**同时**有左侧红块与右侧蓝块。
//            · 生效 ⇒ 红(16) + 蓝(48) 同时出现；
//            · 不重放 ⇒ 第二次仍用 A 的数据 ⇒ 只有左侧红块，右侧空缺 ⇒ 判据当场 fail。
//          ⚠️ 这是本条最有价值的判别：若顶点缓冲也不重放，GL 侧的**实例化旁路粒度**就必须
//             "每次 draw 一个 PSO"（成本模型整个变），必须先知道。
//
//   P3  带逐实例元素的 PSO 能否用于**非实例化**绘制（`NumInstances=1`）？
//       —— 决定 GL 旁路能否只让"实例化几何"走专用 PSO，而普通几何仍用现有路径。
//          判据：单实例（黄、居中）正常出现。
//
//   P4  同 shader 下「**含**逐实例元素」与「**纯逐顶点**」两种 InputLayout 能否各自建出 PSO 并共存？
//       —— 结论是"逐实例元素属 PSO 维度（不是乘性膨胀）"的实测依据：GL 旁路若按布局分 PSO，
//          只是**多一份**，不随实例数增长。
//
//   P5  逐实例元素用**归一化整型**（`VT_UINT8` + `IsNormalized`，即 R8G8B8A8_UNORM 语义）传值是否正确？
//       —— 对应 §14.3 的 ROTATION 归一化整型形态（`KHR_mesh_quantization` 风格的紧凑实例数据）。
//          判据：字节 (255,0,0,255) 读回为纯红。
//
//   P7  **16 个输入属性顶格**（GL 的 `GL_MAX_VERTEX_ATTRIBS` 下限就是 16）+ 逐实例**矩阵整槽**
//       （3 个 float4 = 4×3 矩阵，步进率 1）能否建 PSO 并正确绘制？（v6 `V6.5` 步 3 硬前置）
//       —— 为什么必须有：GL 端没有 per-draw uniform 通道（不重放），而属性只剩 3 个余量
//          （asg 现用 13）⇒ GL 唯一可行形态 = "CPU 预乘 `parent·T·R·S` 后按 3 个 float4 整槽传下来"。
//          几何：槽 0 交错 56 B（float2 位置 + 12 个 float1 占位，占位真值 0 但**参与运算**，
//          防编译器把未使用输入剔出签名 ⇒ 那样就测不到"顶格 16"）；槽 1 逐实例 48 B（3 × float4）。
//          判据：三块**分开**（覆盖 ≈ 768 px ≥ 700）+ 重心居中（16/32/48 ⇒ 32）—— 只画一块 /
//          三块重叠 / 矩阵平移没生效都会落到 ≈ 256 px ⇒ 必须用**面积**判据（单块门限会假通过）。
//
// 与 ddx_probe / msaa_probe / upload_probe 同分类：**不经 asg 封装、直链 DG 四后端**。只测、不改 asg。
//
// 用法：
//   instancing_probe -m d3d11|d3d12|gl|vk [--expect P1-instance-attrs=ok,...]
//
// 退出码：0 = 全部自判通过且 `--expect` 全符；1 = 自判失败（某条 P 判据不成立）；
//         2 = `--expect` 与实测不符（门禁里"期望 fail 的端"走这一支）。
// ---------------------------------------------------------------------------

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

// GLFW：仅 OpenGL 后端需要原生窗口（DG 的 GL 后端无"无窗口建设备"API）。
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

// Diligent：内部私有引用（本工具直接测 DG，不走 asg 封装）
#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/Buffer.h"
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
// 尺寸与阈值
//--------------------------------------------------------------------------
// 64×64 足够分辨"左 / 中 / 右"三块 16×16 的区域，又让四端都跑得飞快。
constexpr Uint32 k_width  = 64;
constexpr Uint32 k_height = 64;

// 小方块半边长（NDC）：0.25 ⇒ 屏幕上 16×16 像素（k_width/2 的一半）。
constexpr float k_quad_half = 0.25f;
// 三个实例的水平位移：-0.5 / 0 / +0.5（NDC），对应屏幕 x 重心 16 / 32 / 48。
constexpr float k_inst_dx[3] = {-0.5f, 0.0f, 0.5f};
// 每块的像素数 = 16×16 = 256；门限取 200（留边缘取整余量），远高于噪声。
constexpr Uint32 k_min_quad_pixels = 200;
// 颜色通道容差（写进去的就是端值 0 / 255，取 16 已很宽松）。
constexpr int k_color_tol = 16;
// x 重心容差（像素）。
constexpr double k_centroid_tol = 3.0;
// P7 专用：三块分开的覆盖面积门限 = 3 × 256 - 余量（见 P7 判据的"为什么不能用 1 块的门限"）。
constexpr Uint32 k_p7_min_pixels = 700;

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
// 设备创建（建立参数逐项照抄 src/backend/render_engine.cpp，与 ddx_probe / msaa_probe 同源）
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

    if (!device || contexts[0] == nullptr)
    {
        return false;
    }
    context = contexts[0];
    return true;
}

//--------------------------------------------------------------------------
// Shader（属性语义用 DG 默认的 `ATTRIB<InputIndex>`，四端通用）
//--------------------------------------------------------------------------
// VS-A：位置 = 逐顶点 + 逐实例位移；颜色 = 逐实例属性（P1 / P2 / P3 共用）。
// P5 也复用它 —— 归一化整型的"变成 float"由 InputLayout 声明负责，VS 侧写法不变
//（D3D11 的 R8G8B8A8_UNORM 顶点属性在 HLSL 里本就以 float4 呈现）。
const char* const k_vs_instanced = R"(
struct VSOutput
{
    float4 pos   : SV_Position;
    float4 color : COLOR0;
};

void main(in float2 v_pos    : ATTRIB0,
          in float2 i_offset : ATTRIB1,
          in float4 i_color  : ATTRIB2,
          out VSOutput o)
{
    o.pos   = float4(v_pos + i_offset, 0.0, 1.0);
    o.color = i_color;
}
)";

// VS-E：**非归一化** `uint4` 逐实例属性 —— P8 用（v7 `V7.5` 蒙皮 `JOINTS_0` 的格式前置验证）。
// ⚠️ 与 VS-A 的区别：属性在 HLSL 里声明成 `uint4`（D3D 侧是 `R8G8B8A8_UINT`、GL 侧需要
// `glVertexAttribIPointer`/`uvec4`）。若 DG 的 GL 后端没把整型输入转译对，本档会**只 GL 失败**。
const char* const k_vs_uint_attr = R"(
struct VSOutput
{
    float4 pos   : SV_Position;
    float4 color : COLOR0;
};

void main(in float2 v_pos   : ATTRIB0,
          in float2 i_offset : ATTRIB1,
          in uint4  i_joint  : ATTRIB2,
          out VSOutput o)
{
    o.pos   = float4(v_pos + i_offset, 0.0, 1.0);
    o.color = float4(i_joint) / 255.0;
}
)";

// VS-B：**纯逐顶点**布局（只有 ATTRIB0），颜色写死 —— P4 用它证明"不含逐实例元素的
//       另一种布局"能各自建 PSO 并共存。
const char* const k_vs_plain = R"(
struct VSOutput
{
    float4 pos   : SV_Position;
    float4 color : COLOR0;
};

void main(in float2 v_pos : ATTRIB0, out VSOutput o)
{
    o.pos   = float4(v_pos, 0.0, 1.0);
    o.color = float4(0.0, 1.0, 1.0, 1.0);
}
)";

// VS-D：**16 个输入属性顶格** + 逐实例**矩阵整槽**（3 个 float4）—— P7 用。
//   槽 0：ATTRIB0 = 逐顶点 float2 位置；ATTRIB1..12 = 12 个 float1 **占位**（真值恒 0）。
//   槽 1：ATTRIB13/14/15 = 逐实例 float4 ×3（4×3 矩阵，行主序）。
// ⚠️ 占位必须**真被使用**：HLSL/GLSL 编译器会把"VS 未使用的输入"从签名里剔掉，那样布局就退化成
//    4 个元素、测不到"16 个元素顶格"这件事。故把 12 个占位求和成 `guard` 并参与位置乘法
//    —— 占位真值为 0 ⇒ guard 精确等于 1.0 ⇒ 位置不受影响（不引入浮点噪声）。
// ⚠️ 颜色固定红：本档判据看**覆盖面积 + 重心**（三块分开 ⇒ 768 px、重心 32），不看颜色区分实例。
const char* const k_vs_matrix_slot = R"(
struct VSOutput
{
    float4 pos   : SV_Position;
    float4 color : COLOR0;
};

void main(in float2 v_pos : ATTRIB0,
          in float  p01   : ATTRIB1,
          in float  p02   : ATTRIB2,
          in float  p03   : ATTRIB3,
          in float  p04   : ATTRIB4,
          in float  p05   : ATTRIB5,
          in float  p06   : ATTRIB6,
          in float  p07   : ATTRIB7,
          in float  p08   : ATTRIB8,
          in float  p09   : ATTRIB9,
          in float  p10   : ATTRIB10,
          in float  p11   : ATTRIB11,
          in float  p12   : ATTRIB12,
          in float4 m0    : ATTRIB13,
          in float4 m1    : ATTRIB14,
          in float4 m2    : ATTRIB15,
          out VSOutput o)
{
    const float guard = 1.0 + abs(p01) + abs(p02) + abs(p03) + abs(p04) + abs(p05) + abs(p06) + abs(p07) +
                        abs(p08) + abs(p09) + abs(p10) + abs(p11) + abs(p12);
    const float3x3 a = float3x3(m0.xyz, m1.xyz, m2.xyz); // 行 = m0.xyz / m1.xyz / m2.xyz
    const float3   t = float3(m0.w, m1.w, m2.w);
    const float3   q = mul(a, float3(v_pos, 0.0)) + t;
    o.pos   = float4(q.xy * guard, 0.0, 1.0);
    o.color = float4(1.0, 0.0, 0.0, 1.0);
}
)";

const char* const k_ps_passthrough = R"(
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
// Shader / PSO
//--------------------------------------------------------------------------
// ⚠️ 必须用**临时** `RefCntAutoPtr` 接创建结果：DG 的 `CreateDeviceObject()` 在调试构建下会
//    断言"目标已是非空引用"（`Overwriting reference to existing object may cause memory leaks`）
//    —— 第一版把 PS 重复传给两次创建就在这里崩了（四端同崩，exit=3）。
RefCntAutoPtr<IShader> create_shader(IRenderDevice* device, SHADER_TYPE type, const char* name, const char* src)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.EntryPoint = "main";
    // ⚠️ GL 后端**无条件要求**该标志（HLSL→GLSL 的构建入口会直接拒绝），即使没有任何纹理。
    ci.Desc.UseCombinedTextureSamplers = true;
    ci.Desc.ShaderType = type;
    ci.Desc.Name = name;
    ci.Source = src;

    RefCntAutoPtr<IShader> shader;
    device->CreateShader(ci, &shader);
    if (!shader)
    {
        std::printf("[probe] CreateShader('%s') FAILED\n", name);
    }
    return shader;
}

RefCntAutoPtr<IPipelineState> create_pso(IRenderDevice* device, const char* name, IShader* vs, IShader* ps,
                                         const LayoutElement* layout, Uint32 num_elements, TEXTURE_FORMAT rtv_format)
{
    GraphicsPipelineStateCreateInfo ci;
    ci.PSODesc.Name = name;
    ci.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
    ci.GraphicsPipeline.NumRenderTargets = 1;
    ci.GraphicsPipeline.RTVFormats[0] = rtv_format;
    // 不绑深度：PSO 声明 `DSVFormat = UNKNOWN` ⇒ 深度关闭，四端 render pass 相容。
    ci.GraphicsPipeline.DSVFormat = TEX_FORMAT_UNKNOWN;
    ci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    ci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE; // 绕序在 GL 侧可能相反，剔除会整片丢失
    ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
    ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = False;
    ci.GraphicsPipeline.InputLayout.LayoutElements = layout;
    ci.GraphicsPipeline.InputLayout.NumElements = num_elements;
    ci.pVS = vs;
    ci.pPS = ps;

    RefCntAutoPtr<IPipelineState> pso;
    device->CreateGraphicsPipelineState(ci, &pso);
    if (!pso)
    {
        std::printf("[probe] CreateGraphicsPipelineState('%s') FAILED\n", name);
    }
    return pso;
}

//--------------------------------------------------------------------------
// 缓冲 / 靶
//--------------------------------------------------------------------------
// ⚠️ 形参必须写全限定 `Diligent::BIND_FLAGS`：DG 头在全局作用域另有一个同名枚举，
//    匿名命名空间里的非限定查找会命中那个 ⇒ 与实参类型不符（C2664）。
RefCntAutoPtr<IBuffer> create_buffer(IRenderDevice* device, const char* name, Diligent::BIND_FLAGS bind_flags,
                                     const void* data, Uint64 size)
{
    BufferDesc bd;
    bd.Name = name;
    bd.Size = size; // IMMUTABLE：大小必须等于初始数据大小
    bd.Usage = USAGE_IMMUTABLE;
    bd.BindFlags = bind_flags;

    BufferData init;
    init.pData = data;
    init.DataSize = size;

    RefCntAutoPtr<IBuffer> buffer;
    device->CreateBuffer(bd, &init, &buffer);
    if (!buffer)
    {
        std::printf("[probe] CreateBuffer('%s') FAILED\n", name);
    }
    return buffer;
}

struct Targets
{
    RefCntAutoPtr<ITexture> color;
    RefCntAutoPtr<ITexture> staging;
    ITextureView*           rtv = nullptr;
};

bool create_targets(IRenderDevice* device, TEXTURE_FORMAT format, Targets& out)
{
    TextureDesc desc;
    desc.Name = "instancing probe color";
    desc.Type = RESOURCE_DIM_TEX_2D;
    desc.Width = k_width;
    desc.Height = k_height;
    desc.MipLevels = 1;
    desc.Format = format;
    desc.BindFlags = BIND_RENDER_TARGET;
    desc.Usage = USAGE_DEFAULT;
    device->CreateTexture(desc, nullptr, &out.color);
    if (!out.color)
    {
        std::printf("[probe] CreateTexture(color) FAILED (fmt=%d)\n", static_cast<int>(format));
        return false;
    }
    out.rtv = out.color->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);

    TextureDesc st_desc = desc;
    st_desc.Name = "instancing probe staging";
    st_desc.BindFlags = BIND_NONE;
    st_desc.Usage = USAGE_STAGING;
    st_desc.CPUAccessFlags = CPU_ACCESS_READ;
    device->CreateTexture(st_desc, nullptr, &out.staging);
    if (!out.staging)
    {
        std::printf("[probe] CreateTexture(staging) FAILED\n");
        return false;
    }
    return true;
}

//--------------------------------------------------------------------------
// 一档 = 清屏 → N 次 draw → 读回
//--------------------------------------------------------------------------
struct Pixels
{
    bool               ok = false;
    std::string        note;
    std::vector<Uint8> rgba; // k_width*k_height*4，行主序
};

void begin_case(IDeviceContext* context, ITextureView* rtv)
{
    // ⚠️ GL 后端要求"RTV 已绑定才执行清屏" ⇒ 先绑后清（同 msaa_probe）。
    ITextureView* rtvs[1] = {rtv};
    context->SetRenderTargets(1, rtvs, nullptr, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    const float clear[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    context->ClearRenderTarget(rtv, clear, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
}

void bind_and_draw(IDeviceContext* context, IBuffer* const* vbs, Uint32 num_vbs, IBuffer* index_buffer,
                   Uint32 num_indices, Uint32 num_instances)
{
    const Uint64 offsets[3] = {0, 0, 0};
    // `SET_VERTEX_BUFFERS_FLAG_RESET`：显式清掉上一次绑定的其余槽 —— P2 / P4 换缓冲时必须，
    // 否则"残留绑定"会把判据污染成假通过。
    context->SetVertexBuffers(0, num_vbs, vbs, offsets, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                              SET_VERTEX_BUFFERS_FLAG_RESET);
    context->SetIndexBuffer(index_buffer, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

    DrawIndexedAttribs draw;
    draw.IndexType = VT_UINT16;
    draw.NumIndices = num_indices;
    draw.NumInstances = num_instances; // >1 ⇒ 走实例化路径
    context->DrawIndexed(draw);
}

Pixels end_case(IDeviceContext* context, Targets& targets)
{
    Pixels out;
    CopyTextureAttribs copy(targets.color, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, targets.staging,
                            RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    context->CopyTexture(copy);
    context->WaitForIdle();

    MappedTextureSubresource mapped;
    context->MapTextureSubresource(targets.staging, 0, 0, MAP_READ, MAP_FLAG_NONE, nullptr, mapped);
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
    context->UnmapTextureSubresource(targets.staging, 0, 0);
    out.ok = true;
    return out;
}

//--------------------------------------------------------------------------
// 像素统计：某种颜色的像素数 + x 重心
//--------------------------------------------------------------------------
struct ColorStat
{
    Uint32 count  = 0;
    double sum_x  = 0.0;

    [[nodiscard]] double mean_x() const { return count == 0 ? 0.0 : sum_x / static_cast<double>(count); }
};

ColorStat stat_color(const Pixels& px, int r, int g, int b, int a = 255)
{
    ColorStat stat;
    if (!px.ok)
    {
        return stat;
    }
    for (Uint32 y = 0; y < k_height; ++y)
    {
        for (Uint32 x = 0; x < k_width; ++x)
        {
            const size_t idx = (static_cast<size_t>(y) * k_width + x) * 4;
            const int    R   = px.rgba[idx + 0];
            const int    G   = px.rgba[idx + 1];
            const int    B   = px.rgba[idx + 2];
            const int    A   = px.rgba[idx + 3];
            if (std::abs(R - r) <= k_color_tol && std::abs(G - g) <= k_color_tol &&
                std::abs(B - b) <= k_color_tol && std::abs(A - a) <= k_color_tol)
            {
                ++stat.count;
                stat.sum_x += x;
            }
        }
    }
    return stat;
}

// 判据：该颜色"确实出现"（像素数够）且**落在期望的 x 位置**（重心对得上）。
// 位置判据是必须的 —— 只数像素数的话，"三次 draw 都画在同一处"也会通过。
bool color_present(const ColorStat& stat, double expect_center_x, const char* label)
{
    const bool count_ok = stat.count >= k_min_quad_pixels;
    const bool pos_ok   = std::fabs(stat.mean_x() - expect_center_x) <= k_centroid_tol;
    std::printf("[probe]   %s: count=%u (>=%u %s) mean_x=%.2f (expect %.1f±%.1f %s)\n", label, stat.count,
                k_min_quad_pixels, count_ok ? "OK" : "FAIL", stat.mean_x(), expect_center_x, k_centroid_tol,
                pos_ok ? "OK" : "FAIL");
    return count_ok && pos_ok;
}

//--------------------------------------------------------------------------
// 几何 / 实例数据
//--------------------------------------------------------------------------
// 顶点：左下 / 右下 / 左上 / 右上（绕序无关，PSO 关了剔除）
constexpr float k_quad_vb[8] = {-k_quad_half, -k_quad_half, k_quad_half, -k_quad_half,
                                -k_quad_half, k_quad_half,  k_quad_half,  k_quad_half};
constexpr Uint16 k_quad_ib[6] = {0, 1, 2, 1, 3, 2};

constexpr float k_inst_a_off[6] = {k_inst_dx[0], 0.0f, k_inst_dx[1], 0.0f, k_inst_dx[2], 0.0f};
constexpr float k_inst_a_col[12] = {1.0f, 0.0f, 0.0f, 1.0f, // 红
                                    0.0f, 1.0f, 0.0f, 1.0f, // 绿
                                    0.0f, 0.0f, 1.0f, 1.0f}; // 蓝

constexpr float k_inst_p2_off_a[2] = {k_inst_dx[0], 0.0f}; // 左
constexpr float k_inst_p2_col_a[4] = {1.0f, 0.0f, 0.0f, 1.0f};
constexpr float k_inst_p2_off_b[2] = {k_inst_dx[2], 0.0f}; // 右
constexpr float k_inst_p2_col_b[4] = {0.0f, 0.0f, 1.0f, 1.0f};

constexpr float k_inst_p3_off[2] = {0.0f, 0.0f}; // 居中
constexpr float k_inst_p3_col[4] = {1.0f, 1.0f, 0.0f, 1.0f}; // 黄

constexpr float k_inst_p5_off[2] = {0.0f, 0.0f}; // 居中
// 归一化整型（VT_UINT8 + IsNormalized）：字节即 R8G8B8A8_UNORM
constexpr Uint8 k_inst_p5_col[4] = {255, 0, 0, 255}; // 红

// P7：逐实例**矩阵整槽**数据（3 实例 × 3 个 float4 = 每实例 48 B）。行主序 4×3 矩阵：
//   行 i = { A[i][0], A[i][1], A[i][2], t[i] }，A = 单位（本档只考"整槽能否送达 + 步进是否正确"，
//   故不做旋转），t = {dx[k], 0, 0} ⇒ 三块分别落在屏幕 x = 16 / 32 / 48（与 P1 同坐标体系）。
// ⚠️ 第 4 行（0,0,0,1）不占槽：本档传的是 **4×3**（3 个 float4），这正是 GL 端属性预算下唯一
//    能承载"逐实例矩阵"的形态（13 个既有属性 + 3 = 16 = GL 的属性上限，见 planning/instancing.md §6）。
constexpr float k_inst_p7_m[3 * 12] = {
    // 实例 0：A = I，t = (dx0, 0, 0)
    1.0f, 0.0f, 0.0f, k_inst_dx[0],
    0.0f, 1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f, 0.0f,
    // 实例 1
    1.0f, 0.0f, 0.0f, k_inst_dx[1],
    0.0f, 1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f, 0.0f,
    // 实例 2
    1.0f, 0.0f, 0.0f, k_inst_dx[2],
    0.0f, 1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f, 0.0f};

constexpr Uint32 k_num_quad_indices = 6;

//--------------------------------------------------------------------------
// 主流程
//--------------------------------------------------------------------------
int run(Backend backend, const std::string& expect, Uint32 num_instances)
{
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
        window = glfwCreateWindow(static_cast<int>(k_width), static_cast<int>(k_height), "DG Instancing Probe",
                                  nullptr, nullptr);
        if (window == nullptr)
        {
            std::printf("[probe] glfwCreateWindow failed\n");
            glfwTerminate();
            return 1;
        }
    }

    RefCntAutoPtr<IRenderDevice>  device;
    RefCntAutoPtr<IDeviceContext> context;
    void* native_window = (window != nullptr) ? static_cast<void*>(glfwGetWin32Window(window)) : nullptr;
    if (!create_device(backend, native_window, device, context))
    {
        std::printf("[probe] create_device failed (backend=%s)\n", backend_name(backend));
        if (window != nullptr)
        {
            glfwDestroyWindow(window);
            glfwTerminate();
        }
        return 1;
    }
    std::printf("[probe] device ready (backend=%s)\n", backend_name(backend));

    // --- shader / PSO ---------------------------------------------------
    RefCntAutoPtr<IShader> vs_instanced =
        create_shader(device, SHADER_TYPE_VERTEX, "instancing probe VS (instanced)", k_vs_instanced);
    RefCntAutoPtr<IShader> vs_plain =
        create_shader(device, SHADER_TYPE_VERTEX, "instancing probe VS (plain)", k_vs_plain);
    RefCntAutoPtr<IShader> ps_main =
        create_shader(device, SHADER_TYPE_PIXEL, "instancing probe PS", k_ps_passthrough);
    // P7 专用 VS：16 个输入属性（13 逐顶点 + 3 个逐实例 float4 矩阵槽）。
    RefCntAutoPtr<IShader> vs_matrix =
        create_shader(device, SHADER_TYPE_VERTEX, "instancing probe VS (matrix slots, 16 attrs)",
                      k_vs_matrix_slot);
    // P8 专用 VS：非归一化 uint4 属性（蒙皮 JOINTS_0 的格式前置验证）。
    RefCntAutoPtr<IShader> vs_uint_attr =
        create_shader(device, SHADER_TYPE_VERTEX, "instancing probe VS (uint4 attr)", k_vs_uint_attr);
    if (!vs_instanced || !vs_plain || !ps_main || !vs_matrix || !vs_uint_attr)
    {
        std::printf("[probe] shader creation failed\n");
        return 1;
    }

    // 布局 A：逐顶点位置 + **两个**逐实例槽（位移 / 颜色）―― P1 / P2 / P3 用。
    const LayoutElement layout_a[] = {
        LayoutElement{0, 0, 2, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 8,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{1, 1, 2, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 8,
                      INPUT_ELEMENT_FREQUENCY_PER_INSTANCE, 1},
        LayoutElement{2, 2, 4, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 16,
                      INPUT_ELEMENT_FREQUENCY_PER_INSTANCE, 1},
    };
    // 布局 B：**纯逐顶点**（无逐实例元素）―― P4 用。
    const LayoutElement layout_b[] = {
        LayoutElement{0, 0, 2, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 8,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
    };
    // 布局 C：逐实例颜色改**归一化整型**（槽 2 为 VT_UINT8×4）―― P5 用。
    const LayoutElement layout_c[] = {
        LayoutElement{0, 0, 2, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 8,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{1, 1, 2, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 8,
                      INPUT_ELEMENT_FREQUENCY_PER_INSTANCE, 1},
        LayoutElement{2, 2, 4, VT_UINT8, True, LAYOUT_ELEMENT_AUTO_OFFSET, 4,
                      INPUT_ELEMENT_FREQUENCY_PER_INSTANCE, 1},
    };

    // 布局 C2：与 C 完全相同，但**非归一化**（IsNormalized=false）—— P8 用。
    const LayoutElement layout_c2[] = {
        LayoutElement{0, 0, 2, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 8,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{1, 1, 2, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 8,
                      INPUT_ELEMENT_FREQUENCY_PER_INSTANCE, 1},
        LayoutElement{2, 2, 4, VT_UINT8, False, LAYOUT_ELEMENT_AUTO_OFFSET, 4,
                      INPUT_ELEMENT_FREQUENCY_PER_INSTANCE, 1},
    };

    // 布局 D：**16 个元素顶格**（GL 的 `GL_MAX_VERTEX_ATTRIBS` 下限就是 16）―― P7 用。
    //   槽 0：交错 56 B = float2 位置（0..8）+ 12 个 float1 占位（8..56，各 4 B）。
    //   槽 1：逐实例 48 B = 3 个 float4（4×3 矩阵整槽，偏移 0 / 16 / 32）。
    // ⚠️ 这是 asg GL 端**唯一**能承载"逐实例矩阵"的形态：GL 现用 13 个属性、上限 16 ⇒ 只剩 3 个，
    //    而父级 world 在 GL 端没有 per-draw 通道（不重放）⇒ 只能把 `parent · T · R · S` 在 CPU 侧
    //    预乘后整槽传下来（3 个 float4 正好用满）。故本档必须实测：顶格 16 在四端能否建 PSO 并跑通。
    const LayoutElement layout_d[] = {
        LayoutElement{0, 0, 2, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 56,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{1, 0, 1, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 56,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{2, 0, 1, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 56,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{3, 0, 1, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 56,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{4, 0, 1, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 56,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{5, 0, 1, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 56,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{6, 0, 1, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 56,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{7, 0, 1, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 56,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{8, 0, 1, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 56,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{9, 0, 1, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 56,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{10, 0, 1, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 56,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{11, 0, 1, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 56,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{12, 0, 1, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 56,
                      INPUT_ELEMENT_FREQUENCY_PER_VERTEX, 1},
        LayoutElement{13, 1, 4, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 48,
                      INPUT_ELEMENT_FREQUENCY_PER_INSTANCE, 1},
        LayoutElement{14, 1, 4, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 48,
                      INPUT_ELEMENT_FREQUENCY_PER_INSTANCE, 1},
        LayoutElement{15, 1, 4, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, 48,
                      INPUT_ELEMENT_FREQUENCY_PER_INSTANCE, 1},
    };

    constexpr TEXTURE_FORMAT k_rt_format = TEX_FORMAT_RGBA8_UNORM;
    auto pso_a = create_pso(device, "instancing probe PSO A (two per-instance slots)", vs_instanced, ps_main,
                            layout_a, 3, k_rt_format);
    auto pso_b = create_pso(device, "instancing probe PSO B (per-vertex only)", vs_plain, ps_main, layout_b, 1,
                            k_rt_format);
    auto pso_c = create_pso(device, "instancing probe PSO C (normalized instance color)", vs_instanced, ps_main,
                            layout_c, 3, k_rt_format);
    // P8：非归一化整型属性的 PSO（若某端建失败，这条用例会记 false 而不是整体崩）。
    auto pso_e = create_pso(device, "instancing probe PSO E (non-normalized uint8 attr)", vs_uint_attr, ps_main,
                            layout_c2, 3, k_rt_format);

    // ⚠️ P7 的 PSO **允许建失败**（这正是本档要暴露的事实：GL 的属性上限就是 16，顶格可能被拒）——
    //    故不在此处 `return 1`，而是留到用例里记 `false` 并打印原因（判据"能主动报警"）。
    auto pso_d = create_pso(device, "instancing probe PSO D (16 elements, matrix slots)", vs_matrix, ps_main,
                            layout_d, 16, k_rt_format);

    // --- 缓冲 -----------------------------------------------------------
    auto vb_quad = create_buffer(device, "quad VB", BIND_VERTEX_BUFFER, k_quad_vb, sizeof(k_quad_vb));
    auto ib_quad = create_buffer(device, "quad IB", BIND_INDEX_BUFFER, k_quad_ib, sizeof(k_quad_ib));

    auto inst_a_off = create_buffer(device, "inst A offsets", BIND_VERTEX_BUFFER, k_inst_a_off,
                                    sizeof(k_inst_a_off));
    auto inst_a_col = create_buffer(device, "inst A colors", BIND_VERTEX_BUFFER, k_inst_a_col,
                                    sizeof(k_inst_a_col));
    auto inst_p2_off_a = create_buffer(device, "inst P2 offsets A", BIND_VERTEX_BUFFER, k_inst_p2_off_a,
                                       sizeof(k_inst_p2_off_a));
    auto inst_p2_col_a = create_buffer(device, "inst P2 colors A", BIND_VERTEX_BUFFER, k_inst_p2_col_a,
                                       sizeof(k_inst_p2_col_a));
    auto inst_p2_off_b = create_buffer(device, "inst P2 offsets B", BIND_VERTEX_BUFFER, k_inst_p2_off_b,
                                       sizeof(k_inst_p2_off_b));
    auto inst_p2_col_b = create_buffer(device, "inst P2 colors B", BIND_VERTEX_BUFFER, k_inst_p2_col_b,
                                       sizeof(k_inst_p2_col_b));
    auto inst_p3_off = create_buffer(device, "inst P3 offset", BIND_VERTEX_BUFFER, k_inst_p3_off,
                                     sizeof(k_inst_p3_off));
    auto inst_p3_col = create_buffer(device, "inst P3 color", BIND_VERTEX_BUFFER, k_inst_p3_col,
                                     sizeof(k_inst_p3_col));
    auto inst_p5_off = create_buffer(device, "inst P5 offset", BIND_VERTEX_BUFFER, k_inst_p5_off,
                                     sizeof(k_inst_p5_off));
    auto inst_p5_col = create_buffer(device, "inst P5 color (uint8 normalized)", BIND_VERTEX_BUFFER, k_inst_p5_col,
                                     sizeof(k_inst_p5_col));

    // P7 专用：交错 56 B/顶点（float2 位置 + 12 个 float1 占位，真值全 0）—— 运行时拼，免得手写 56 个常量。
    std::vector<float> p7_vertices;
    p7_vertices.reserve(4 * 14);
    for (int v = 0; v < 4; ++v)
    {
        p7_vertices.push_back(k_quad_vb[v * 2]);
        p7_vertices.push_back(k_quad_vb[v * 2 + 1]);
        p7_vertices.insert(p7_vertices.end(), 12, 0.0f);
    }
    auto vb_p7 = create_buffer(device, "P7 VB (16-element interleaved)", BIND_VERTEX_BUFFER, p7_vertices.data(),
                               static_cast<Uint64>(p7_vertices.size() * sizeof(float)));
    auto inst_p7_m = create_buffer(device, "P7 instance matrices (3 x float4)", BIND_VERTEX_BUFFER, k_inst_p7_m,
                                   sizeof(k_inst_p7_m));

    Targets targets;
    if (!create_targets(device, k_rt_format, targets))
    {
        return 1;
    }

    std::vector<std::pair<std::string, bool>> measured;

    // --- P1：逐实例属性 + DrawIndexed(NumInstances=3) --------------------
    {
        std::printf("[probe] P1 instance attrs (2 per-instance slots, NumInstances=3)\n");
        begin_case(context, targets.rtv);
        context->SetPipelineState(pso_a);
        IBuffer* vbs[3] = {vb_quad, inst_a_off, inst_a_col};
        bind_and_draw(context, vbs, 3, ib_quad, k_num_quad_indices, 3);
        const Pixels px = end_case(context, targets);

        const bool red_ok   = color_present(stat_color(px, 255, 0, 0), 16.0, "red@left");
        const bool green_ok = color_present(stat_color(px, 0, 255, 0), 32.0, "green@center");
        const bool blue_ok  = color_present(stat_color(px, 0, 0, 255), 48.0, "blue@right");
        measured.emplace_back("P1-instance-attrs", red_ok && green_ok && blue_ok);
    }

    // --- P2：同 PSO 连续两次实例化 draw，各自换实例缓冲（GL 专项）-------
    {
        std::printf("[probe] P2 instance buffer rebind (same PSO, two draws)\n");
        begin_case(context, targets.rtv);
        context->SetPipelineState(pso_a); // ⚠️ 只设一次：判据正是"同 PSO 下换缓冲是否按 draw 生效"
        IBuffer* vbs_a[3] = {vb_quad, inst_p2_off_a, inst_p2_col_a};
        IBuffer* vbs_b[3] = {vb_quad, inst_p2_off_b, inst_p2_col_b};
        bind_and_draw(context, vbs_a, 3, ib_quad, k_num_quad_indices, 1);
        bind_and_draw(context, vbs_b, 3, ib_quad, k_num_quad_indices, 1);
        const Pixels px = end_case(context, targets);

        const bool red_ok  = color_present(stat_color(px, 255, 0, 0), 16.0, "red@left (draw 1)");
        const bool blue_ok = color_present(stat_color(px, 0, 0, 255), 48.0, "blue@right (draw 2)");
        measured.emplace_back("P2-instance-rebind", red_ok && blue_ok);
    }

    // --- P3：带逐实例元素的 PSO 用于非实例化绘制（NumInstances=1）------
    {
        std::printf("[probe] P3 instanced PSO with NumInstances=1\n");
        begin_case(context, targets.rtv);
        context->SetPipelineState(pso_a);
        IBuffer* vbs[3] = {vb_quad, inst_p3_off, inst_p3_col};
        bind_and_draw(context, vbs, 3, ib_quad, k_num_quad_indices, 1);
        const Pixels px = end_case(context, targets);

        measured.emplace_back("P3-instanced-pso-noninstanced",
                              color_present(stat_color(px, 255, 255, 0), 32.0, "yellow@center"));
    }

    // --- P4：含 / 不含逐实例元素的两种布局可各自建 PSO 并共存 ----------
    {
        std::printf("[probe] P4 dual layout coexistence (per-instance vs plain)\n");
        begin_case(context, targets.rtv);
        context->SetPipelineState(pso_b);
        IBuffer* vbs[1] = {vb_quad};
        bind_and_draw(context, vbs, 1, ib_quad, k_num_quad_indices, 1);
        const Pixels px = end_case(context, targets);

        measured.emplace_back("P4-dual-layout-pso",
                              color_present(stat_color(px, 0, 255, 255), 32.0, "cyan@center"));
    }

    // --- P5：逐实例元素用归一化整型（VT_UINT8 + IsNormalized）----------
    {
        std::printf("[probe] P5 normalized integer per-instance attr\n");
        begin_case(context, targets.rtv);
        context->SetPipelineState(pso_c);
        IBuffer* vbs[3] = {vb_quad, inst_p5_off, inst_p5_col};
        bind_and_draw(context, vbs, 3, ib_quad, k_num_quad_indices, 1);
        const Pixels px = end_case(context, targets);

        measured.emplace_back("P5-normalized-instance-attr",
                              color_present(stat_color(px, 255, 0, 0), 32.0, "red@center (uint8 normalized)"));
    }

    // --- P8：**非归一化** uint4 逐实例属性（v7 `V7.5` 蒙皮 JOINTS_0 的格式前置验证）------
    {
        std::printf("[probe] P8 non-normalized uint4 per-instance attr\n");
        if (pso_e == nullptr)
        {
            measured.emplace_back("P8-non-normalized-uint-attr", false);
        }
        else
        {
            begin_case(context, targets.rtv);
            context->SetPipelineState(pso_e);
            IBuffer* vbs[3] = {vb_quad, inst_p5_off, inst_p5_col};
            bind_and_draw(context, vbs, 3, ib_quad, k_num_quad_indices, 1);
            const Pixels px = end_case(context, targets);
            measured.emplace_back("P8-non-normalized-uint-attr",
                                  color_present(stat_color(px, 255, 0, 0), 32.0, "red@center (uint8 raw)"));
        }
    }

    // --- P7：**16 个元素顶格** + 逐实例**矩阵整槽**（3 × float4）------------------
    // 为什么必须有这一档（`planning/instancing.md` §7 的未测项）：GL 端实例化的**唯一可行形态**是
    // "CPU 预乘 `parent·T·R·S` 后按 3 个 float4 整槽传下来"，因为 GL 没有 per-draw uniform 通道
    //（不重放），而属性只剩 3 个余量（现 13 / 上限 16）。⇒ 必须实测"16 个元素顶格 + 矩阵整槽"四端可跑。
    {
        std::printf("[probe] P7 16-element layout (13 per-vertex + 3 per-instance float4 matrix slots)\n");
        if (!pso_d || !vb_p7 || !inst_p7_m)
        {
            // 建不起来 = 本档要暴露的事实（GL 顶格被拒），**不是**探针自身错误 ⇒ 不崩、判 false。
            std::printf("[probe]   PSO/buffers unavailable (16-element layout rejected?) -> FAIL\n");
            measured.emplace_back("P7-matrix-slot-16-attrs", false);
        }
        else
        {
            begin_case(context, targets.rtv);
            context->SetPipelineState(pso_d);
            IBuffer* vbs[2] = {vb_p7, inst_p7_m};
            bind_and_draw(context, vbs, 2, ib_quad, k_num_quad_indices, 3);
            const Pixels px = end_case(context, targets);

            const ColorStat red = stat_color(px, 255, 0, 0);
            // 判据 = **三块分开**（覆盖 ≈ 3×256 = 768 px，门限 700）+ 重心居中（16/32/48 ⇒ 32）。
            // 为什么不能沿用单块门限（200）：只画一块 / 三块重叠 / 矩阵平移没生效时覆盖仍 ≈ 256
            // ⇒ 单块门限会**假通过**；面积判据能把这三种错法一次性抓住。
            const bool area_ok   = red.count >= k_p7_min_pixels;
            const bool center_ok = std::fabs(red.mean_x() - 32.0) <= k_centroid_tol;
            std::printf("[probe]   red: count=%u (>=%u %s) mean_x=%.2f (expect 32.0±%.1f %s)\n", red.count,
                        k_p7_min_pixels, area_ok ? "OK" : "FAIL", red.mean_x(), k_centroid_tol,
                        center_ok ? "OK" : "FAIL");
            measured.emplace_back("P7-matrix-slot-16-attrs", area_ok && center_ok);
        }
    }

    // --- P6：大规模实例（回答"到底能上多少个实体"）--------------------------
    // **只在 `--instances N`（N > 3）时跑**：把 N 个实例**一次 `DrawIndexedInstanced` 提交**，
    // 分四段计时（数据构建 / 缓冲创建 / 提交 / 端到端含 GPU 完成与读回），并断言"确实画出了东西"。
    // ⚠️ 与 P1~P5 的分工：P1~P5 判**正确性**（逐像素位置），P6 判**规模与成本**。
    // ⚠️ 本档只覆盖"DG 层一次实例化 draw"的成本，**不含** asg 生产路径的收集 / 槽位开销。
    if (num_instances > 3)
    {
        const Uint32 n    = num_instances;
        const Uint32 side = static_cast<Uint32>(std::sqrt(static_cast<double>(n))) + 1;
        std::printf("[probe] P6 large scale: instances=%u (grid %ux%u)\n", n, side, side);

        using clock = std::chrono::steady_clock;
        auto ms_since = [](clock::time_point a, clock::time_point b) {
            return std::chrono::duration<double, std::milli>(b - a).count();
        };

        const auto t0 = clock::now();
        std::vector<float> offs(static_cast<size_t>(n) * 2);
        std::vector<float> cols(static_cast<size_t>(n) * 4);
        for (Uint32 i = 0; i < n; ++i)
        {
            const Uint32 gx = i % side;
            const Uint32 gy = i / side;
            const float  fx = static_cast<float>(gx);
            const float  fy = static_cast<float>(gy);
            const float  fs = static_cast<float>(side);
            offs[static_cast<size_t>(i) * 2 + 0] = -1.0f + 2.0f * (fx + 0.5f) / fs;
            offs[static_cast<size_t>(i) * 2 + 1] = -1.0f + 2.0f * (fy + 0.5f) / fs;
            cols[static_cast<size_t>(i) * 4 + 0] = 1.0f;
            cols[static_cast<size_t>(i) * 4 + 1] = static_cast<float>(i % 251) / 251.0f;
            cols[static_cast<size_t>(i) * 4 + 2] = 1.0f;
            cols[static_cast<size_t>(i) * 4 + 3] = 1.0f;
        }
        const auto t1 = clock::now();

        auto big_off = create_buffer(device, "large-scale instance offsets", BIND_VERTEX_BUFFER, offs.data(),
                                     static_cast<Uint64>(offs.size() * sizeof(float)));
        auto big_col = create_buffer(device, "large-scale instance colors", BIND_VERTEX_BUFFER, cols.data(),
                                     static_cast<Uint64>(cols.size() * sizeof(float)));
        const auto t2 = clock::now();

        begin_case(context, targets.rtv);
        context->SetPipelineState(pso_a);
        IBuffer* vbs_big[3] = {vb_quad, big_off, big_col};
        bind_and_draw(context, vbs_big, 3, ib_quad, k_num_quad_indices, n);
        const auto t3 = clock::now();

        const Pixels px = end_case(context, targets);
        const auto   t4 = clock::now();

        Uint32 non_bg = 0;
        for (size_t i = 3; i < px.rgba.size(); i += 4)
        {
            if (px.rgba[i] != 0) // 清屏 = 全 0（含 alpha）；画上去的方块 alpha = 255
            {
                ++non_bg;
            }
        }

        const double inst_bytes = static_cast<double>(offs.size() * sizeof(float) + cols.size() * sizeof(float));
        std::printf("[probe]   build=%.1fms buffer=%.1fms draw=%.1fms readback=%.1fms | inst_buffer=%.1fMB (%u B/inst)\n",
                    ms_since(t0, t1), ms_since(t1, t2), ms_since(t2, t3), ms_since(t3, t4),
                    inst_bytes / (1024.0 * 1024.0), static_cast<Uint32>(sizeof(float) * 6));
        std::printf("[probe]   non_background_pixels=%u / %u (画上去了 = %s)\n", non_bg, k_width * k_height,
                    non_bg > 0 ? "yes" : "NO");
        measured.emplace_back("P6-large-scale", px.ok && non_bg > 0);
    }

    // --- 汇总 -----------------------------------------------------------
    int self_failures = 0;
    std::printf("[probe] ---- measured ----\n");
    for (const auto& kv : measured)
    {
        std::printf("[probe]   %-32s %s\n", kv.first.c_str(), kv.second ? "ok" : "FAIL");
        if (!kv.second)
        {
            ++self_failures;
        }
    }

    int mismatches = 0;
    if (!expect.empty())
    {
        size_t pos = 0;
        while (pos < expect.size())
        {
            const size_t comma = expect.find(',', pos);
            const std::string item =
                expect.substr(pos, (comma == std::string::npos) ? std::string::npos : comma - pos);
            pos = (comma == std::string::npos) ? expect.size() : comma + 1;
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
            const std::string key     = item.substr(0, eq);
            const std::string want    = item.substr(eq + 1);
            const bool        want_ok = (want == "ok");
            if (want != "ok" && want != "fail")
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
    }

    if (window != nullptr)
    {
        glfwDestroyWindow(window);
        glfwTerminate();
    }

    int exit_code = 0;
    if (mismatches > 0)
    {
        exit_code = 2;
    }
    else if (self_failures > 0)
    {
        exit_code = 1;
    }
    std::printf("[probe] exit=%d (self_failures=%d, expect_mismatches=%d)\n", exit_code, self_failures,
                mismatches);
    return exit_code;
}

} // namespace

int main(int argc, char* argv[])
{
    // 探针要在崩溃时也能看到进度：stdout 走管道时全缓冲，崩了会整段丢。
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::printf("[probe] start\n");

    Backend     backend       = Backend::Vulkan;
    std::string expect;
    Uint32      num_instances = 3; // 默认 = 现有 5 条正确性判据用的实例数
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "-m") == 0 && i + 1 < argc)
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
                return 1;
            }
        }
        else if (std::strcmp(argv[i], "--expect") == 0 && i + 1 < argc)
        {
            expect = argv[++i];
        }
        else if (std::strcmp(argv[i], "--instances") == 0 && i + 1 < argc)
        {
            num_instances = static_cast<Uint32>(std::atoi(argv[++i])); // N > 3 时才跑 P6 规模档
        }
        else
        {
            std::printf("[probe] unknown arg '%s'\n", argv[i]);
            return 1;
        }
    }

    return run(backend, expect, num_instances);
}
