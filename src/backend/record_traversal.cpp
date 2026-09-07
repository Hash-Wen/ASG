// RecordTraversal 实现：遍历场景收集 Geometry 分离数组，建 DG 缓冲/纹理，
// 提交 DrawIndexed（对齐 VSG vsg::RecordTraversal，PLS 决策 D3 砍 Command 体系）。

#include <pls/backend/record_traversal.h>

#include <pls/app/camera.h>
#include <pls/app/view.h>
#include <pls/core/visitor.h>
#include <pls/io/logger.h>
#include <pls/maths/mat4.h>
#include <pls/maths/vec2.h>
#include <pls/maths/vec3.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>
#include <pls/nodes/node.h>

#include "dg_context.h"
#include "Graphics/GraphicsEngine/interface/Sampler.h"
#include "Graphics/GraphicsEngine/interface/Shader.h"
#include "Graphics/GraphicsTools/interface/MapHelper.hpp"

#include <cassert>
#include <cstdint>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

namespace pls
{

namespace
{
using namespace Diligent;

// 清屏颜色（深蓝灰）。
constexpr float k_clear_color[] = {0.1f, 0.15f, 0.3f, 1.0f};

// interleaved 顶点布局常量：pos+uv+color 打包为单 vertex buffer（对齐 DG 官方 Tutorial03
// 的单缓冲交错布局，绕开 DG GL 后端多 BufferSlot attribute 绑定 bug）。stride 与各
// attribute offset 在 create_pipeline_resources（PSO InputLayout）与
// ensure_interleaved_buffer（打包）两处共用，不得漂移。
constexpr Diligent::Uint32 k_vertex_stride = 32; // 12(pos) + 8(uv) + 12(color)
constexpr Diligent::Uint32 k_pos_offset = 0;
constexpr Diligent::Uint32 k_uv_offset = 12;
constexpr Diligent::Uint32 k_color_offset = 20;

// 顶点着色器：MVP 变换 + 透传 UV/颜色。顶点属性语义用 Diligent 约定的 ATTRIB0/1/2，
// 与 InputLayout 的 InputIndex 一一对应（position/uv/color）。
const char* k_vertex_shader_source = R"(
cbuffer SceneAttribs
{
    float4x4 g_mvp;
};

struct VSInput
{
    float3 pos   : ATTRIB0;
    float2 uv    : ATTRIB1;
    float3 color : ATTRIB2;
};

struct PSInput
{
    float4 pos   : SV_Position;
    float2 uv    : TEXCOORD0;
    float3 color : COLOR0;
};

// 参数名避免用 input/output：Diligent HLSL→GLSL 转换会保留原名，
// 而二者是 GLSL 保留字（reserved for future use），GLSLang 编译会报语法错误。
//
// MVP 乘法约定：CPU 侧 mat4 为列主序，shader 用「矩阵 × 列向量」
// mul(g_mvp, pos)，匹配 column-major 存储（对齐 omni-engine 能跑通的写法）。
void main(in VSInput vs_input, out PSInput ps_output)
{
    ps_output.pos   = mul(g_mvp, float4(vs_input.pos, 1.0));
    ps_output.uv    = vs_input.uv;
    ps_output.color = vs_input.color;
}
)";

// 像素着色器：采样纹理并乘顶点颜色（无纹理几何经白色 1×1 兜底，等价于纯色输出）。
const char* k_pixel_shader_source = R"(
Texture2D    g_tex;
SamplerState g_tex_sampler;

struct PSInput
{
    float4 pos   : SV_Position;
    float2 uv    : TEXCOORD0;
    float3 color : COLOR0;
};

void main(in PSInput ps_input, out float4 out_color : SV_Target)
{
    out_color = g_tex.Sample(g_tex_sampler, ps_input.uv) * float4(ps_input.color, 1.0);
}
)";

// 原生 GLSL 着色器源（仅 OpenGL 后端使用）：显式 layout(location=0/1/2) 绑定顶点属性，
// 绕开 DG 的 HLSL→GLSL 语义映射（多 attribute 场景下 DG GL 端会把 position 当作 uv 采样，
// 导致 model_viewer -m gl 贴图被压成竖条纹）。写法对齐 DG 官方 GLSL 示例
//（Tutorials/Tutorial24_VRS/assets/CubeFDM_*.glsl）：#version + layout(std140) uniform
// block + 显式 location 的 in/out + combined sampler。
const char* k_glsl_vertex_shader_source = R"(
layout(std140) uniform SceneAttribs
{
    mat4 g_mvp;
};

layout(location=0) in vec3 in_pos;
layout(location=1) in vec2 in_uv;
layout(location=2) in vec3 in_color;

// DG 使用 separable shader objects，GLSL 顶点着色器写 gl_Position 前必须显式
// 重声明 gl_PerVertex 内置块（否则链接报 C7592）。
out gl_PerVertex
{
    vec4 gl_Position;
};

layout(location=0) out vec2 out_uv;
layout(location=1) out vec3 out_color;

