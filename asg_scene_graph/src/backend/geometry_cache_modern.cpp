// GeometryCacheModern 实现：raw interleaved 顶点/索引缓冲打包与缓存（见 geometry_cache_modern.h）。

#include "geometry_cache_modern.h"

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
    }
    return true;
}

Diligent::IBuffer* GeometryCacheModern::ensure_interleaved(Geometry& geometry)
{
    Data* pos = geometry.vertex_array.get();
    if (pos == nullptr || !pos->data_available())
    {
        return nullptr;
    }

    Data* uv = geometry.tex_coord_array.get();
    Data* col = geometry.color_array.get();
    Data* nrm = geometry.normal_array.get();

    auto& cached = vertex_buffers_[{pos, uv, col, nrm}];

    // 数据视为静态：首次创建后永久复用（材质/变换/纹理变化都不影响本缓冲内容）。
    if (!cached.buffer)
    {
        // v6 V6.3 M1：本段 = CPU 交错打包 + 顶点缓冲创建（上行耗时口径之一，见 upload_stats.h）。
        const UploadScope upload_scope;
        const auto count = static_cast<size_t>(pos->value_count());
        std::vector<std::uint8_t> packed(count * asg::k_modern_vertex_stride);

        const auto* pos_ptr = static_cast<const std::uint8_t*>(pos->data_pointer());
        const auto pos_esz = pos->value_size(); // 期望 12（vec3）

        const auto* uv_ptr = (uv != nullptr && uv->data_available())
            ? static_cast<const std::uint8_t*>(uv->data_pointer())
            : nullptr;
        const auto uv_esz = uv_ptr ? uv->value_size() : 0u; // 期望 8（vec2）

        const auto* col_ptr = (col != nullptr && col->data_available())
            ? static_cast<const std::uint8_t*>(col->data_pointer())
            : nullptr;
        const auto col_esz = col_ptr ? col->value_size() : 0u; // 期望 12（vec3）

        const auto* nrm_ptr = (nrm != nullptr && nrm->data_available())
            ? static_cast<const std::uint8_t*>(nrm->data_pointer())
            : nullptr;
        const auto nrm_esz = nrm_ptr ? nrm->value_size() : 0u; // 期望 12（vec3）

        const float white[3] = {1.0f, 1.0f, 1.0f};

        for (size_t i = 0; i < count; ++i)
        {
            std::uint8_t* dst = packed.data() + i * asg::k_modern_vertex_stride;

            // 位置：原样（世界变换走 uniform 槽的 g_world）。
            std::memcpy(dst + asg::k_pos_offset, pos_ptr + i * pos_esz, sizeof(float) * 3);

            // uv：无则 0（贴图坐标为 0 时采样角落像素；无贴图几何走白层，颜色不受影响）。
            if (uv_ptr)
            {
                std::memcpy(dst + asg::k_uv_offset, uv_ptr + i * uv_esz, sizeof(float) * 2);
            }
            else
            {
                std::memset(dst + asg::k_uv_offset, 0, sizeof(float) * 2);
            }

            // 顶点色：原样（无则白）。材质主色系数**不在此相乘**——由 shader 用
            // g_base_color 相乘（对逐几何常量而言与插值可交换，结果与 GL 折入一致）。
            auto* out_color = reinterpret_cast<float*>(dst + asg::k_color_offset);
            if (col_ptr)
            {
                std::memcpy(out_color, col_ptr + i * col_esz, sizeof(float) * 3);
            }
            else
            {
                out_color[0] = white[0];
                out_color[1] = white[1];
                out_color[2] = white[2];
            }

            // 法线：原样（无则兜底 (0,1,0)）。世界变换由 shader 用 g_normal（逆转置）完成。
            auto* out_normal = reinterpret_cast<float*>(dst + asg::k_normal_offset);
            if (nrm_ptr)
            {
                std::memcpy(out_normal, nrm_ptr + i * nrm_esz, sizeof(float) * 3);
            }
            else
            {
                out_normal[0] = 0.0f;
                out_normal[1] = 1.0f;
                out_normal[2] = 0.0f;
            }
        }

        Diligent::BufferDesc bd;
        bd.Name = "ModernInterleavedVertexBuffer";
        bd.Size = static_cast<Diligent::Uint64>(packed.size());
        bd.Usage = Diligent::USAGE_IMMUTABLE;
        bd.BindFlags = Diligent::BIND_VERTEX_BUFFER;
        Diligent::BufferData init_data;
        init_data.pData = packed.data();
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
    return cached.buffer.RawPtr();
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
