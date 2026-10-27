#include "shadow_map.h"

#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/Shader.h"

#include <cstdlib>
#include <cstring>

namespace asg
{
namespace backend
{

namespace
{

using namespace Diligent;

// 顶点步长与属性位置必须与主路径一致（`vertex_layout.h`：位置在 ATTRIB0、stride 52）。
constexpr Uint32 k_vertex_stride = 52;

// ⚠️ 三条 DG 经验（都在阴影视图上实测踩过）：
//   1. `SourceLanguage` 必须显式 HLSL（否则 DG 按 GLSL 解析 ⇒ `syntax error`）；
//   2. `pVS = make_shader(...)` 会让临时 `RefCntAutoPtr` 析构 ⇒ PSO 拿悬垂指针（AV）；
//   3. 逐 draw 改偏移的变量必须 DYNAMIC，且 **range 全程一致**（这里恒定 64B = 一个 mat4）。
//
// v7 阴影「成熟路线」：阴影趟**不复用**主路径的 `DrawItem` 槽（两套 SRB 的 range 策略会互相
// 干扰），改用**逐物体 MVP 列表**：CPU 端预算 `light_vp × world`，VS 只需一次 `mul`。
const char* k_shadow_vs = R"(
cbuffer ObjectMvp
{
    float4x4 g_light_mvp; // = light_view_proj × world（CPU 预乘）
};
float4 main(float3 pos : ATTRIB0) : SV_Position
{
    return mul(g_light_mvp, float4(pos, 1.0));
}
)";

const char* k_shadow_ps = R"(
float4 main() : SV_Target
{
    return float4(0.0, 0.0, 0.0, 0.0); // 无颜色靶 ⇒ 丢弃
}
)";

RefCntAutoPtr<IShader> make_shader(IRenderDevice* device, const char* source, SHADER_TYPE type)
{
    ShaderCreateInfo ci;
    ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
    ci.Desc.ShaderType = type;
    ci.Desc.Name = (type == SHADER_TYPE_VERTEX) ? "shadow depth VS" : "shadow depth PS";
    ci.Desc.UseCombinedTextureSamplers = device->GetDeviceInfo().IsGLDevice() ? True : False;
    ci.Source = source;
    ci.EntryPoint = "main";
    RefCntAutoPtr<IShader> shader;
    device->CreateShader(ci, &shader);
    return shader;
}

} // namespace

