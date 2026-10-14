// GeometryCacheModern 实现：raw interleaved 顶点/索引缓冲打包与缓存（见 geometry_cache_modern.h）。

#include "geometry_cache_modern.h"

#include <cstddef>
#include <cstring>
#include <vector>

#include <asg/core/data.h>
#include <asg/nodes/geometry.h>

#include "upload_stats.h"
#include "vertex_layout.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"

namespace asg
{
namespace backend
{

GeometryCacheModern::GeometryCacheModern(Diligent::IRenderDevice* device) : device_(device) {}

GeometryCacheModern::~GeometryCacheModern() = default;

bool GeometryCacheModern::ensure_cached_buffer(const char* name, const Data* data, CachedBuffer& cached,
                                               Diligent::BIND_FLAGS bind_flags)
{
    asg::ModifiedCount mc_state;
    mc_state.count = cached.modified;
    const bool changed = data->get_modified_count(mc_state);
    if (!cached.buffer || changed)
    {
        // v6 V6.3 M1：本段 = 索引/顶点缓冲的 GPU 创建（上行耗时口径之一，见 upload_stats.h）。
        // 计时只放在**未命中分支**内 —— 命中不产生上行，计 0 才是口径本身，不是优化。
        const UploadScope upload_scope;
        const Diligent::Uint64 data_size = data->data_size();
        Diligent::BufferDesc bd;
        bd.Name = name;
        bd.Size = data_size; // IMMUTABLE：缓冲大小必须等于初始数据大小
        bd.Usage = Diligent::USAGE_IMMUTABLE;
        bd.BindFlags = bind_flags;

        Diligent::BufferData init_data;
        init_data.pData = data->data_pointer();
        init_data.DataSize = data_size;

        Diligent::RefCntAutoPtr<Diligent::IBuffer> new_buffer;
        device_->CreateBuffer(bd, &init_data, &new_buffer);
        if (!new_buffer)
        {
            return false;
        }
        cached.buffer = std::move(new_buffer);
        cached.capacity = data_size;
        cached.modified = mc_state.count;
        // v6 V6.3 M2 保活：索引缓冲的键就是该 `Data` ⇒ 条目持它以钉住键。
        cached.keep_alive.clear();
        cached.keep_alive.emplace_back(data);
    }
    return true;
}

// ---------------------------------------------------------------------------
// v6 V6.3 M3a：现代端顶点打包的**纯数据**实现（无 `device_` / 无缓存状态 / 不记账）
// ⇒ 可完整地在 worker 线程上跑（`prepare_interleaved` 只是它的薄壳）。
// 匿名命名空间：只服务本文件。`in` 里的指针是只读观察指针，生命周期由调用方保证。
// ---------------------------------------------------------------------------
namespace
{
std::vector<std::uint8_t> pack_vertices(const GeometryCacheModern::VertexPrepInput& in)
{
    const std::size_t count = in.vertex_count;
    std::vector<std::uint8_t> packed(count * asg::k_modern_vertex_stride);
    const float white[3] = {1.0f, 1.0f, 1.0f};

    for (std::size_t i = 0; i < count; ++i)
    {
        std::uint8_t* dst = packed.data() + i * asg::k_modern_vertex_stride;

        // 位置：原样（世界变换走 uniform 槽的 g_world）。
        std::memcpy(dst + asg::k_pos_offset, in.position + i * in.position_stride, sizeof(float) * 3);

        // uv：无则 0（贴图坐标为 0 时采样角落像素；无贴图几何走白层，颜色不受影响）。
        if (in.tex_coord != nullptr)
        {
            std::memcpy(dst + asg::k_uv_offset, in.tex_coord + i * in.tex_coord_stride, sizeof(float) * 2);
        }
        else
        {
            std::memset(dst + asg::k_uv_offset, 0, sizeof(float) * 2);
        }

        // 顶点色：原样（无则白）。材质主色系数**不在此相乘**——由 shader 用
        // g_base_color 相乘（对逐几何常量而言与插值可交换，结果与 GL 折入一致）。
        auto* out_color = reinterpret_cast<float*>(dst + asg::k_color_offset);
        if (in.color != nullptr)
        {
            std::memcpy(out_color, in.color + i * in.color_stride, sizeof(float) * 3);
        }
        else
        {
            out_color[0] = white[0];
            out_color[1] = white[1];
            out_color[2] = white[2];
        }

        // 法线：原样（无则兜底 (0,1,0)）。世界变换由 shader 用 g_normal（逆转置）完成。
        auto* out_normal = reinterpret_cast<float*>(dst + asg::k_normal_offset);
        if (in.normal != nullptr)
        {
            std::memcpy(out_normal, in.normal + i * in.normal_stride, sizeof(float) * 3);
        }
        else
        {
            out_normal[0] = 0.0f;
            out_normal[1] = 1.0f;
            out_normal[2] = 0.0f;
        }
    }
    return packed;
}
} // namespace

GeometryCacheModern::VertexStage GeometryCacheModern::begin_interleaved(Geometry& geometry,
                                                                       VertexJob& out_job)
{
    out_job = VertexJob{};

    Data* pos = geometry.vertex_array.get();
    if (pos == nullptr || !pos->data_available())
    {
        return VertexStage::Invalid;
    }

    Data* uv = geometry.tex_coord_array.get();
    Data* col = geometry.color_array.get();
    Data* nrm = geometry.normal_array.get();

    const VertexBufferKey key{pos, uv, col, nrm};
    auto& cached = vertex_buffers_[key];
    if (cached.buffer)
    {
        // 数据视为静态：首次创建后永久复用（材质/变换/纹理变化都不影响本缓冲内容）。
        out_job.hit_buffer = cached.buffer.RawPtr();
        return VertexStage::Ready;
    }

    // 未命中：填键 + 打包输入（阶段 B 只依赖这些值 / 只读指针）。
    out_job.key = key;
    out_job.geometry = &geometry;

    VertexPrepInput& prep = out_job.prep;
    const auto* uv_ptr = (uv != nullptr && uv->data_available())
        ? static_cast<const std::uint8_t*>(uv->data_pointer())
        : nullptr;
    const auto* col_ptr = (col != nullptr && col->data_available())
        ? static_cast<const std::uint8_t*>(col->data_pointer())
        : nullptr;
    const auto* nrm_ptr = (nrm != nullptr && nrm->data_available())
        ? static_cast<const std::uint8_t*>(nrm->data_pointer())
        : nullptr;
    prep.position = static_cast<const std::uint8_t*>(pos->data_pointer());
    prep.position_stride = pos->value_size(); // 期望 12（vec3）
    prep.vertex_count = static_cast<std::size_t>(pos->value_count());
    prep.tex_coord = uv_ptr;
    prep.tex_coord_stride = uv_ptr ? uv->value_size() : 0u; // 期望 8（vec2）
    prep.color = col_ptr;
    prep.color_stride = col_ptr ? col->value_size() : 0u; // 期望 12（vec3）
    prep.normal = nrm_ptr;
    prep.normal_stride = nrm_ptr ? nrm->value_size() : 0u; // 期望 12（vec3）
    return VertexStage::NeedPrep;
}

void GeometryCacheModern::prepare_interleaved(VertexJob& job) const
{
    // ⚠️ 只允许纯数据：不碰 `device_`、不碰 `vertex_buffers_`、不记账（worker 上写全局累加器
    // 是数据竞争，见 upload_stats.h）。
    job.packed = pack_vertices(job.prep);
}

Diligent::IBuffer* GeometryCacheModern::commit_interleaved(VertexJob& job)
{
    auto& cached = vertex_buffers_[job.key];
    if (!cached.buffer)
    {
        // v6 V6.3 M1：本段 = 顶点缓冲的 GPU 创建（上行耗时口径之一）。**只允许渲染线程**。
        const UploadScope upload_scope;
        Diligent::BufferDesc bd;
        bd.Name = "ModernInterleavedVertexBuffer";
        bd.Size = static_cast<Diligent::Uint64>(job.packed.size());
        bd.Usage = Diligent::USAGE_IMMUTABLE;
        bd.BindFlags = Diligent::BIND_VERTEX_BUFFER;
        Diligent::BufferData init_data;
        init_data.pData = job.packed.data();
        init_data.DataSize = bd.Size;

        Diligent::RefCntAutoPtr<Diligent::IBuffer> new_buffer;
        device_->CreateBuffer(bd, &init_data, &new_buffer);
        if (!new_buffer)
        {
            return nullptr;
        }
        cached.buffer = std::move(new_buffer);
        cached.capacity = bd.Size;
    }
    // v6 V6.3 M2 保活：顶点条目持 `Geometry`（键 = 其四个数组）⇒ 上游 release 后键仍有效。
    // 只在插入路径写一次（命中路径 keep_alive 已就位）。
    if (cached.keep_alive.empty() && job.geometry != nullptr)
    {
        cached.keep_alive.emplace_back(job.geometry);
    }
    return cached.buffer.RawPtr();
}

Diligent::IBuffer* GeometryCacheModern::ensure_interleaved(Geometry& geometry)
{
    // v6 V6.3 M3a：三段式的同步等价串联（录制路径仍走这里 ⇒ 与拆分前逐位等价）。
    VertexJob job;
    const VertexStage stage = begin_interleaved(geometry, job);
    if (stage == VertexStage::Invalid)
    {
        return nullptr;
    }
    if (stage == VertexStage::Ready)
    {
        return job.hit_buffer;
    }
    {
        // v6 V6.3 M1：本段 = CPU 交错打包（上行耗时口径之一）。同步路径在此记账；并行路径同一段
        // 墙钟由编排器在 `prep_pool.parallel_for` 外面记（阶段 B 本身不记账，见其注释）。
        const UploadScope upload_scope;
        prepare_interleaved(job);
    }
    return commit_interleaved(job);
}

Diligent::IBuffer* GeometryCacheModern::find_interleaved(Geometry& geometry)
{
    // **只查不建**（v6 V6.3 M3b）：阶段 A（算键 + 查缓存）本身就是只读的，未命中即返回 nullptr ——
    // 不打包、不建缓冲、不记账（`VertexJob` 只带一个空 vector，构造无分配）。
    VertexJob probe;
    const VertexStage stage = begin_interleaved(geometry, probe);
    return stage == VertexStage::Ready ? probe.hit_buffer : nullptr;
}

Diligent::IBuffer* GeometryCacheModern::ensure_index(const Data* indices)
{
    if (indices == nullptr || !indices->data_available())
    {
        return nullptr;
    }
    auto& idx_cache = index_buffers_[indices];
    if (!ensure_cached_buffer("ModernIndexBuffer", indices, idx_cache, Diligent::BIND_INDEX_BUFFER))
    {
        return nullptr;
    }
    return idx_cache.buffer.RawPtr();
}

} // namespace backend
} // namespace asg
