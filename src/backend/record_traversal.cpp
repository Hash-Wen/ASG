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
#include "Graphics/GraphicsEngine/interface/CommandList.h"
#include "Graphics/GraphicsEngine/interface/Sampler.h"
#include "Graphics/GraphicsEngine/interface/Shader.h"
#include "Graphics/GraphicsTools/interface/MapHelper.hpp"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace pls
{

namespace
{
using namespace Diligent;

// 清屏颜色（深蓝灰）。
constexpr float k_clear_color[] = {0.1f, 0.15f, 0.3f, 1.0f};

// interleaved 顶点布局常量：pos+uv+slice+color 打包为单 vertex buffer（对齐 DG 官方
// Tutorial03 的单缓冲交错布局 + Tutorial05/09 的 texture array slice 属性，绕开 DG GL
// 后端多 BufferSlot attribute 绑定 bug 与 per-draw 换纹理缺陷）。stride 与各 attribute
// offset 在 create_pipeline_resources（PSO InputLayout）与 ensure_interleaved_buffer
// （打包）两处共用，不得漂移。
constexpr Diligent::Uint32 k_vertex_stride = 36; // 12(pos) + 8(uv) + 12(color) + 4(slice)
constexpr Diligent::Uint32 k_pos_offset = 0;
constexpr Diligent::Uint32 k_uv_offset = 12;
constexpr Diligent::Uint32 k_color_offset = 20;
constexpr Diligent::Uint32 k_slice_offset = 32;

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
    float  slice : ATTRIB3; // texture array slice index（对齐 Tutorial05/09 per-instance TexArrInd）
};

struct PSInput
{
    float4 pos   : SV_Position;
    float2 uv    : TEXCOORD0;
    float3 color : COLOR0;
    float  slice : TEXCOORD1;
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
    ps_output.slice = vs_input.slice;
}
)";

// 像素着色器：从 texture array 按 slice 采样纹理并乘顶点颜色（无纹理几何经全白
// slice 兜底，等价于纯色输出）。Texture2DArray 的采样坐标是 float3(uv, slice)。
const char* k_pixel_shader_source = R"(
Texture2DArray g_tex;
SamplerState   g_tex_sampler;

struct PSInput
{
    float4 pos   : SV_Position;
    float2 uv    : TEXCOORD0;
    float3 color : COLOR0;
    float  slice : TEXCOORD1;
};

void main(in PSInput ps_input, out float4 out_color : SV_Target)
{
    out_color = g_tex.Sample(g_tex_sampler, float3(ps_input.uv, ps_input.slice)) * float4(ps_input.color, 1.0);
}
)";

// 注（2026-09-07）：曾为 GL 后端另备原生 GLSL 源（显式 location），用于绕开 §8.1 的
// 多 BufferSlot attribute 错位与 §8.3 的按 draw 换纹理缺陷；两者已分别被 interleaved
// 单缓冲与 texture array 单 SRB 解决，实测 GL 端经 DG HLSL→GLSL 转译路径渲染正常，
// 故已收敛为**单一 HLSL 源**（GLSL 双源已删除，见 docs/gl_mvp_ubo_bug_log.md §8.4）。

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