bool ShadowMap::initialize(IRenderDevice* device, std::uint32_t size)
{
    if (device == nullptr || size == 0u)
    {
        return false; // 关闭档：不建任何资源（零扰动）
    }
    size_ = size;
    mvp_buffer_device_ = device; // 非所有权：扩容时用它重建缓冲

    TextureDesc td;
    td.Name = "asg.shadow.map";
    td.Type = RESOURCE_DIM_TEX_2D;
    td.Width = size;
    td.Height = size;
    td.MipLevels = 1;
    td.Format = TEX_FORMAT_D32_FLOAT;
    // 可采样：主 pass 要把它当 SRV 读（四端可用性见 shadow_probe P1）。
    td.BindFlags = BIND_DEPTH_STENCIL | BIND_SHADER_RESOURCE;
    device->CreateTexture(td, nullptr, &texture_);
    if (texture_ == nullptr)
    {
        size_ = 0;
        return false;
    }
    dsv_ = texture_->GetDefaultView(TEXTURE_VIEW_DEPTH_STENCIL);
    srv_ = texture_->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);

    // 逐物体 MVP 列表：每项一个 `mat4`（64B）。动态缓冲，按需增长到 `capacity_`。
    capacity_ = 256; // 起步 256 个物体（16KB），不够再扩
    BufferDesc bd;
    bd.Name = "asg.shadow.object_mvp";
    bd.Size = static_cast<Uint64>(capacity_) * k_shadow_mvp_bytes;
    bd.Usage = USAGE_DYNAMIC;
    bd.BindFlags = BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = CPU_ACCESS_WRITE;
    device->CreateBuffer(bd, nullptr, &mvp_buffer_);
    if (mvp_buffer_ == nullptr)
    {
        return false;
    }

    // 主 pass 采样用的帧级参数：`float4x4 light_vp` + `float4 (texel, bias, enabled, 0)` = 80B。
    BufferDesc frame_bd;
    frame_bd.Name = "asg.shadow.frame";
    frame_bd.Size = 80u;
    // 用 DEFAULT + UpdateBuffer，而不是 DYNAMIC + Map(DISCARD)：
    // DYNAMIC 缓冲每帧 Map(DISCARD) 会换新分配，而 SRB 里的变量绑定仍指向**旧分配**
    // ⇒ PS 读到的是垃圾（表现为"阴影系数恒 0"）。DEFAULT + UpdateBuffer 不换分配，
    // 绑定始终有效（四端可用性由 upload_probe 的 P9 实证）。
    frame_bd.Usage = USAGE_DEFAULT;
    frame_bd.BindFlags = BIND_UNIFORM_BUFFER;
    // DEFAULT 用法**不允许** CPU 访问标志（DG 校验：static/default buffers can't have CPU access flags）。
    device->CreateBuffer(frame_bd, nullptr, &frame_buffer_);
    if (frame_buffer_ == nullptr)
    {
        return false;
    }

    // 比较采样器：硬件比较 + 线性过滤 + clamp（PCF 靠硬件比较 + 3×3 采样）。
    SamplerDesc cmp_desc;
    cmp_desc.MinFilter = FILTER_TYPE_COMPARISON_LINEAR;
    cmp_desc.MagFilter = FILTER_TYPE_COMPARISON_LINEAR;
    cmp_desc.MipFilter = FILTER_TYPE_COMPARISON_LINEAR;
    cmp_desc.AddressU = TEXTURE_ADDRESS_CLAMP;
    cmp_desc.AddressV = TEXTURE_ADDRESS_CLAMP;
    cmp_desc.AddressW = TEXTURE_ADDRESS_CLAMP;
    cmp_desc.ComparisonFunc = COMPARISON_FUNC_LESS_EQUAL;
    device->CreateSampler(cmp_desc, &cmp_sampler_);
    if (!cmp_sampler_)
    {
        return false;
    }

    // 非比较采样器（调试可视化用）：与上面同参数，但**不带 ComparisonFunc**。
    // ⚠️ 比较采样器配 `SampleLevel` 在部分后端是未定义行为 ⇒ 读原始深度必须用它。
    SamplerDesc linear_desc;
    // ⚠️ **点采样**：深度格式（D32_FLOAT）在很多后端**不支持线性过滤**（Vulkan 需要
    // SAMPLED_IMAGE_FILTER_LINEAR 特性），用 LINEAR 采样会返回 0（实测：整片 tex=0）。
    linear_desc.MinFilter = FILTER_TYPE_POINT;
    linear_desc.MagFilter = FILTER_TYPE_POINT;
    linear_desc.MipFilter = FILTER_TYPE_POINT;
    linear_desc.AddressU = TEXTURE_ADDRESS_CLAMP;
    linear_desc.AddressV = TEXTURE_ADDRESS_CLAMP;
    linear_desc.AddressW = TEXTURE_ADDRESS_CLAMP;
    device->CreateSampler(linear_desc, &linear_sampler_);
    if (!linear_sampler_)
    {
        return false;
    }

    auto vs = make_shader(device, k_shadow_vs, SHADER_TYPE_VERTEX);
    auto ps = make_shader(device, k_shadow_ps, SHADER_TYPE_PIXEL);
    if (vs == nullptr || ps == nullptr)
    {
        return false;
    }

    GraphicsPipelineStateCreateInfo ci;
    ci.PSODesc.Name = "asg.shadow.depth-only PSO";
    // 逐物体 MVP 必须 DYNAMIC（逐 draw 只改 offset，不重绑缓冲）。
    ShaderResourceVariableDesc vars[] = {
        {SHADER_TYPE_VERTEX, "ObjectMvp", SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
    };
    ci.PSODesc.ResourceLayout.Variables = vars;
    ci.PSODesc.ResourceLayout.NumVariables = _countof(vars);
    ci.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
    ci.pVS = vs;
    ci.pPS = ps;
    ci.GraphicsPipeline.NumRenderTargets = 0; // 关键：没有颜色靶
    ci.GraphicsPipeline.DSVFormat = TEX_FORMAT_D32_FLOAT;
    ci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = True;
    ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = True;
    ci.GraphicsPipeline.DepthStencilDesc.DepthFunc = COMPARISON_FUNC_LESS;
    ci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_BACK;

    // ⚠️ 必须声明**与主路径完全相同**的元素表：DG 的 `InputLayout` 由元素表**推导步长**
    //（= 各元素 offset + size 的最大值）。只写 `pos`（3 float）会推出步长 **12**，
    // 而真实缓冲是 **52** ⇒ 顶点被读错位 ⇒ 阴影图里出现**放射状尖刺**（实测踩到）。
    // 元素表与 `modern_pipeline.cpp` 的 `layout_elements` 一一对应，改那边必须同步改这里。
    LayoutElement layout[] = {
        {0, 0, 3, VT_FLOAT32, False}, // POSITION
        {1, 0, 2, VT_FLOAT32, False}, // TEXCOORD
        {2, 0, 3, VT_FLOAT32, False}, // COLOR
        {3, 0, 3, VT_FLOAT32, False}, // NORMAL
        {8, 0, 4, VT_UINT8, False},   // JOINTS_0（非归一化）
        {9, 0, 4, VT_UINT8, True},    // WEIGHTS_0（UNORM8）
    };
    ci.GraphicsPipeline.InputLayout.LayoutElements = layout;
    ci.GraphicsPipeline.InputLayout.NumElements = _countof(layout);

    device->CreateGraphicsPipelineState(ci, &pso_);
    if (pso_ == nullptr)
    {
        return false;
    }
    pso_->CreateShaderResourceBinding(&srb_, true);
    if (srb_ != nullptr)
    {
        if (auto* var = srb_->GetVariableByName(SHADER_TYPE_VERTEX, "ObjectMvp"))
        {
            // range 恒定一个 mat4 ⇒ 之后逐 draw 只改 offset（满足 DG 的
            // "offset + range ≤ buffer size" 与 "range 全程一致" 两条约束）。
            var->SetBufferRange(mvp_buffer_, 0, k_shadow_mvp_bytes);
        }
    }
    return valid();
}

