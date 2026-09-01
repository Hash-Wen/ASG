// RecordTraversal 实现：遍历场景收集 Geometry 分离数组，建 DG 缓冲/纹理，
// 提交 DrawIndexed（对齐 VSG vsg::RecordTraversal，PLS 决策 D3 砍 Command 体系）。

#include <pls/backend/record_traversal.h>

#include <pls/app/camera.h>
#include <pls/app/view.h>
#include <pls/core/visitor.h>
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
// 此前用行向量 mul(pos, g_mvp) 与列主序存储不匹配，导致矩阵被「转置解释」，
// 单位矩阵对称不受影响、真实透视 MVP 非对称则三角形消失/错位。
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

    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    RefCntAutoPtr<IBuffer> mvp_buffer;

    // 无纹理几何兜底：1×1 白纹理的默认 shader resource view。
    RefCntAutoPtr<ITextureView> white_texture_view;

    // 无 UV/无颜色几何兜底缓冲：USAGE_IMMUTABLE + 固定大容量，创建时一次性上传，
    // 之后永久复用（避免每帧创建释放 + 避开 D3D12 每帧 Map 断言）。
    static constexpr uint32_t k_fallback_vertex_capacity = 256;
    RefCntAutoPtr<IBuffer> zero_uv_buffer;       // 全 0 UV，顶点 layout ATTRIB1
    RefCntAutoPtr<IBuffer> white_color_buffer;   // 全白颜色，顶点 layout ATTRIB2

    // 按数据指针缓存各几何的缓冲（数据未变时复用）。
    std::map<const void*, CachedBuffer> position_buffers;
    std::map<const void*, CachedBuffer> uv_buffers;
    std::map<const void*, CachedBuffer> color_buffers;
    std::map<const void*, CachedBuffer> index_buffers;

    // 按数据指针缓存纹理 view（Image 未变时复用）。
    std::map<const void*, RefCntAutoPtr<ITextureView>> texture_views;

    // SRB 资源变量句柄：MVP（DYNAMIC，每帧 Set buffer 指针）+ 纹理（per-geometry 动态绑定）。
    IShaderResourceVariable* mvp_var = nullptr;
    IShaderResourceVariable* tex_var = nullptr;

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
        td.Format = TEX_FORMAT_RGBA8_UNORM;
        td.BindFlags = BIND_SHADER_RESOURCE;

        TextureData tex_data;
        TextureSubResData sub_res;
        sub_res.pData = pixel->data_pointer();
        sub_res.Stride = static_cast<Uint64>(pixel->stride());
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
        // srb/mvp_buffer/tex_var 缺失），必须释放全部资源重试，否则幂等保护会因 pso
        // 非空直接 return，导致 draw_geometry 用空指针崩溃或无法绘制（GL 下三角形不显示）。
        if (pso && srb && mvp_buffer && tex_var && white_texture_view)
        {
            return true;
        }
        pso.Release();
        srb.Release();
        mvp_buffer.Release();
        white_texture_view.Release();
        mvp_var = nullptr;
        tex_var = nullptr;

        // 顶点着色器（HLSL，由 DG 转译到各后端）。
        ShaderCreateInfo vs_ci;
        vs_ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
        vs_ci.Desc.Name = "RecordTraversal VS";
        vs_ci.Desc.ShaderType = SHADER_TYPE_VERTEX;
        vs_ci.Desc.UseCombinedTextureSamplers = True; // OpenGL 后端强制要求
        vs_ci.Source = k_vertex_shader_source;
        vs_ci.EntryPoint = "main";
        RefCntAutoPtr<IShader> vs;
        device->CreateShader(vs_ci, &vs);
        if (!vs)
        {
            return false;
        }

        // 像素着色器（HLSL，由 DG 转译到各后端）。
        ShaderCreateInfo ps_ci;
        ps_ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
        ps_ci.Desc.Name = "RecordTraversal PS";
        ps_ci.Desc.ShaderType = SHADER_TYPE_PIXEL;
        ps_ci.Desc.UseCombinedTextureSamplers = True;
        ps_ci.Source = k_pixel_shader_source;
        ps_ci.EntryPoint = "main";
        RefCntAutoPtr<IShader> ps;
        device->CreateShader(ps_ci, &ps);
        if (!ps)
        {
            return false;
        }

        // 分离输入布局：ATTRIB0 position（slot0）/ ATTRIB1 uv（slot1）/ ATTRIB2 color（slot2）。
        // BufferSlot 与 InputIndex 连续一致（0,1,2）。stride/offset 用 AUTO，由 DG 自动
        // 按缓冲布局计算（对齐 Diligent 官方示例与 omni-engine 能跑通的做法）。显式
        // stride 在 OpenGL 后端可能因与 DG 内部计算不一致导致顶点属性读取错位。
        const LayoutElement layout_elements[] = {
            LayoutElement{0, 0, 3, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, LAYOUT_ELEMENT_AUTO_STRIDE},
            LayoutElement{1, 1, 2, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, LAYOUT_ELEMENT_AUTO_STRIDE},
            LayoutElement{2, 2, 3, VT_FLOAT32, False, LAYOUT_ELEMENT_AUTO_OFFSET, LAYOUT_ELEMENT_AUTO_STRIDE},
        };

        // 资源变量：MVP 用 DYNAMIC（SRB 创建后运行时 Set，对齐 gl_minimal 对照示例
        // 能跑通的写法），纹理（per-geometry）用 MUTABLE。此前 MVP 用 STATIC 经 PSO
        // 静态绑定，疑似在 VK 后端与 DYNAMIC buffer 每帧 Map 更新配合时读取不到最新
        // 内容，导致「初始化不显示、拖动后才显示」。改 DYNAMIC 变量在 SRB 级 Set。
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
        // DepthEnable 仍为 False（不参与深度测试），但 GL 后端对 DSVFormat=UNKNOWN
        // 的 PSO 可能无法正确绑定渲染目标，导致三角形不显示。
        pso_ci.GraphicsPipeline.DSVFormat = swap_chain->GetDesc().DepthBufferFormat;
        pso_ci.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        pso_ci.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
        pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = False;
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

        // 创建 SRB 并取资源变量（MVP DYNAMIC + 纹理 MUTABLE，均在 SRB 级运行时 Set）。
        pso->CreateShaderResourceBinding(&srb, true);
        if (!srb)
        {
            return false;
        }
        mvp_var = srb->GetVariableByName(SHADER_TYPE_VERTEX, "SceneAttribs");
        if (!mvp_var)
        {
            return false;
        }
        mvp_var->Set(mvp_buffer);
        tex_var = srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_tex");
        if (!tex_var)
        {
            return false;
        }

        // 白色 1×1 兜底纹理（RGBA 全 1），取其默认 SRV 供 shader 绑定。
        {
            const uint8_t white_pixel[4] = {255, 255, 255, 255};
            TextureDesc td;
            td.Name = "WhiteTexture";
            td.Type = RESOURCE_DIM_TEX_2D;
            td.Width = 1;
            td.Height = 1;
            td.ArraySize = 1;
            td.Format = TEX_FORMAT_RGBA8_UNORM;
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

        // 兜底固定缓冲：无 UV 几何绑定全0 UV，无颜色几何绑定全白颜色。
        // USAGE_IMMUTABLE + 创建时上传，永久复用（避开 D3D12 每帧 Map 断言 + 避免
        // 每帧创建释放）。容量固定为 k_fallback_vertex_capacity 顶点，足够覆盖
        // viewer / C5 棋盘格等典型几何。
        {
            std::vector<vec2> zero_uvs(k_fallback_vertex_capacity, vec2{0.0f, 0.0f});
            BufferDesc uv_bd;
            uv_bd.Name = "ZeroUvFallbackBuffer";
            uv_bd.Size = static_cast<Uint64>(zero_uvs.size()) * sizeof(vec2);
            uv_bd.Usage = USAGE_IMMUTABLE;
            uv_bd.BindFlags = BIND_VERTEX_BUFFER;
            BufferData uv_init;
            uv_init.pData = zero_uvs.data();
            uv_init.DataSize = uv_bd.Size;
            device->CreateBuffer(uv_bd, &uv_init, &zero_uv_buffer);
            if (!zero_uv_buffer)
            {
                return false;
            }

            std::vector<vec3> white_colors(k_fallback_vertex_capacity, vec3{1.0f, 1.0f, 1.0f});
            BufferDesc col_bd;
            col_bd.Name = "WhiteColorFallbackBuffer";
            col_bd.Size = static_cast<Uint64>(white_colors.size()) * sizeof(vec3);
            col_bd.Usage = USAGE_IMMUTABLE;
            col_bd.BindFlags = BIND_VERTEX_BUFFER;
            BufferData col_init;
            col_init.pData = white_colors.data();
            col_init.DataSize = col_bd.Size;
            device->CreateBuffer(col_bd, &col_init, &white_color_buffer);
            if (!white_color_buffer)
            {
                return false;
            }
        }

        return true;
    }

    // 处理单个 Geometry：上传分离缓冲 + 绑定纹理，DrawIndexed（有索引）或 Draw。
    bool draw_geometry(Geometry& geometry)
    {
        if (!geometry.vertex_array || !geometry.vertex_array->data_available())
        {
            return true; // 无顶点则跳过
        }
        const auto vertex_count = geometry.vertex_array->value_count();

        // 顶点位置缓冲（slot0）。
        auto& pos_cache = position_buffers[geometry.vertex_array.get()];
        if (!ensure_cached_buffer("PositionBuffer", geometry.vertex_array.get(), pos_cache,
                                  BIND_VERTEX_BUFFER, geometry.vertex_array->value_size()))
        {
            return false;
        }

        // 按需准备的 slot1(uv)/slot2(color) 缓冲：有数组用缓存（USAGE_IMMUTABLE），
        // 否则绑定 Impl 兜底固定缓冲（全0 UV / 全白颜色，永久复用）。
        RefCntAutoPtr<IBuffer> uv_buffer;
        RefCntAutoPtr<IBuffer> color_buffer;

        if (geometry.tex_coord_array && geometry.tex_coord_array->data_available())
        {
            auto& uv_cache = uv_buffers[geometry.tex_coord_array.get()];
            if (!ensure_cached_buffer("UvBuffer", geometry.tex_coord_array.get(), uv_cache,
                                      BIND_VERTEX_BUFFER, sizeof(vec2)))
            {
                return false;
            }
            uv_buffer = uv_cache.buffer;
        }
        else
        {
            // 无 UV：绑定兜底固定缓冲（全0，顶点 layout ATTRIB1，按 vertex_count
            // 范围读取）。顶点数超兜底容量属使用方错误，触发 assert。
            assert(vertex_count <= k_fallback_vertex_capacity);
            uv_buffer = zero_uv_buffer;
        }

        if (geometry.color_array && geometry.color_array->data_available())
        {
            auto& col_cache = color_buffers[geometry.color_array.get()];
            if (!ensure_cached_buffer("ColorBuffer", geometry.color_array.get(), col_cache,
                                      BIND_VERTEX_BUFFER, sizeof(vec3)))
            {
                return false;
            }
            color_buffer = col_cache.buffer;
        }
        else
        {
            // 无颜色：绑定兜底固定缓冲（全白，顶点 layout ATTRIB2）。
            assert(vertex_count <= k_fallback_vertex_capacity);
            color_buffer = white_color_buffer;
        }

        // 顶点缓冲指针（slot0 position / slot1 uv / slot2 color）。绑定调用放在
        // CommitShaderResources 之后、Draw 之前（对齐 gl_minimal 能显示的绘制顺序）。
        IBuffer* vbs[] = {pos_cache.buffer, uv_buffer.RawPtr(), color_buffer.RawPtr()};
        const Uint64 offsets[] = {0, 0, 0};

        // 绑定纹理 view（无纹理几何经白色 1×1 兜底）。
        RefCntAutoPtr<ITextureView> tex_view;
        if (!ensure_texture(geometry, tex_view))
        {
            return false;
        }
        tex_var->Set(tex_view);

        // 提交着色器资源：MVP 动态已绑定，纹理 per-geometry 动态，须在 Draw 前提交。
        context->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

        // 提交后再绑定顶点缓冲（对齐 gl_minimal 顺序）。
        context->SetVertexBuffers(0, 3, vbs, offsets, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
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
            attribs.IndexType = VT_UINT16;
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

    // 首帧惰性初始化 PSO/SRB/白纹理。
    if (!impl_->initialized)
    {
        impl_->initialized = impl_->create_pipeline_resources();
        if (!impl_->initialized)
        {
            return;
        }
    }

    // 设置渲染目标并清屏。
    // DSV 绑定：VK/D3D 要求 PSO 声明的 DSV 格式与绑定 DSV 严格匹配，故绑定实际
    // swap_chain 深度缓冲 DSV（PSO DSVFormat 取 DepthBufferFormat=D32）。
    auto* rtv = impl_->swap_chain->GetCurrentBackBufferRTV();
    auto* dsv = impl_->swap_chain->GetDepthBufferDSV();
    impl_->context->SetRenderTargets(1, &rtv, dsv, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    impl_->context->ClearRenderTarget(rtv, k_clear_color, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    if (dsv)
    {
        impl_->context->ClearDepthStencil(dsv, CLEAR_DEPTH_FLAG, 1.0f, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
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
    // 列主序 + shader mul(g_mvp, pos)（列向量）匹配，所有后端统一不转置
    //（gl_minimal 对照示例在 GL 下不转置上传即可正确显示）。
    {
        MapHelper<float> mvp(impl_->context, impl_->mvp_buffer, MAP_WRITE, MAP_FLAG_DISCARD);
        if (!mvp)
        {
            return;
        }
        std::memcpy(mvp, view_proj.data(), 16 * sizeof(float));
    }

    // MVP 为 DYNAMIC 变量：每帧在 SRB 上 Set buffer 指针，确保提交时读取本帧最新内容。
    if (impl_->mvp_var)
    {
        impl_->mvp_var->Set(impl_->mvp_buffer);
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
    impl_->swap_chain->Present();
}

} // namespace pls