// RGBA8 双线性缩放：把源图（src_w×src_h）重采样到 dst_w×dst_h，用于把不同尺寸贴图
// 统一成 texture array 的 slice 尺寸。行主序、每像素 4 字节。同尺寸时直接 memcpy。
// 像素中心对齐（(x+0.5)*sw/dw - 0.5），边界 clamp。
void bilinear_resize_rgba8(const uint8_t* src, uint32_t src_w, uint32_t src_h,
                           uint8_t* dst, uint32_t dst_w, uint32_t dst_h)
{
    if (dst_w == 0 || dst_h == 0)
    {
        return;
    }
    if (src_w == dst_w && src_h == dst_h)
    {
        std::memcpy(dst, src, static_cast<size_t>(dst_w) * dst_h * 4);
        return;
    }
    const auto clamp = [](int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); };
    for (uint32_t y = 0; y < dst_h; ++y)
    {
        float sy = (static_cast<float>(y) + 0.5f) * static_cast<float>(src_h) /
                       static_cast<float>(dst_h) -
                   0.5f;
        const int y0 = clamp(static_cast<int>(std::floor(sy)), 0, static_cast<int>(src_h) - 1);
        const int y1 = clamp(y0 + 1, 0, static_cast<int>(src_h) - 1);
        const float fy = sy - static_cast<float>(y0);
        for (uint32_t x = 0; x < dst_w; ++x)
        {
            float sx = (static_cast<float>(x) + 0.5f) * static_cast<float>(src_w) /
                           static_cast<float>(dst_w) -
                       0.5f;
            const int x0 = clamp(static_cast<int>(std::floor(sx)), 0, static_cast<int>(src_w) - 1);
            const int x1 = clamp(x0 + 1, 0, static_cast<int>(src_w) - 1);
            const float fx = sx - static_cast<float>(x0);

            const uint8_t* p00 = src + (static_cast<size_t>(y0) * src_w + static_cast<uint32_t>(x0)) * 4;
            const uint8_t* p01 = src + (static_cast<size_t>(y0) * src_w + static_cast<uint32_t>(x1)) * 4;
            const uint8_t* p10 = src + (static_cast<size_t>(y1) * src_w + static_cast<uint32_t>(x0)) * 4;
            const uint8_t* p11 = src + (static_cast<size_t>(y1) * src_w + static_cast<uint32_t>(x1)) * 4;

            uint8_t* o = dst + (static_cast<size_t>(y) * dst_w + x) * 4;
            for (int c = 0; c < 4; ++c)
            {
                const float v = (1.0f - fx) * ((1.0f - fy) * p00[c] + fy * p10[c]) +
                                fx * ((1.0f - fy) * p01[c] + fy * p11[c]);
                o[c] = static_cast<uint8_t>(v + 0.5f);
            }
        }
    }
}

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

    // E.1c：worker 并行录制用的 deferred contexts。持 RefCntAutoPtr 强引用（addref 拷贝，
    // 见构造函数）：录制线程生命周期内对象必定存活，且本容器析构自动 Release，与
    // RenderEngine 侧的 deferred_contexts 引用计数正确协作。为空 → 单线程 immediate 路径。
    // 注：早期版本误持裸指针并因 RenderEngine::initialize 里局部 vector 悬空（dg_context.
    // worker_contexts 指向已析构 raw.data()）读到 0xDDDD.../0xCDCD...，已在 render_engine.cpp
    // 修复（raw 移出 if 块）。强引用使这里即使上层容器失效也不至于立即悬空。
    std::vector<Diligent::RefCntAutoPtr<Diligent::IDeviceContext>> worker_contexts;

    RefCntAutoPtr<IPipelineState> pso;
    RefCntAutoPtr<IBuffer> mvp_buffer;

    // Texture array 统一纹理路线（对齐 DG Tutorial05/09）：场景内所有贴图（无 mip、
    // RGBA8_sRGB）打包进一个 TEX_2D_ARRAY，最后一层为全白（无纹理几何兜底）。
    // 采样 slice 由每顶点 attribute（ATTRIB3）带入 PS。绑定收敛为单 SRB——g_tex 一次性
    // 绑 array SRV、SceneAttribs(DYNAMIC) 绑 mvp_buffer，每 draw 只 Commit 同一 SRB，
    // 从根上避开 DG GL 后端「per-draw 换纹理不重绑」缺陷（docs/gl_mvp_ubo_bug_log.md
    // §8.3：此前每纹理独立 SRB 方案在 GL 端仍竖纹/错贴图，VK/D3D 正常；本方案落地记录
    // 见 §8.4）。
    RefCntAutoPtr<ITexture> texture_array;
    RefCntAutoPtr<ITextureView> texture_array_srv;
    RefCntAutoPtr<IShaderResourceBinding> srb;
    // image 像素数据指针（geometry.image->data）→ texture array 层号。集合外的
    // Geometry（无贴图）统一走 white_slice。
    std::map<const void*, Uint32> slice_of_image;
    Uint32 white_slice = 0;
    bool texture_array_ready = false;
    bool images_dirty = true; // 首帧或新 image 出现时为 true，record() 重建 array

    // interleaved 顶点缓冲缓存：key = (vertex_array 指针, image 数据指针)。打包内容含
    // 每顶点的 slice 层号，两个共享 pos 数据但贴图不同的 Geometry 互不串用。无 UV/
    // 无颜色的几何在打包时填 0/白兜底。
    std::map<std::pair<const void*, const void*>, CachedBuffer> vertex_buffers;

    // 按数据指针缓存各几何的索引缓冲（有索引时）。
    std::map<const void*, CachedBuffer> index_buffers;

    // 组装并缓存 interleaved 顶点缓冲（pos+uv+slice+color 单 buffer，对齐 DG 官方
    // Tutorial03 单缓冲交错顶点布局 + Tutorial05/09 的 slice attribute）。绕开 DG GL
    // 后端对「多 BufferSlot + 多 vertex buffer」attribute 绑定错位的 bug（model_viewer
    // -m gl 贴图竖条，见 docs/gl_mvp_ubo_bug_log.md §8.1）。
    // 顶点格式：pos vec3(0,12B) + uv vec2(12,8B) + color vec3(20,12B) + slice float(32,4B)，
    // stride = k_vertex_stride(36)。slice = 该几何贴图在 texture array 的层号，须放内存
    // 末尾以匹配 DG AUTO offset 顺序（slice 若前移会让 ATTRIB2(color) 读到 slice → 偏红）。
    bool ensure_interleaved_buffer(Geometry& geometry, float slice, RefCntAutoPtr<IBuffer>& out_buffer)
    {
        Data* pos = geometry.vertex_array.get();
        if (pos == nullptr || !pos->data_available())
        {
            return false;
        }

        const void* image_key = nullptr;
        if (geometry.image && geometry.image->data && geometry.image->data->data_available())
        {
            image_key = geometry.image->data.get();
        }
        auto& cached = vertex_buffers[{pos, image_key}];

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
                // slice 放内存末尾：与 DG AUTO offset（pos/uv/color/slice 依 element 序连续）
                // 一致（slice 若插在 color 前会令 ATTRIB2 读到 slice → 贴图偏红/错乱）。
                std::memcpy(dst + k_slice_offset, &slice, sizeof(float));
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

    bool initialized = false;

    // [bench] PLS_BENCH=1 时统计每帧「渲染提交主体」CPU 耗时（不含 vsync/Present），
    // 供里程碑 E.1 多线程改造前后对比基线。累计满 30 帧或 RecordTraversal 析构时
    // pls::info 打印一次均值（多窗口主循环约 15~20 fps，30 帧 ≈ 2 秒）。
    bool bench = false;
    // 后端显示名（"D3D11"/"D3D12"/"OpenGL"/"Vulkan"，来自 DgContext::backend_name）：
    // 多窗口同进程共享 stdout，bench 行按后端归属。
    std::string bench_label;
    double bench_ms = 0.0;
    uint32_t bench_frames = 0;

    // 打印累计的 bench 均值并清零（周期上报 / 析构 flush 共用）。
    void report_bench()
    {
        if (!bench || bench_frames == 0)
        {
            return;
        }
        const double avg_ms = bench_ms / static_cast<double>(bench_frames);
        pls::info("[record-bench][{}] cpu_submit avg = {:.3f} ms/frame over {} frames",
                  bench_label, avg_ms, bench_frames);
        bench_ms = 0.0;
        bench_frames = 0;
    }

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

    // 遍历场景收集所有 Geometry 的贴图像素数据指针（去重、保持原样供调用方排序）。
    std::vector<const void*> collect_image_keys(View& view)
    {
        std::vector<const void*> keys;
        GeometryCollector collector;
        collector.handler = [](Geometry& geometry, void* user) {
            auto* vec = static_cast<std::vector<const void*>*>(user);
            if (!geometry.image || !geometry.image->data || !geometry.image->data->data_available())
            {
                return;
            }
            const void* key = geometry.image->data.get();
            if (std::find(vec->begin(), vec->end(), key) == vec->end())
            {
                vec->push_back(key);
            }
        };
        collector.user = &keys;
        view.accept(collector);
        return keys;
    }

    // 重建 scene 纹理数组（texture array，对齐 DG Tutorial05/09）：
    //   1) 收集全部贴图（RGBA8），目标尺寸 = 最大宽高（场景中 256 等小图 bilinear 放大，
    //      显存代价评估见改造记录）；
    //   2) 所有贴图 + 一个全白层打进同一个 TEX_2D_ARRAY（无 mip，MipLevels=1，沿用
    //      [mipmap] 修复：GL sampler 的 mipmap 强制组合会采样未初始化 level）；
    //   3) 单 SRB：g_tex(MUTABLE) 绑 array SRV、SceneAttribs(DYNAMIC) 绑 mvp_buffer。
    // 采样 slice 走每顶点 attribute，draw 间零纹理切换 → 避开 DG GL 端 per-draw 换纹理
    // 缺陷（§8.3；落地记录 §8.4）。image key → slice 映射缓存在 slice_of_image。
    bool rebuild_texture_array(View& view)
    {
        std::vector<const void*> keys = collect_image_keys(view);
        std::sort(keys.begin(), keys.end());

        // 目标尺寸：所有贴图最大宽高，再向上对齐到 2 的幂（仅全白层时退回 1×1）。
        // 对齐动机：老 GL 对 2 的幂纹理的优化路径（POT-only mipmap/LOD、压缩等）友好；
        // 常见贴图本为 256/512/1024 等 2 的幂，max 本身即 POT → 无任何实际变化，
        // 但可避免混入 300×300 这类 NPOT 图时整个 array 意外变 NPOT。
        uint32_t target_w = 1;
        uint32_t target_h = 1;
        for (const void* key : keys)
        {
            const auto* pixel = static_cast<const Data*>(key);
            target_w = std::max(target_w, pixel->width());
            target_h = std::max(target_h, pixel->height());
        }
        const auto next_pow2 = [](uint32_t v) {
            uint32_t p = 1;
            while (p < v)
            {
                p <<= 1;
            }
            return p;
        };
        target_w = next_pow2(target_w);
        target_h = next_pow2(target_h);

        const Uint32 num_images = static_cast<Uint32>(keys.size());
        const Uint32 num_layers = num_images + 1; // +1 全白兜底层
        const Uint32 white_index = num_images;
        const size_t layer_bytes = static_cast<size_t>(target_w) * target_h * 4;

        // 为每个 slice 准备初始数据（先全白填充，再对真实贴图缩放覆盖）。
        std::vector<std::vector<std::uint8_t>> slices(num_layers, std::vector<std::uint8_t>(layer_bytes, 255));
        for (Uint32 i = 0; i < num_images; ++i)
        {
            const auto* pixel = static_cast<const Data*>(keys[i]);
            const uint32_t src_w = pixel->width();
            const uint32_t src_h = pixel->height();
            bilinear_resize_rgba8(static_cast<const uint8_t*>(pixel->data_pointer()),
                                  src_w, src_h, slices[i].data(), target_w, target_h);
        }

        // 创建 2D array 纹理。采样器（immutable linear）已随 PSO 烘焙。
        TextureDesc td;
        td.Name = "SceneTextureArray";
        td.Type = RESOURCE_DIM_TEX_2D_ARRAY;
        td.Width = target_w;
        td.Height = target_h;
        td.ArraySize = num_layers;
        td.MipLevels = 1; // 沿用无 mip 约定（见 ensure_texture 旧注释：[mipmap]）
        // 格式标 sRGB：交换链是 sRGB surface，标 sRGB 后采样自动 decode → 输出还原正确
        //（见旧 ensure_texture 色彩管理注释）。
        td.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
        td.BindFlags = BIND_SHADER_RESOURCE;
        td.Usage = USAGE_DEFAULT;

        std::vector<TextureSubResData> sub_res(num_layers);
        for (Uint32 i = 0; i < num_layers; ++i)
        {
            sub_res[i].pData = slices[i].data();
            // row pitch = width × pixel_size（RGBA8 = 4B）。
            sub_res[i].Stride = static_cast<Uint64>(target_w) * 4;
        }
        TextureData tex_data;
        tex_data.NumSubresources = num_layers;
        tex_data.pSubResources = sub_res.data();

        RefCntAutoPtr<ITexture> new_array;
        device->CreateTexture(td, &tex_data, &new_array);
        if (!new_array)
        {
            return false;
        }
        RefCntAutoPtr<ITextureView> new_srv(new_array->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE));
        if (!new_srv)
        {
            return false;
        }

        // 重建后旧 SRB/映射随之失效，一并重建（draw 每帧只 Commit 单 SRB）。
        texture_array.Release();
        texture_array_srv.Release();
        srb.Release();
        slice_of_image.clear();
        vertex_buffers.clear(); // 顶点缓存里含 slice 层号，层序变化时须重打

        texture_array = std::move(new_array);
        texture_array_srv = std::move(new_srv);

        // 绑定单 SRB：纹理一次性绑 array SRV；MVP DYNAMIC 指针固定，内容每帧 Map。
        RefCntAutoPtr<IShaderResourceBinding> new_srb;
        pso->CreateShaderResourceBinding(&new_srb, true);
        if (!new_srb)
        {
            return false;
        }
        IShaderResourceVariable* mvp_var = new_srb->GetVariableByName(SHADER_TYPE_VERTEX, "SceneAttribs");
        IShaderResourceVariable* tex_v = new_srb->GetVariableByName(SHADER_TYPE_PIXEL, "g_tex");
        if (mvp_var == nullptr || tex_v == nullptr)
        {
            return false;
        }
        mvp_var->Set(mvp_buffer);
        tex_v->Set(texture_array_srv);
        srb = std::move(new_srb);

        for (Uint32 i = 0; i < num_images; ++i)
        {
            slice_of_image[keys[i]] = i;
        }
        white_slice = white_index;
        return true;
    }

    // 惰性初始化：创建统一纹理管线的 PSO 与 MVP 缓冲 + 默认线性采样器。首次 record()
    // 时调用（依赖交换链已建好，取其颜色格式）。Texture array 与单 SRB 由
    // rebuild_texture_array 在 PSO/MVP 就绪后构建（二者相互依赖，分两阶段）。
    bool create_pipeline_resources()
    {
        // 幂等保护：仅当所有关键资源都创建成功才直接返回。若中途失败（pso 已建但
        // mvp_buffer 缺失），必须释放全部资源重试，否则幂等保护会因 pso 非空直接
        // return，导致 draw_geometry 用空指针崩溃或无法绘制（GL 下三角形不显示）。
        if (pso && mvp_buffer)
        {
            return true;
        }
        pso.Release();
        mvp_buffer.Release();
        srb.Release();
        texture_array.Release();
        texture_array_srv.Release();

        // 顶点着色器：全后端统一单一 HLSL 源（DG 负责转译：GL→GLSL 转译已实测正常，
        // 见文件头 k_vertex_shader_source 处的收敛注记）。
        ShaderCreateInfo vs_ci;
        vs_ci.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
        vs_ci.Desc.Name = "RecordTraversal VS";
        vs_ci.Desc.ShaderType = SHADER_TYPE_VERTEX;
        vs_ci.Desc.UseCombinedTextureSamplers = True; // combined sampler（GL 后端要求）
        vs_ci.Source = k_vertex_shader_source;
        vs_ci.EntryPoint = "main";
        RefCntAutoPtr<IShader> vs;
        device->CreateShader(vs_ci, &vs);
        if (!vs)
        {
            pls::error("[record] CreateShader(VS) failed");
            return false;
        }

        // 像素着色器：同 VS，全后端统一单一 HLSL 源。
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
            pls::error("[record] CreateShader(PS) failed");
            return false;
        }

        // interleaved 输入布局：单 vertex buffer（BufferSlot=0）+ DG AUTO offset/stride。
        // 完全对齐 DG 官方 Tutorial03 写法（官方 LayoutElement 只给前 5 参，offset/stride
        // 用 LAYOUT_ELEMENT_AUTO_*，由 DG 按紧凑交错布局自动计算；显式 stride/offset 在
        // DG GL 后端可能计算/绑定错位——model_viewer -m gl 贴图竖条）。打包数据严格紧凑
        //（pos+uv+color+slice，无 padding），AUTO 自动得 stride=36、offset=0/12/20/32，
        // 与 ensure_interleaved_buffer 一致。ATTRIB3 = texture array slice（float）。
        const LayoutElement layout_elements[] = {
            LayoutElement{0, 0, 3, VT_FLOAT32, False},
            LayoutElement{1, 0, 2, VT_FLOAT32, False},
            LayoutElement{2, 0, 3, VT_FLOAT32, False},
            LayoutElement{3, 0, 1, VT_FLOAT32, False},
        };

        // 资源变量：
        //   - MVP（SceneAttribs，DYNAMIC）：每帧 Map DISCARD 更新 buffer 内容后即可，
        //     指针绑定一次（单 SRB，见 rebuild_texture_array）。此前用 STATIC 在 VK 后端
        //     与每帧 Map 配合读取不到最新内容，改 DYNAMIC 后正常。
        //   - g_tex（MUTABLE）：单 SRB 内一次性绑 texture array SRV，draw 间零纹理切换
        //     （从根上绕开 DG GL 后端 per-draw 换纹理缺陷，docs/gl_mvp_ubo_bug_log.md §8.3；
        //     此前每纹理独立 SRB 方案在 GL 端仍竖纹/错贴图）。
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

        return true;
    }

    // 解析 Geometry 的 texture array slice：有贴图查 slice_of_image（找不到的新 image
    // 标记 images_dirty，下一帧重建 array，本帧先用白层兜底）；无贴图直接走白层。
    float resolve_slice(Geometry& geometry)
    {
        if (!geometry.image || !geometry.image->data || !geometry.image->data->data_available())
        {
            return static_cast<float>(white_slice);
        }
        const void* key = geometry.image->data.get();
        auto it = slice_of_image.find(key);
        if (it != slice_of_image.end())
        {
            return static_cast<float>(it->second);
        }
        // 运行期新出现的贴图：标记重建，本帧先采白层（不闪错贴图）。
        images_dirty = true;
        return static_cast<float>(white_slice);
    }

    // 单 draw 提交的统一执行上下文（E.1a，里程碑 E.1 多线程录制的第一步）：
    // deferred 与 immediate 共用同一提交函数 draw_geometry(ctx, geometry)——
    // E.1c 时每个 worker 持自己的 IDeviceContext（deferred）录制子集，GL 用 immediate，
    // 代码只有一份（对齐 DG Tutorial09 RenderSubset 的 context 参数化）。
    struct DrawPass
    {
        Impl* impl = nullptr;
        IDeviceContext* ctx = nullptr;
    };

    // 处理单个 Geometry：打包 interleaved 顶点缓冲（含 slice）+ Commit 单 SRB，
    // DrawIndexed（有索引）或 Draw。ctx 由调用方给定（immediate 或 deferred）。
    // draw 间不切换纹理/绑定——统一由顶点 slice 选层。
    bool draw_geometry(IDeviceContext* ctx, Geometry& geometry)
    {
        if (ctx == nullptr)
        {
            return false;
        }
        if (!geometry.vertex_array || !geometry.vertex_array->data_available())
        {
            return true; // 无顶点则跳过
        }
        const auto vertex_count = geometry.vertex_array->value_count();

        const float slice = resolve_slice(geometry);

        // interleaved 顶点缓冲（pos+uv+slice+color 单 buffer，stride=36），按顶点数组
        // + image 缓存一次。
        RefCntAutoPtr<IBuffer> vertex_buffer;
        if (!ensure_interleaved_buffer(geometry, slice, vertex_buffer))
        {
            return false;
        }

        // 单 SRB（rebuild_texture_array 内绑定 array SRV + MVP），所有 draw 共用。
        ctx->CommitShaderResources(srb, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

        // 提交后再绑定单一 interleaved 顶点缓冲（对齐 DG 官方 Tutorial03 单缓冲写法）。
        IBuffer* vb = vertex_buffer.RawPtr();
        const Uint64 vb_offset = 0;
        ctx->SetVertexBuffers(0, 1, &vb, &vb_offset, RESOURCE_STATE_TRANSITION_MODE_TRANSITION,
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
            ctx->SetIndexBuffer(idx_cache.buffer, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            DrawIndexedAttribs attribs;
            // 索引类型按实际索引元素宽度设置：UShortArray（uint16）→ VT_UINT16，
            // UIntArray（uint32）→ VT_UINT32。此前写死 VT_UINT16，但 assimp 加载的
            // 索引是 uint32（UIntArray），DG 按 uint16 错位解释索引 → 顶点乱连、
            // 模型错乱（看似共用顶点）。
            attribs.IndexType =
                geometry.indices->value_size() == sizeof(std::uint16_t) ? VT_UINT16 : VT_UINT32;
            attribs.NumIndices = static_cast<Uint32>(geometry.indices->value_count());
            ctx->DrawIndexed(attribs);
        }
        else
        {
            DrawAttribs attribs;
            attribs.NumVertices = static_cast<Uint32>(vertex_count);
            ctx->Draw(attribs);
        }
        return true;
    }

    // 遍历场景收集有顶点的 Geometry（主线程轻量收集 → 切块分发到 worker；O(n) 遍历成本
    // 远小于每 worker 各自重复遍历/计数）。
    void collect_geometries(View& view, std::vector<Geometry*>& out)
    {
        out.clear();
        GeometryCollector collector;
        collector.handler = [](Geometry& geometry, void* user) {
            auto* vec = static_cast<std::vector<Geometry*>*>(user);
            if (geometry.vertex_array && geometry.vertex_array->data_available())
            {
                vec->push_back(&geometry);
            }
        };
        collector.user = &out;
        view.accept(collector);
    }

    // E.1c：多线程并行录制——各 worker 在自己 deferred context 上录制场景的一个几何子集，
    // 完成后主线程 ExecuteCommandLists 统一提交。前置约定：
    //   - view_proj 已由调用方算好；MVP 缓冲由各 worker 在自己 deferred context 上 Map
    //     （DYNAMIC 缓冲必须在录制 draw 的 context 上 Map，见 record_chunk 内注释）；
    //   - 清屏/RT 已在 immediate 上完成；worker 各自 SetRenderTargets 用 VERIFY（对齐
    //     DG Tutorial09/06：deferred context 从空状态起，需在录制中重设状态）；
    //   - 顶点/索引 IMMUTABLE 缓存已在主线程预热（见 warmup 注释），并行段只读缓存。
    // 线程形态：每帧临时 spawn N 个 std::thread + join（录制是刚性同步、worker 数小，
    // 通用任务池反而引入队列/唤醒开销）。后续若确需持续 worker（省 spawn 开销）再演进。
    void record_parallel(View& view, ITextureView* rtv, ITextureView* dsv,
                         const Viewport& viewport, const Rect& scissor,
                         Uint32 rt_width, Uint32 rt_height,
                         const pls::mat4& view_proj)
    {
        const size_t num_workers = worker_contexts.size();
        if (num_workers == 0)
        {
            return;
        }
        std::vector<Geometry*> geoms;
        collect_geometries(view, geoms);
        if (geoms.empty())
        {
            return;
        }
        const size_t count = geoms.size();

        // 主线程预热顶点/索引 IMMUTABLE 缓存（并行段 worker 仅只读缓存；dynamic 数据
        // 变动会触发重建，多线程路径暂不处理，见注释）。
        for (size_t i = 0; i < count; ++i)
        {
            RefCntAutoPtr<IBuffer> vb;
            ensure_interleaved_buffer(*geoms[i], resolve_slice(*geoms[i]), vb);
            if (geoms[i]->indices && geoms[i]->indices->data_available())
            {
                auto& idx_cache = index_buffers[geoms[i]->indices.get()];
                ensure_cached_buffer("IndexBuffer", geoms[i]->indices.get(), idx_cache,
                                     BIND_INDEX_BUFFER, geoms[i]->indices->value_size());
            }
        }
        // 均分：前 rem 个 worker 各多领 1 个。
        const size_t base = count / num_workers;
        const size_t rem = count % num_workers;

        std::vector<RefCntAutoPtr<ICommandList>> lists(num_workers);
        std::vector<std::thread> threads;
        threads.reserve(num_workers);

        // worker 录制的单一实现：在给定 deferred context 上录制 [begin,end) 几何子集。
        // 序列：Begin → MVP Map（必须在录制 draw 的 context 上 Map，否则 Vulkan 后端
        // DvpVerifyDynamicAllocation 报 "Dynamic buffer 'MVP' has not been mapped"）→
        // SetRenderTargets(VERIFY) → 视口/裁剪/PSO → 逐几何 draw → FinishCommandList。
        // 各 worker 各自 Map 一次同一 MVP buffer（写同一份内容）：deferred context 的
        // dynamic buffer Map 是在各自录制空间 reserve，可多 context 复用同一 buffer。
        auto record_chunk = [this, rtv, dsv, &viewport, &scissor, rt_width, rt_height, &geoms,
                             &lists, &view_proj](IDeviceContext* worker_ctx, size_t w,
                                                 size_t begin, size_t end) {
            // SetRenderTargets 第 2 参按 DG 声明是 ITextureView*[]，需非 const 局部指针
            //（lambda 捕获成员在 const operator() 内是 const，&rtv 类型不符）。
            ITextureView* rt_view = rtv;
            worker_ctx->Begin(0);
            {
                MapHelper<float> mvp(worker_ctx, mvp_buffer, MAP_WRITE, MAP_FLAG_DISCARD);
                if (!mvp)
                {
                    pls::error("[record] worker {} MVP Map on deferred ctx failed", w);
                }
                else
                {
                    std::memcpy(mvp, view_proj.data(), 16 * sizeof(float));
                }
            }
            worker_ctx->SetRenderTargets(1, &rt_view, dsv, RESOURCE_STATE_TRANSITION_MODE_VERIFY);
            worker_ctx->SetViewports(1, &viewport, rt_width, rt_height);
            worker_ctx->SetScissorRects(1, &scissor, rt_width, rt_height);
            worker_ctx->SetPipelineState(pso);
            for (size_t i = begin; i < end; ++i)
            {
                draw_geometry(worker_ctx, *geoms[i]);
            }
            worker_ctx->FinishCommandList(&lists[w]);
        };

        if (num_workers == 1)
        {
            // 单 worker：主线内联执行同一 deferred 序列（免去 spawn/join 开销，效果等同
            // threads=1 的轻量路径；多线程拆分只在场景足够大时才划算，见 E.1c 注释）。
            record_chunk(worker_contexts[0].RawPtr(), 0, 0, count);
        }
        else
        {
            for (size_t w = 0; w < num_workers; ++w)
            {
                const size_t begin = w * base + std::min(w, rem);
                const size_t end = begin + base + (w < rem ? 1 : 0);
                threads.emplace_back([this, w, begin, end, &record_chunk]() {
                    record_chunk(worker_contexts[w].RawPtr(), w, begin, end);
                });
            }
            for (auto& t : threads)
            {
                t.join();
            }
        }
        // 主线程统一提交（无显式 Flush：ExecuteCommandLists 即提交；调用方后续 Present）。
        std::vector<ICommandList*> list_ptrs(num_workers);
        for (size_t w = 0; w < num_workers; ++w)
        {
            list_ptrs[w] = lists[w];
        }
        context->ExecuteCommandLists(static_cast<Uint32>(num_workers), list_ptrs.data());
    }
};

RecordTraversal::RecordTraversal(const DgContext& dg_context) : impl_(std::make_unique<Impl>())
{
    // 从 DgContext 取 DG 观察裸指针（生命周期归 RenderEngine，见 Impl 注释）。
    impl_->device = dg_context.device;
    impl_->context = dg_context.context;
    impl_->swap_chain = dg_context.swap_chain;
    impl_->sync_interval = dg_context.sync_interval;
    // 注：2026-09-07 起全后端统一单一 HLSL 源（不再按后端选 GLSL/HLSL），
    // 实验确认 DG 在 GL 端的 HLSL→GLSL 转译路径渲染正确（见 k_vertex_shader_source
    // 收敛注记与 docs/gl_mvp_ubo_bug_log.md §8.4）。
    // [bench] PLS_BENCH 环境变量开启每帧渲染提交耗时统计（无则零开销）。
    impl_->bench = std::getenv("PLS_BENCH") != nullptr;
    impl_->bench_label = dg_context.backend_name != nullptr ? dg_context.backend_name : "";
    // E.1c：从 DgContext 数组 addref 复制 worker deferred contexts（持有强引用，
    // 录制线程生命周期内对象存活；本容器析构自动 Release，与 RenderEngine 侧的引用计数协作）。
    if (dg_context.worker_contexts != nullptr)
    {
        impl_->worker_contexts.reserve(dg_context.num_worker_contexts);
        for (Uint32 i = 0; i < dg_context.num_worker_contexts; ++i)
        {
            impl_->worker_contexts.emplace_back(dg_context.worker_contexts[i]);
        }
    }
}

RecordTraversal::~RecordTraversal()
{
    // [bench] 退出前补打未满阈值的均值：短跑（< 30 帧）关闭窗口也能留下基线。
    if (impl_)
    {
        impl_->report_bench();
    }
}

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

    // 首帧惰性初始化 PSO/MVP（首个带 view 的帧执行）。
    if (!impl_->initialized)
    {
        impl_->initialized = impl_->create_pipeline_resources();
        if (!impl_->initialized)
        {
            return;
        }
    }

    // Texture array 首帧构建；运行期出现新贴图（resolve_slice 置 images_dirty）时重建。
    // 两阶段依赖：PSO/MVP 就绪 → rebuild_texture_array 收集贴图建 array 并绑单 SRB。
    if (!impl_->texture_array_ready || impl_->images_dirty)
    {
        if (!impl_->rebuild_texture_array(*view))
        {
            return;
        }
        impl_->texture_array_ready = true;
        impl_->images_dirty = false;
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

    // 注：MVP 缓冲是 DYNAMIC，DG Vulkan/GL/D3D deferred context 录制 draw 时
    // 要求该 buffer **在录制 draw 的那个 context 上**已被 Map（否则 DvpVerifyDynamicAllocation
    // 抛 "Dynamic buffer 'MVP' has not been mapped"）。之前在 immediate context 上 Map 的
    // 写法在 deferred 路径下不成立。改为：
    //   - 并行（deferred）路径：每个 worker 自己在 worker_ctx 上 Map+写入；
    //   - 单线程（immediate）路径：在 impl_->context 上 Map+写入。
    // view_proj 在此先算好（与 view 关联），下方两个分支按需使用。

    // [bench] 渲染提交主体计时起点（SetRenderTargets/清除已完成；不含 vsync/Present；
    // MVP Map 失败早退的帧不计入）。
    const auto bench_t0 = impl_->bench ? std::chrono::steady_clock::now()
                                       : std::chrono::steady_clock::time_point{};

    // E.1c：配置了 worker deferred contexts（--threads N，非 OpenGL）→ 并行录制；
    // 否则走单线程 immediate（threads=0 默认或 OpenGL）。
    if (!impl_->worker_contexts.empty())
    {
        impl_->record_parallel(*view, rtv, dsv, viewport, scissor,
                               sc_desc.Width, sc_desc.Height, view_proj);
    }
    else
    {
        // 单线程 immediate 路径：MVP 在本 ctx 上 Map+写。
        {
            MapHelper<float> mvp(impl_->context, impl_->mvp_buffer, MAP_WRITE, MAP_FLAG_DISCARD);
            if (!mvp)
            {
                // Map 失败（GL/D3D12 等若 buffer 状态异常可能返回 null）不早退：本帧 MVP
                // 内容可能未更新但保留主循环，仅记录日志，避免一张坏帧直接退出流程。
                pls::error("[record] MVP Map failed, MVP not updated this frame");
            }
            else
            {
                std::memcpy(mvp, view_proj.data(), 16 * sizeof(float));
            }
        }
        // 绑定管线。着色器资源（单 SRB：array SRV + MVP buffer）在 draw_geometry 内每
        // draw 重复 Commit 同一 SRB；MVP buffer 指针已固定，内容本帧刚 Map 更新。
        impl_->context->SetPipelineState(impl_->pso);

        // 单线程提交 pass：immediate context。
        Impl::DrawPass draw_pass{impl_.get(), impl_->context};
        GeometryCollector collector;
        collector.handler = [](Geometry& geometry, void* user) {
            auto* pass = static_cast<Impl::DrawPass*>(user);
            pass->impl->draw_geometry(pass->ctx, geometry);
        };
        collector.user = &draw_pass;
        view->accept(collector);
    }

    impl_->context->Flush();

    // [bench] 累计渲染提交耗时；满 30 帧上报一次（多窗口主循环约 15~20 fps → 约 2 秒）。
    if (impl_->bench)
    {
        using ms_duration = std::chrono::duration<double, std::milli>;
        impl_->bench_ms += ms_duration(std::chrono::steady_clock::now() - bench_t0).count();
        ++impl_->bench_frames;
        if (impl_->bench_frames >= 30)
        {
            impl_->report_bench();
        }
    }

    // SyncInterval 由 vsync 决定（1 = 等垂直同步锁帧，0 = 立即呈现）。
    // Present 由 RenderEngine::render_frame 控制，便于窗口首帧跳过提交（GL 交换链
    // 在首帧仅 clear+Present 后会被破坏，导致后续 draw 全部丢弃）。
}

} // namespace pls