void main()
{
    gl_Position = g_mvp * vec4(in_pos, 1.0);
    out_uv      = in_uv;
    out_color   = in_color;
}
)";

const char* k_glsl_pixel_shader_source = R"(
uniform sampler2D g_tex;

layout(location=0) in vec2 in_uv;
layout(location=1) in vec3 in_color;

layout(location=0) out vec4 out_color;

void main()
{
    out_color = texture(g_tex, in_uv) * vec4(in_color, 1.0);
}
)";

// 按数据指针缓存一个 DG 缓冲 + 容量 + 修改计数（数据未变时复用，避免每帧重建）。
struct CachedBuffer
{
    RefCntAutoPtr<IBuffer> buffer;
    Uint64 capacity = 0;
    uint32_t modified = ~0u;
};

// 场景遍历器：收集所有 Geometry，交给资源装配回调处理（绘制命令的发起端）。
class GeometryCollector : public Visitor
{
public:
    // 每遇到一个 Geometry 回调（参数为引用，生命周期持续到遍历结束）。
    using Handler = void (*)(Geometry&, void*);
    Handler handler = nullptr;
    void* user = nullptr;

    void apply(Group& group) override
    {
        for (const auto& child : group.children())
        {
            if (child)
            {
                child->accept(*this);
            }
        }
    }

    void apply(View& view) override
    {
        // View 继承 Group，双重派发会精确分发到 apply(View&)；转调 Group 逻辑。
        apply(static_cast<Group&>(view));
    }

    void apply(Geometry& geometry) override
    {
        if (handler)
        {
            handler(geometry, user);
        }
    }
};

} // namespace

struct RecordTraversal::Impl
{
    // DG 设备/上下文/交换链：生命周期归 RenderEngine（经 DgContext 传入，观察不持有），
    // 用裸指针避免与 RenderEngine 的 RefCntAutoPtr double-free。
    IRenderDevice* device = nullptr;
    IDeviceContext* context = nullptr;
    ISwapChain* swap_chain = nullptr;
    // Present 的 SyncInterval（1 = 等 vsync，0 = 立即呈现）。
    Uint32 sync_interval = 1;

    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IBuffer> mvp_buffer;

    // per-texture SRB：DG 要求每 draw 切换不同纹理时用独立 SRB——单 SRB 反复 Set 纹理
    //（DYNAMIC 走 BindDynamicBuffers 只更新 uniform buffer；MUTABLE+ALLOW_OVERWRITE 覆盖后
    // Commit 仍不标 stale）在 GL 后端都不会重绑纹理 → 多 mesh 全采样同一张贴图（model_viewer
    // -m gl 竖纹/错贴图根因）。MVP 为 DYNAMIC per-SRB，每帧 record() 对所有 SRB 的 mvp_var
    // Set 同一 mvp_buffer；纹理变量 MUTABLE，SRB 创建时一次性绑定，之后不可改。
    struct TextureSrb
    {
        RefCntAutoPtr<IShaderResourceBinding> srb;
        IShaderResourceVariable* mvp_var = nullptr; // DYNAMIC，每帧 Set mvp_buffer
    };
    std::map<ITextureView*, TextureSrb> texture_srbs;

    // 无纹理几何兜底：1×1 白纹理的默认 shader resource view。
    RefCntAutoPtr<ITextureView> white_texture_view;

    // interleaved 顶点缓冲缓存：per geometry（按 vertex_array 指针）一个打包 pos+uv+color
    // 的 IMMUTABLE 缓冲。无 UV/无颜色的几何在打包时填 0/白兜底，不再需要独立 fallback 缓冲。
    std::map<const void*, CachedBuffer> vertex_buffers;

    // 按数据指针缓存各几何的索引缓冲（有索引时）。
    std::map<const void*, CachedBuffer> index_buffers;