void ShadowMap::update_frame_params(IDeviceContext* context, const float* light_view_proj)
{
    if (context == nullptr || frame_buffer_ == nullptr || light_view_proj == nullptr)
    {
        return;
    }
    float values[20] = {};
    std::memcpy(values, light_view_proj, 16u * sizeof(float));
    const float size_f = static_cast<float>(size_ > 0u ? size_ : 1u);
    values[16] = 1.0f / size_f;                     // texel 尺寸（UV 空间）
    values[17] = 1.5f / size_f;                     // 深度偏移（随分辨率缩放；S3 后续做敏感性扫描）
    // 诊断：`ASG_SHADOW_BIAS=<值>` 覆盖深度偏移，用来判定"两趟深度差"的量级
    // （差得小 ⇒ bias 不够；差得大 ⇒ 两趟的几何/投影不一致）。
    if (const char* bias_env = std::getenv("ASG_SHADOW_BIAS"); bias_env != nullptr)
    {
        values[17] = static_cast<float>(std::atof(bias_env));
    }
    // 占位图（8×8，关闭档）⇒ enabled=0：PS 里立即返回 1.0，画面逐位不变。
    values[18] = (size_ > 8u) ? 1.0f : 0.0f;          // enabled
    values[19] = (std::getenv("ASG_SHADOW_DEBUG") != nullptr) ? 1.0f : 0.0f; // w = 调试可视化开关

    // 哨兵（`ASG_SHADOW_SENTINEL=1`）：写入四个**互不相同**的已知值，用来判定
    // shader 侧读到的 `.x/.y/.z/.w` 究竟对应内存里的哪几个 float（验证偏移/打包）。
    if (std::getenv("ASG_SHADOW_SENTINEL") != nullptr)
    {
        // 整块填同一常数：只要 shader 真的读这块缓冲，**任何**元素都应变成 0.125。
        // 若读回仍是 CPU 侧算出的 11.42/0.5 之类 ⇒ 说明 shader 读的是**另一块**缓冲。
        for (int i = 0; i < 19; ++i) // 保留 values[19] = 调试开关，否则调试分支不生效
        {
            values[i] = 0.125f;
        }
    }
    context->UpdateBuffer(frame_buffer_, 0, sizeof(values), values,
                          RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
}

void ShadowMap::transition_to_readable(IDeviceContext* context)
{
    if (context == nullptr || texture_ == nullptr)
    {
        return;
    }
    StateTransitionDesc desc{};
    desc.pResource = texture_;
    desc.OldState = RESOURCE_STATE_UNKNOWN; // 强制转换（不猜旧状态）
    desc.NewState = RESOURCE_STATE_SHADER_RESOURCE;
    desc.Flags = STATE_TRANSITION_FLAG_UPDATE_STATE;
    context->TransitionResourceStates(1, &desc);
}

bool ShadowMap::read_depth(IDeviceContext* context, std::vector<float>& out)
{
    if (context == nullptr || texture_ == nullptr || mvp_buffer_device_ == nullptr || size_ == 0u)
    {
        return false;
    }

    TextureDesc staging_desc;
    staging_desc.Name = "asg.shadow.readback";
    staging_desc.Type = RESOURCE_DIM_TEX_2D;
    staging_desc.Width = size_;
    staging_desc.Height = size_;
    staging_desc.MipLevels = 1;
    staging_desc.Format = TEX_FORMAT_D32_FLOAT;
    staging_desc.Usage = USAGE_STAGING;
    staging_desc.CPUAccessFlags = CPU_ACCESS_READ;
    RefCntAutoPtr<ITexture> staging;
    mvp_buffer_device_->CreateTexture(staging_desc, nullptr, &staging);
    if (staging == nullptr)
    {
        return false;
    }

    CopyTextureAttribs copy;
    copy.pSrcTexture = texture_;
    copy.pDstTexture = staging;
    copy.SrcTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
    copy.DstTextureTransitionMode = RESOURCE_STATE_TRANSITION_MODE_TRANSITION;
    context->CopyTexture(copy);
    context->WaitForIdle();

    MappedTextureSubresource mapped;
    context->MapTextureSubresource(staging, 0, 0, MAP_READ, MAP_FLAG_NONE, nullptr, mapped);
    if (mapped.pData == nullptr)
    {
        return false;
    }
    out.resize(static_cast<std::size_t>(size_) * size_);
    const auto* base = static_cast<const std::uint8_t*>(mapped.pData);
    for (std::uint32_t row = 0; row < size_; ++row)
    {
        std::memcpy(out.data() + static_cast<std::size_t>(row) * size_,
                    base + static_cast<std::size_t>(row) * mapped.Stride,
                    static_cast<std::size_t>(size_) * sizeof(float));
    }
    context->UnmapTextureSubresource(staging, 0, 0);
    return true;
}

void ShadowMap::update_object_mvp(IDeviceContext* context, const float* mvps, std::uint32_t count)
{
    if (context == nullptr || mvp_buffer_ == nullptr || mvps == nullptr || count == 0u)
    {
        return;
    }
    // 容量不足就重建（数量多于上一帧）。
    if (count > capacity_)
    {
        capacity_ = count * 2;
        mvp_buffer_.Release();
        BufferDesc bd;
        bd.Name = "asg.shadow.object_mvp";
        bd.Size = static_cast<Uint64>(capacity_) * k_shadow_mvp_bytes;
        bd.Usage = USAGE_DYNAMIC;
        bd.BindFlags = BIND_UNIFORM_BUFFER;
        bd.CPUAccessFlags = CPU_ACCESS_WRITE;
        auto* device = mvp_buffer_device_;
        if (device == nullptr)
        {
            capacity_ = 0;
            return;
        }
        device->CreateBuffer(bd, nullptr, &mvp_buffer_);
        if (mvp_buffer_ == nullptr)
        {
            capacity_ = 0;
            return;
        }
        if (auto* var = srb_->GetVariableByName(SHADER_TYPE_VERTEX, "ObjectMvp"))
        {
            var->SetBufferRange(mvp_buffer_, 0, k_shadow_mvp_bytes);
        }
    }

    void* mapped = nullptr;
    context->MapBuffer(mvp_buffer_, MAP_WRITE, MAP_FLAG_DISCARD, mapped);
    if (mapped == nullptr)
    {
        return;
    }
    std::memcpy(mapped, mvps, static_cast<std::size_t>(count) * k_shadow_mvp_bytes);
    context->UnmapBuffer(mvp_buffer_, MAP_WRITE);
}

} // namespace backend
} // namespace asg
