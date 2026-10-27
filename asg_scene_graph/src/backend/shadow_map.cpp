#include "shadow_map.h"

#include <asg/io/logger.h> // `asg::info`（调试日志）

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
    // ⚠️ `g_light_mvp` 是 CPU 侧 `light_view_proj × world` 的**乘积矩阵**，必须用
    // `mul(v, M)`（行向量）形式：我们数学库的乘积语义与 HLSL 的 `mul(M, v)` **相反**。
    // 用错的表现：阴影图里的参考深度平面与实际存储的深度平面**不平行** ⇒ 地板上出现
    // 一整片"半空间"式假阴影（acne），且**不报错**（实测：地板自阴影占满整块）。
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

    // 逐物体 MVP 缓冲**按需创建**（见 `update_object_mvp`）：每个 draw item 一块 64B 的
    // DEFAULT 缓冲，用 `UpdateBuffer` 更新、用 `Set()` 绑定 —— 不用动态偏移（见头文件说明）。

    // 主 pass 采样用的两块帧级常量：矩阵 64B + 参数 16B（**分开建**，理由见头文件）。
    // 用 DEFAULT + UpdateBuffer 而不是 DYNAMIC + Map(DISCARD)：后者每帧换新分配，
    // 而 SRB 里的绑定仍指向旧分配 ⇒ PS 读到垃圾。DEFAULT 用法不能带 CPU 访问标志。
    BufferDesc matrix_bd;
    matrix_bd.Name = "asg.shadow.matrix";
    matrix_bd.Size = 64u;
    matrix_bd.Usage = USAGE_DEFAULT;
    matrix_bd.BindFlags = BIND_UNIFORM_BUFFER;
    device->CreateBuffer(matrix_bd, nullptr, &matrix_buffer_);

    BufferDesc params_bd;
    params_bd.Name = "asg.shadow.params_frame";
    params_bd.Size = 32u; // 2 × float4：参数 + 深度换算（GL 的 NDC z 是 [-1,1]）
    params_bd.Usage = USAGE_DEFAULT;
    params_bd.BindFlags = BIND_UNIFORM_BUFFER;
    device->CreateBuffer(params_bd, nullptr, &params_buffer_);
    if (matrix_buffer_ == nullptr || params_buffer_ == nullptr)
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

    // GL 专用：**点采样**的非比较采样器（GL 上深度图可用 `sampler2D` 直接读，然后手写比较）。
    // 用 POINT：深度格式在多数后端不支持线性过滤（LINEAR 会读回 0，实测）。
    SamplerDesc point_desc;
    point_desc.MinFilter = FILTER_TYPE_POINT;
    point_desc.MagFilter = FILTER_TYPE_POINT;
    point_desc.MipFilter = FILTER_TYPE_POINT;
    point_desc.AddressU = TEXTURE_ADDRESS_CLAMP;
    point_desc.AddressV = TEXTURE_ADDRESS_CLAMP;
    point_desc.AddressW = TEXTURE_ADDRESS_CLAMP;
    device->CreateSampler(point_desc, &point_sampler_);
    if (!cmp_sampler_)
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
    // `ObjectMvp` 的绑定发生在**每帧更新逐物体缓冲之后**（见 `update_object_mvp`）：
    // 每项一块 buffer，逐 draw 用 `Set()` 换指针，不依赖动态偏移。
    return valid();
}