    // 组装并缓存 interleaved 顶点缓冲（pos+uv+color 单 buffer，对齐 DG 官方 Tutorial03 的
    // 单缓冲交错顶点布局）。绕开 DG GL 后端对「多 BufferSlot + 多 vertex buffer」attribute
    // 绑定错位的 bug（model_viewer -m gl 贴图竖条，见 docs/gl_mvp_ubo_bug_log.md §8.1）。
    // 顶点格式：pos vec3(offset0,12B) + uv vec2(offset12,8B) + color vec3(offset20,12B)，
    // stride = k_vertex_stride(32)。
    bool ensure_interleaved_buffer(Geometry& geometry, RefCntAutoPtr<IBuffer>& out_buffer)
    {
        Data* pos = geometry.vertex_array.get();
        if (pos == nullptr || !pos->data_available())
        {
            return false;
        }

        auto& cached = vertex_buffers[pos];

        // 数据视为静态（DataVariance::StaticData），首次创建后永久复用。
        if (!cached.buffer)
        {
            const auto count = static_cast<size_t>(pos->value_count());
            std::vector<std::uint8_t> packed(count * k_vertex_stride);

            const auto* pos_ptr = static_cast<const std::uint8_t*>(pos->data_pointer());
            const auto pos_esz = pos->value_size(); // 期望 12（vec3）

            Data* uv = geometry.tex_coord_array.get();
            const auto* uv_ptr = (uv != nullptr && uv->data_available())
                ? static_cast<const std::uint8_t*>(uv->data_pointer())
                : nullptr;
            const auto uv_esz = uv_ptr ? uv->value_size() : 0u; // 期望 8（vec2）

            Data* col = geometry.color_array.get();
            const auto* col_ptr = (col != nullptr && col->data_available())
                ? static_cast<const std::uint8_t*>(col->data_pointer())
                : nullptr;
            const auto col_esz = col_ptr ? col->value_size() : 0u; // 期望 12（vec3）

            const float white[3] = {1.0f, 1.0f, 1.0f};

            for (size_t i = 0; i < count; ++i)
            {
                std::uint8_t* dst = packed.data() + i * k_vertex_stride;
                std::memcpy(dst + k_pos_offset, pos_ptr + i * pos_esz, sizeof(float) * 3);
                if (uv_ptr)
                {
                    std::memcpy(dst + k_uv_offset, uv_ptr + i * uv_esz, sizeof(float) * 2);
                }
                else
                {
                    std::memset(dst + k_uv_offset, 0, sizeof(float) * 2);
                }
                if (col_ptr)
                {
                    std::memcpy(dst + k_color_offset, col_ptr + i * col_esz, sizeof(float) * 3);
                }
                else
                {
                    std::memcpy(dst + k_color_offset, white, sizeof(float) * 3);
                }
            }

            BufferDesc bd;
            bd.Name = "InterleavedVertexBuffer";
            bd.Size = static_cast<Uint64>(packed.size());
            bd.Usage = USAGE_IMMUTABLE;
            bd.BindFlags = BIND_VERTEX_BUFFER;
            BufferData init_data;
            init_data.pData = packed.data();
            init_data.DataSize = bd.Size;

            RefCntAutoPtr<IBuffer> new_buffer;
            device->CreateBuffer(bd, &init_data, &new_buffer);
            if (!new_buffer)
            {
                return false;
            }
            cached.buffer = std::move(new_buffer);
            cached.capacity = bd.Size;
        }
        out_buffer = cached.buffer;
        return true;
    }

    // 按数据指针缓存纹理 view（Image 未变时复用）。
    std::map<const void*, RefCntAutoPtr<ITextureView>> texture_views;

    // OpenGL 后端使用原生 GLSL 着色器源（显式 attribute location），见 DgContext::is_gl。
    bool use_glsl = false;

    bool initialized = false;

    // 确保 DG 缓冲与当前数据匹配，返回是否成功。
    // 用 Data::get_modified_count 判断数据是否变化（_modified_count 为 Data 的
    // protected 成员，backend 不可直接访问，走公共接口）。
    //
    // 重要：D3D12 下 DG 要求每帧的动态缓冲首次使用前必须 Map（DvpVerifyDynamicAllocation
    // 断言）。为避开此约束，本阶段 Geometry 数据视为静态（viewer/C5 棋盘格场景均为
    // DataVariance::StaticData），使用 USAGE_IMMUTABLE：创建时一次性上传初始数据，
    // 之后不可再 Map，永久复用——既符合 DG 语义，也避免每帧 Map 开销。MVP uniform
    // 缓冲仍为 DYNAMIC，每帧在 record() 中 Map DISCARD（动态数据路径独立处理）。
    //
    // USAGE_IMMUTABLE 要求初始数据大小必须等于缓冲大小（ValidateBufferInitData：
    // "DataSize must be larger than the buffer size"），故缓冲大小精确等于当前数据
    // 大小（不做向上取整）；数据变化（modified 变）时重建为新大小。
    bool ensure_cached_buffer(const char* name, const Data* data, CachedBuffer& cached,
                              BIND_FLAGS bind_flags, Uint64 element_size)
    {
        ModifiedCount mc_state;
        mc_state.count = cached.modified;
        const bool changed = data->get_modified_count(mc_state);
        if (!cached.buffer || changed)
        {
            const Uint64 data_size = data->data_size();
            BufferDesc bd;
            bd.Name = name;
            bd.Size = data_size; // IMMUTABLE：缓冲大小必须等于初始数据大小
            bd.Usage = USAGE_IMMUTABLE;
            bd.BindFlags = bind_flags;

            // 用 BufferData 在创建时上传初始数据（DG D3D12 推荐方式）。
            BufferData init_data;
            init_data.pData = data->data_pointer();
            init_data.DataSize = data_size;

            RefCntAutoPtr<IBuffer> new_buffer;
            device->CreateBuffer(bd, &init_data, &new_buffer);
            if (!new_buffer)
            {
                return false;
            }
            cached.buffer = std::move(new_buffer);
            cached.capacity = data_size;
            cached.modified = mc_state.count;
        }
        return true;
    }