void ShadowMap::update_frame_params(IDeviceContext* context, const float* light_view_proj,
                                    float world_extent)
{
    if (context == nullptr || matrix_buffer_ == nullptr || params_buffer_ == nullptr
        || light_view_proj == nullptr)
    {
        return;
    }
    // 矩阵单独一块（64B）：直接原样上传列主序 16 个 float。
    // 哨兵模式（`ASG_SHADOW_SENTINEL`）：整块填常数，验证 shader 读的确实是这块缓冲。
    float matrix_values[16] = {};
    std::memcpy(matrix_values, light_view_proj, sizeof(matrix_values));
    if (std::getenv("ASG_SHADOW_SENTINEL") != nullptr)
    {
        for (float& value : matrix_values)
        {
            value = 0.125f;
        }
    }
    context->UpdateBuffer(matrix_buffer_, 0, sizeof(matrix_values), matrix_values,
                          RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

    float values[24] = {};
    const float size_f = static_cast<float>(size_ > 0u ? size_ : 1u);
    values[16] = 1.0f / size_f;                     // texel 尺寸（UV 空间）
    // 深度偏移（**归一化光空间深度**，1.0 = 整个正交深度范围）。
    // ⚠️ 当前取值是**实测标定**出来的，不是理论值：`1.5/size`（≈0.0015）远远不够，
    // 地板会出现"整片半空间式"自阴影（acne）。实测扫描：0.002 → 大片 acne；0.01 → 仍明显；
    // **0.02 → 干净**（`--scene shadow`，1024 图，光 68° 斜射）。
    // 真正该做的是 **slope-scaled bias**（按 `1 - NdotL` 放大）+ 法线偏移按**纹素世界尺寸**给，
    // 这两条已登记为后续项；先保证"看得对"，避免用理论值硬凑。
    // 斜率的补偿在 shader 里做（DG 同款 `ComputeReceiverPlaneDepthBias`），这里只留**固定项**：
    // 约 1.5 个纹素深度，负责"同一平面上的数值抖动"。
    values[17] = 1.5f / size_f;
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
    // 实验：强制恒等换算（验证"ref 约等于真实深度的一半"是否来自这里）。
    // GL 的 NDC z ∈ [-1,1]（深度缓冲存 (z+1)/2），其它后端是 [0,1] ⇒ 采样侧要把 ref 换算。
    // ⚠️ 之前排障时这里被临时写成恒等，**忘了恢复** ⇒ GL 端影子几乎消失（实测：只剩一层浅灰）。
    const bool is_gl = mvp_buffer_device_ != nullptr
                       && mvp_buffer_device_->GetDeviceInfo().IsGLDevice();
    // CPU 对账证明：**GL 读回的深度值就等于我们算的 ndc_z**（0.5674 vs 0.5672），
    // 即 DG 在 GL 上已经把投影的 z 折成 [0,1] ⇒ 采样侧**做恒等换算**即可。
    // （之前按"GL 是 [-1,1]"推的 0.5/0.5 是多余的，会把 ref 推高 ⇒ 影子消失。）
    values[20] = 1.0f; // z_scale
    values[21] = 0.0f; // z_offset
    if (std::getenv("ASG_SHADOW_DEBUG") != nullptr)
    {
        static int logged = 0;
        if (logged == 0)
        {
            ++logged;
            asg::info("[shadow][dbg] is_gl={} z=({},{}) v_flip={}", is_gl, values[20], values[21],
                      values[23]);
        }
    }
    // PCF spread: 1 = normal 3x3, 0 = single tap (diagnostic).
    // 正交视锥的世界宽度（2r）：PS 用 `1/size × 2r` 得到**纹素的世界尺寸**，
    // 据此做"按纹素缩放的法线偏移" —— 掠射角下的自阴影只能靠这个压住（常量 bias 不够）。
    values[22] = world_extent > 0.0f ? world_extent : 1.0f;
    // **V 轴翻转方向**（按后端）：CPU 对账实测 —— 同一世界点在阴影图里的正确行，
    //   · VK / D3D11 / D3D12：`size-1-row`（即采样要 `uv.y = 0.5 - ndc.y*0.5`）；
    //   · GL：`row`（**不翻**，因为 GL 的纹理原点在左下）。
    // 用同一个公式硬套会在 GL 上采到镜像行 ⇒ 影子几乎消失（实测：只剩一层浅灰）。
    values[23] = is_gl ? 0.0f : 1.0f;

    context->UpdateBuffer(params_buffer_, 0, 8u * sizeof(float), values + 16,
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
    if (context == nullptr || mvp_buffer_device_ == nullptr || mvps == nullptr || count == 0u)
    {
        return;
    }

    // 每项一块 64B 的 DEFAULT 缓冲（首次按需创建，之后只 `UpdateBuffer`）。
    // 为什么不用"大缓冲 + 逐 draw 动态偏移"：实测偏移在本路径上不按预期生效
    //（第一个 draw 沿用上一帧最后一个偏移 ⇒ 地板拿到立方体的矩阵 ⇒ 地板整片假阴影）。
    while (mvp_buffers_.size() < count)
    {
        BufferDesc bd;
        bd.Name = "asg.shadow.object_mvp";
        bd.Size = 64u;
        bd.Usage = USAGE_DEFAULT;
        bd.BindFlags = BIND_UNIFORM_BUFFER;
        RefCntAutoPtr<IBuffer> buffer;
        mvp_buffer_device_->CreateBuffer(bd, nullptr, &buffer);
        if (buffer == nullptr)
        {
            return;
        }
        mvp_buffers_.push_back(std::move(buffer));

        // 同时给这一项建一个**独立 SRB**：`ObjectMvp` 绑到本项缓冲，`ShadowParams` 绑帧级矩阵区。
        RefCntAutoPtr<IShaderResourceBinding> item_srb;
        if (pso_ != nullptr)
        {
            pso_->CreateShaderResourceBinding(&item_srb, false);
        }
        if (item_srb == nullptr)
        {
            return;
        }
        if (auto* var = item_srb->GetVariableByName(SHADER_TYPE_VERTEX, "ObjectMvp"))
        {
            var->SetBufferRange(mvp_buffers_.back(), 0, 64);
        }
        item_srbs_.push_back(std::move(item_srb));
    }

    // `ShadowParams`（帧级矩阵）也绑到每个 item SRB 上（每次更新都重绑，指向当前矩阵缓冲）。
    for (std::size_t i = 0; i < item_srbs_.size(); ++i)
    {
        auto& item_srb = item_srbs_[i];
        if (item_srb == nullptr)
        {
            continue;
        }
        if (auto* var = item_srb->GetVariableByName(SHADER_TYPE_VERTEX, "ObjectMvp"))
        {
            // 缓冲可能在扩容时换过，这里确保指向最新的那一块。
            if (i < mvp_buffers_.size())
            {
                var->SetBufferRange(mvp_buffers_[i], 0, 64);
            }
        }
    }

    const auto* src = reinterpret_cast<const std::uint8_t*>(mvps);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        context->UpdateBuffer(mvp_buffers_[i], 0, 64u, src + static_cast<std::size_t>(i) * 64u,
                              RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }
}

} // namespace backend
} // namespace asg