    // 建/复用 DG 纹理 view（Image → ITexture → ITextureView）。
    // 采样器经 PSO immutable sampler 烘焙（见 create_pipeline_resources），本阶段统一
    // 默认线性采样。Sampler 多样式渲染（不同采样参数）回补触发：需按采样参数生成多个
    // PSO 或改用非 combined 绑定（见 16_backend_mapping C4 说明）。
    bool ensure_texture(Geometry& geometry, RefCntAutoPtr<ITextureView>& out_texture_view)
    {
        // 纹理：image 为空时用白色 1×1 兜底 view。
        Data* pixel = geometry.image ? geometry.image->data.get() : nullptr;
        if (!pixel || !pixel->data_available())
        {
            out_texture_view = white_texture_view;
            return true;
        }

        auto it = texture_views.find(pixel);
        if (it != texture_views.end())
        {
            out_texture_view = it->second;
            return true;
        }

        // 由 data 的 properties.format（VkFormat 数值）映射 DG TEXTURE_FORMAT。
        // C5 棋盘格/示例统一用 RGBA8_UNORM（format=37），其余格式暂按 RGBA8 处理
        // （本阶段只做最简支持，格式丰富化留后续）。
        const uint32_t width = pixel->width();
        const uint32_t height = pixel->height();

        TextureDesc td;
        td.Name = "GeometryTexture";
        td.Type = RESOURCE_DIM_TEX_2D;
        td.Width = width ? width : 1;
        td.Height = height ? height : 1;
        td.ArraySize = 1;
        // [mipmap] 显式只建 base level。此前不设 MipLevels → DG 自动分配完整 mip 链
        // （512→1 共 10 级），但初始化数据只有 level 0，其余 level 是未初始化内存。
        // DG GL sampler 把 MinFilter 强制组合成 mipmap 变体（GL_LINEAR_MIPMAP_LINEAR），
        // 模型远离相机触发 minification 时 GL 采样垃圾 mip level → 贴图花屏/竖纹
        // （VK 采样路径宽松未暴露）。MipLevels=1 后采样必然退化到 base level。
        td.MipLevels = 1;
        // [色彩管理] 纹理格式标 sRGB：交换链已是 sRGB surface（见 render_engine.cpp），
        // 若纹理仍为 UNORM，采样得到的是 sRGB-encoded 值，输出到 sRGB surface 会被硬件
        // 再 encode 一次 → 双重 gamma → 贴图泛白（model_viewer 全后端对比 MeshLab 偏亮）。
        // 标 sRGB 后采样器自动 decode 回线性，再经 sRGB surface encode 还原，颜色正确。
        td.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
        td.BindFlags = BIND_SHADER_RESOURCE;

        TextureData tex_data;
        TextureSubResData sub_res;
        sub_res.pData = pixel->data_pointer();
        // DG TextureSubResData.Stride 是 row pitch（一行像素的字节数），不是 element stride。
        // pixel->stride() 是元素间字节步长（Array2D<ubvec4> = sizeof(ubvec4)=4），
        // 与 DG 期望的 "width × pixel_size" 不一致——Vulkan 后端会断言 "stride is too small"。
        // 行主序连续存储的 2D 数据，row pitch = width × pixel_size。
        sub_res.Stride = static_cast<Uint64>(width) * static_cast<Uint64>(pixel->value_size());
        tex_data.NumSubresources = 1;
        tex_data.pSubResources = &sub_res;

        RefCntAutoPtr<ITexture> tex;
        device->CreateTexture(td, &tex_data, &tex);
        if (!tex)
        {
            return false;
        }
        RefCntAutoPtr<ITextureView> view(tex->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        if (!view)
        {
            return false;
        }
        out_texture_view = view;
        texture_views[pixel] = view;
        return true;
    }

    // 惰性初始化：创建统一纹理管线的 PSO、SRB、MVP 缓冲、白色 1×1 兜底纹理与
    // 默认线性采样器。首次 record() 时调用（依赖交换链已建好，取其颜色格式）。
    bool create_pipeline_resources()
    {
        // 幂等保护：仅当所有关键资源都创建成功才直接返回。若中途失败（pso 已建但
        // mvp_buffer/white_texture_view 缺失），必须释放全部资源重试，否则幂等保护会因
        // pso 非空直接 return，导致 draw_geometry 用空指针崩溃或无法绘制（GL 下三角形不显示）。
        // per-texture SRB 由 ensure_srb 延迟创建，不在此幂等范围。
        if (pso && mvp_buffer && white_texture_view)
        {
            return true;
        }
        pso.Release();
        mvp_buffer.Release();
        white_texture_view.Release();
        texture_srbs.clear();

        // 顶点着色器：非 GL 后端用 HLSL（DG 转译到各后端）；GL 后端用原生 GLSL
        //（显式 attribute location），绕开 DG HLSL→GLSL 语义映射 bug。
        ShaderCreateInfo vs_ci;
        vs_ci.SourceLanguage = use_glsl ? SHADER_SOURCE_LANGUAGE_GLSL : SHADER_SOURCE_LANGUAGE_HLSL;
        vs_ci.Desc.Name = use_glsl ? "RecordTraversal VS (GLSL)" : "RecordTraversal VS";
        vs_ci.Desc.ShaderType = SHADER_TYPE_VERTEX;
        vs_ci.Desc.UseCombinedTextureSamplers = True; // combined sampler（GL 后端要求）
        vs_ci.Source = use_glsl ? k_glsl_vertex_shader_source : k_vertex_shader_source;
        vs_ci.EntryPoint = "main";
        RefCntAutoPtr<IShader> vs;
        device->CreateShader(vs_ci, &vs);
        if (!vs)
        {
            pls::error("[record] CreateShader(VS) failed");
            return false;
        }

        // 像素着色器：同 VS，GL 后端用原生 GLSL 源。
        ShaderCreateInfo ps_ci;
        ps_ci.SourceLanguage = use_glsl ? SHADER_SOURCE_LANGUAGE_GLSL : SHADER_SOURCE_LANGUAGE_HLSL;
        ps_ci.Desc.Name = use_glsl ? "RecordTraversal PS (GLSL)" : "RecordTraversal PS";
        ps_ci.Desc.ShaderType = SHADER_TYPE_PIXEL;
        ps_ci.Desc.UseCombinedTextureSamplers = True;
        ps_ci.Source = use_glsl ? k_glsl_pixel_shader_source : k_pixel_shader_source;
        ps_ci.EntryPoint = "main";
        RefCntAutoPtr<IShader> ps;
        device->CreateShader(ps_ci, &ps);
        if (!ps)
        {
            pls::error("[record] CreateShader(PS) failed");
            return false;
        }

        // interleaved 输入布局：单 vertex buffer（BufferSlot=0）+ DG AUTO offset/stride。
        // 完全对齐 DG 官方 Tutorial03 写法（官方 LayoutElement 只给前 5 参，offset/stride
        // 用 LAYOUT_ELEMENT_AUTO_*，由 DG 按紧凑交错布局自动计算；显式 stride/offset 在
        // DG GL 后端可能计算/绑定错位——model_viewer -m gl 贴图竖条）。打包数据严格紧凑
        //（pos+uv+color，无 padding），AUTO 自动得 stride=32、offset=0/12/20，与
        // ensure_interleaved_buffer 一致。
        const LayoutElement layout_elements[] = {
            LayoutElement{0, 0, 3, VT_FLOAT32, False},
            LayoutElement{1, 0, 2, VT_FLOAT32, False},
            LayoutElement{2, 0, 3, VT_FLOAT32, False},
        };

        // 资源变量：
        //   - MVP（SceneAttribs，DYNAMIC）：每帧 Map DISCARD 更新 buffer 内容后，record()
        //     遍历所有 per-texture SRB 重新 Set buffer 指针（此前用 STATIC 在 VK 后端与
        //     每帧 Map 配合读取不到最新内容，改 DYNAMIC 后正常）。
        //   - g_tex（MUTABLE）：per-texture SRB 创建时一次性绑定（见 texture_srbs / ensure_srb）。
        //     修复（2026-09）：DYNAMIC 纹理变量在 GL 后端每 draw 改绑不生效（Commit 只走
        //     BindDynamicBuffers 更新 uniform buffer，纹理仅在 SRB stale 时经 BindResources
        //     绑定），导致多 mesh 全采样第一张贴图（model_viewer -m gl 竖纹/错贴图）。
        //     改用每纹理独立 SRB：每个 SRB 首次 commit 触发 BindResources 绑定各自纹理。
        const ShaderResourceVariableDesc variables[] = {
            {SHADER_TYPE_VERTEX, "SceneAttribs", SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
            {SHADER_TYPE_PIXEL, "g_tex", SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        };

        // 默认线性采样器：immutable，烘焙进 PSO。combined sampler 模式下
        // SamplerOrTextureName 填纹理变量名（"g_tex"），DG 自动关联 HLSL 里的
        // SamplerState g_tex_sampler。
        SamplerDesc linear_sampler_desc;
        linear_sampler_desc.MinFilter = FILTER_TYPE_LINEAR;
        linear_sampler_desc.MagFilter = FILTER_TYPE_LINEAR;
        linear_sampler_desc.MipFilter = FILTER_TYPE_LINEAR;
        linear_sampler_desc.AddressU = TEXTURE_ADDRESS_CLAMP;
        linear_sampler_desc.AddressV = TEXTURE_ADDRESS_CLAMP;
        linear_sampler_desc.AddressW = TEXTURE_ADDRESS_CLAMP;
        const ImmutableSamplerDesc immutable_samplers[] = {
            {SHADER_TYPE_PIXEL, "g_tex", linear_sampler_desc},
        };

        GraphicsPipelineStateCreateInfo pso_ci;
        pso_ci.PSODesc.Name = "RecordTraversal PSO";
        pso_ci.PSODesc.ResourceLayout.Variables = variables;
        pso_ci.PSODesc.ResourceLayout.NumVariables = 2;
        pso_ci.PSODesc.ResourceLayout.ImmutableSamplers = immutable_samplers;
        pso_ci.PSODesc.ResourceLayout.NumImmutableSamplers = 1;
        pso_ci.GraphicsPipeline.NumRenderTargets = 1;
        pso_ci.GraphicsPipeline.RTVFormats[0] = swap_chain->GetDesc().ColorBufferFormat;
        // DSVFormat 对齐 gl_minimal（GL 下可显示）：用交换链的深度格式而非 UNKNOWN。
        pso_ci.GraphicsPipeline.DSVFormat = swap_chain->GetDesc().DepthBufferFormat;
        pso_ci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        pso_ci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
        // 启用深度测试。PLS 用反深度投影（near→1.0, far→0.0，见 transform.h perspective），
        // 故：
        //   - DepthFunc 用 GREATER（片段深度 > 缓冲深度才通过，近处深度值更大）；
        //   - 清除深度用 0.0（最远），见 record() 的 ClearDepthStencil。
        // 启用深度测试。PLS 用反深度投影（near→1.0, far→0.0，见 transform.h perspective），
        // 故 DepthFunc=GREATER、清除深度用 0.0（最远，见 record() 的 ClearDepthStencil）。
        pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = True;
        pso_ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = True;
        pso_ci.GraphicsPipeline.DepthStencilDesc.DepthFunc = COMPARISON_FUNC_GREATER;
        pso_ci.GraphicsPipeline.InputLayout =
            InputLayoutDesc{layout_elements, sizeof(layout_elements) / sizeof(layout_elements[0])};
        pso_ci.pVS = vs;
        pso_ci.pPS = ps;
        // 用局部变量接收 out 指针，避免 MSVC 对「条件始终为 true」的误报
        //（它未跟踪 CreateGraphicsPipelineState 通过 &pso 赋值）。
        RefCntAutoPtr<IPipelineState> new_pso;
        device->CreateGraphicsPipelineState(pso_ci, &new_pso);
        if (!new_pso)
        {
            pls::error("[record] CreateGraphicsPipelineState failed");
            return false;
        }
        pso = std::move(new_pso);

        // MVP uniform 缓冲（16 个 float = 64 字节，每帧 Map DISCARD 更新）。
        BufferDesc mvp_bd;
        mvp_bd.Name = "MVP";
        mvp_bd.Size = 16 * sizeof(float);
        mvp_bd.Usage = USAGE_DYNAMIC;
        mvp_bd.BindFlags = BIND_UNIFORM_BUFFER;
        mvp_bd.CPUAccessFlags = CPU_ACCESS_WRITE;
        device->CreateBuffer(mvp_bd, nullptr, &mvp_buffer);
        if (!mvp_buffer)
        {
            return false;
        }

        // 白色 1×1 兜底纹理（RGBA 全 1），取其默认 SRV 供 shader 绑定。
        // 格式标 sRGB：全白 decode 后仍为 1.0，与真实纹理统一线性工作流（无副作用）。
        // 注：per-texture SRB 不再在这里创建——由 ensure_srb 按纹理延迟创建并缓存。
        {
            const uint8_t white_pixel[4] = {255, 255, 255, 255};
            TextureDesc td;
            td.Name = "WhiteTexture";
            td.Type = RESOURCE_DIM_TEX_2D;
            td.Width = 1;
            td.Height = 1;
            td.ArraySize = 1;
            td.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
            td.BindFlags = BIND_SHADER_RESOURCE;
            TextureData tex_data;
            TextureSubResData sub_res;
            sub_res.pData = white_pixel;
            sub_res.Stride = 4;
            tex_data.NumSubresources = 1;
            tex_data.pSubResources = &sub_res;
            RefCntAutoPtr<ITexture> white_tex;
            device->CreateTexture(td, &tex_data, &white_tex);
            if (!white_tex)
            {
                return false;
            }
            white_texture_view = white_tex->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
            if (!white_texture_view)
            {
                return false;
            }
        }

        return true;
    }

    // 取 tex_view 对应的 SRB（per-texture 缓存，每纹理一个独立 SRB）。创建时绑定：
    //   - SceneAttribs（MVP，DYNAMIC）：Set mvp_buffer（内容每帧 record() Map 更新，
    //     record() 遍历所有 SRB 重新 Set 同一 buffer 指针）；
    //   - g_tex（MUTABLE）：Set tex_view，一次性绑定，之后不可改。
    // 修复（2026-09）GL 多纹理不切换：每个 SRB 首次 Commit 才触发 DG GL 端 BindResources
    // 绑定纹理；每 draw 用对应 SRB，保证各自纹理正确提交。
    bool ensure_srb(ITextureView* tex_view, RefCntAutoPtr<IShaderResourceBinding>& out_srb)
    {
        auto it = texture_srbs.find(tex_view);
        if (it != texture_srbs.end())
        {
            out_srb = it->second.srb;
            return true;
        }
        TextureSrb ts;
        pso->CreateShaderResourceBinding(&ts.srb, true);
        if (!ts.srb)
        {
            return false;
        }
        ts.mvp_var = ts.srb->GetVariableByName(SHADER_TYPE_VERTEX, "SceneAttribs");
        IShaderResourceVariable* tex_v = ts.srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_tex");
        if (ts.mvp_var == nullptr || tex_v == nullptr)
        {
            return false;
        }
        ts.mvp_var->Set(mvp_buffer);
        tex_v->Set(tex_view);
        texture_srbs[tex_view] = std::move(ts);
        out_srb = texture_srbs[tex_view].srb;
        return true;
    }

    // 处理单个 Geometry：打包 interleaved 顶点缓冲 + 绑定纹理，DrawIndexed（有索引）或 Draw。
    bool draw_geometry(Geometry& geometry)
    {
        if (!geometry.vertex_array || !geometry.vertex_array->data_available())
        {
            return true; // 无顶点则跳过
        }
        const auto vertex_count = geometry.vertex_array->value_count();

        // interleaved 顶点缓冲（pos+uv+color 单 buffer，stride=32），按顶点数组缓存一次。
        RefCntAutoPtr<IBuffer> vertex_buffer;
        if (!ensure_interleaved_buffer(geometry, vertex_buffer))
        {
            return false;
        }

        // 绑定纹理 view（无纹理几何经白色 1×1 兜底）。
        RefCntAutoPtr<ITextureView> tex_view;
        if (!ensure_texture(geometry, tex_view))
        {
            return false;
        }
        // per-texture SRB：取 tex_view 对应的独立 SRB（缓存在 ensure_srb 内），Commit 该
        // SRB 触发 DG GL 端 BindResources 绑定其固定纹理。注：DG v2.5.6 GL 后端按 draw
        // 切换纹理存在缺陷（多 mesh 全采样同一张贴图），见 docs/gl_mvp_ubo_bug_log.md §8.3；
        // per-texture SRB 是 DG 标准多纹理架构，VK/D3D 后端正常受益。
        RefCntAutoPtr<IShaderResourceBinding> srb;
        if (!ensure_srb(tex_view, srb))
        {
            return false;
        }
        context->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

        // 提交后再绑定单一 interleaved 顶点缓冲（对齐 DG 官方 Tutorial03 单缓冲写法）。
        IBuffer* vb = vertex_buffer.RawPtr();
        const Uint64 vb_offset = 0;
        context->SetVertexBuffers(0, 1, &vb, &vb_offset, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
                                  SET_VERTEX_BUFFERS_FLAG_NONE);

        // 索引缓冲（D4 提前）：有索引走 DrawIndexed，否则 Draw。
        if (geometry.indices && geometry.indices->data_available())
        {
            auto& idx_cache = index_buffers[geometry.indices.get()];
            if (!ensure_cached_buffer("IndexBuffer", geometry.indices.get(), idx_cache,
                                      BIND_INDEX_BUFFER, geometry.indices->value_size()))
            {
                return false;
            }
            context->SetIndexBuffer(idx_cache.buffer, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            DrawIndexedAttribs attribs;
            // 索引类型按实际索引元素宽度设置：UShortArray（uint16）→ VT_UINT16，
            // UIntArray（uint32）→ VT_UINT32。此前写死 VT_UINT16，但 assimp 加载的
            // 索引是 uint32（UIntArray），DG 按 uint16 错位解释索引 → 顶点乱连、
            // 模型错乱（看似共用顶点）。
            attribs.IndexType =
                geometry.indices->value_size() == sizeof(std::uint16_t) ? VT_UINT16 : VT_UINT32;
            attribs.NumIndices = static_cast<Uint32>(geometry.indices->value_count());
            context->DrawIndexed(attribs);
        }
        else
        {
            DrawAttribs attribs;
            attribs.NumVertices = static_cast<Uint32>(vertex_count);
            context->Draw(attribs);
        }
        return true;
    }
};

RecordTraversal::RecordTraversal(const DgContext& dg_context) : impl_(std::make_unique<Impl>())
{
    // 从 DgContext 取 DG 观察裸指针（生命周期归 RenderEngine，见 Impl 注释）。
    impl_->device = dg_context.device;
    impl_->context = dg_context.context;
    impl_->swap_chain = dg_context.swap_chain;
    impl_->sync_interval = dg_context.sync_interval;
    // OpenGL 后端使用原生 GLSL 着色器源（显式 attribute location）；其余后端用 HLSL
    //（DG 转译）。注：排查确认 GL 后端多纹理切换缺陷与 shader 源语言无关（HLSL/GLSL
    // 均复现），GLSL 方案保留，见 docs/gl_mvp_ubo_bug_log.md §8.3。
    impl_->use_glsl = dg_context.is_gl;
}

RecordTraversal::~RecordTraversal() = default;

void RecordTraversal::resize(int width, int height)
{
    if (impl_->initialized && impl_->swap_chain)
    {
        impl_->swap_chain->Resize(static_cast<Uint32>(width), static_cast<Uint32>(height));
    }
}

void RecordTraversal::record(const ref_ptr<View>& view)
{
    if (!impl_->device || !impl_->context || !impl_->swap_chain)
    {
        return;
    }

    // 空 view（无场景）直接返回：不初始化资源、不清屏、不 Flush。
    // 修复（2026-09）：此前 Window 构造用「空首帧清屏 + 跳过 Present」规避 DG GL 交换链被
    // Clear-only 帧破坏的问题，但空帧内 create_pipeline_resources + SetPipelineState + Flush
    // 在 GL 后端仍会破坏状态，导致后续 Draw 命令提交但像素不上屏（viewer/checker_texture
    // -m gl 只有背景）。改为：空 view 一律不做任何 GL 动作，惰性初始化推迟到首个带 view 的帧。
    if (!view)
    {
        return;
    }

    // 首帧惰性初始化 PSO/SRB/白纹理（首个带 view 的帧执行）。
    if (!impl_->initialized)
    {
        impl_->initialized = impl_->create_pipeline_resources();
        if (!impl_->initialized)
        {
            return;
        }
    }

    // 设置渲染目标并清屏。
    // 绑定 dsv 并清深度（反深度约定：清除深度用 0.0 即最远，片段深度 1.0 以 GREATER 覆盖；
    // DG 按 SetRenderTargets 的 RTV+DSV 建 FBO，PSO DSVFormat=D32 时绑空 DSV 会让 VK
    // 报 render pass 不兼容、GL 的 FBO 不完整——见 gl_minimal 注释）。
    auto* rtv = impl_->swap_chain->GetCurrentBackBufferRTV();
    auto* dsv = impl_->swap_chain->GetDepthBufferDSV();
    impl_->context->SetRenderTargets(1, &rtv, dsv, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    impl_->context->ClearRenderTarget(rtv, k_clear_color, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    if (dsv != nullptr)
    {
        impl_->context->ClearDepthStencil(dsv, CLEAR_DEPTH_FLAG, 0.0f, 0,
                                          RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    }

    // 设置全屏视口与裁剪矩形（Diligent 统一 DirectX 左上角约定）。
    const auto& sc_desc = impl_->swap_chain->GetDesc();
    Viewport viewport;
    viewport.TopLeftX = 0;
    viewport.TopLeftY = 0;
    viewport.Width = static_cast<float>(sc_desc.Width);
    viewport.Height = static_cast<float>(sc_desc.Height);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    impl_->context->SetViewports(1, &viewport, sc_desc.Width, sc_desc.Height);

    Rect scissor;
    scissor.left = 0;
    scissor.top = 0;
    scissor.right = static_cast<Int32>(sc_desc.Width);
    scissor.bottom = static_cast<Int32>(sc_desc.Height);
    impl_->context->SetScissorRects(1, &scissor, sc_desc.Width, sc_desc.Height);

    // 从 Camera 提取 MVP（列主序）：projection × view。view 为空或缺少 camera 时
    // 使用单位矩阵（仅清屏）。对齐 VSG：MVP 由 RecordTraversal 从 View 的 Camera 计算。
    // 列主序存储 + shader mul(g_mvp, pos)（列向量）匹配，无需转置。
    mat4 view_proj = mat4{};
    if (view && view->camera())
    {
        const auto& camera = view->camera();
        view_proj = camera->projection_matrix() * camera->view_transform();
    }

    // 上传 MVP（列主序 16 float，DYNAMIC 缓冲每帧 Map DISCARD）。
    // 列主序 + shader mul(g_mvp, pos)（列向量）匹配，所有后端统一不转置。
    {
        MapHelper<float> mvp(impl_->context, impl_->mvp_buffer, MAP_WRITE, MAP_FLAG_DISCARD);
        if (!mvp)
        {
            // Map 失败（GL/D3D12 等若 buffer 状态异常可能返回 null）即跳过 Draw/Present。
            pls::error("[record] MVP Map failed, record aborted");
            return;
        }
        std::memcpy(mvp, view_proj.data(), 16 * sizeof(float));
    }

    // MVP 为 DYNAMIC 变量：每帧对所有 per-texture SRB 的 mvp_var Set 同一 buffer 指针，
    // 确保各 SRB 提交时读取本帧最新内容。
    for (auto& [tex_view, ts] : impl_->texture_srbs)
    {
        if (ts.mvp_var != nullptr)
        {
            ts.mvp_var->Set(impl_->mvp_buffer);
        }
    }

    // 绑定管线。着色器资源在 draw_geometry 内按几何提交（纹理为 per-geometry 动态绑定）。
    impl_->context->SetPipelineState(impl_->pso);

    GeometryCollector collector;
    collector.handler = [](Geometry& geometry, void* user) {
        static_cast<Impl*>(user)->draw_geometry(geometry);
    };
    collector.user = impl_.get();
    if (view)
    {
        view->accept(collector);
    }

    impl_->context->Flush();

    // SyncInterval 由 vsync 决定（1 = 等垂直同步锁帧，0 = 立即呈现）。
    // Present 由 RenderEngine::render_frame 控制，便于窗口首帧跳过提交（GL 交换链
    // 在首帧仅 clear+Present 后会被破坏，导致后续 draw 全部丢弃）。
}

} // namespace pls
