// GeometryCache 实现：interleaved 顶点/索引缓冲打包与缓存（见 geometry_cache.h）。

#include "geometry_cache.h"

#include <cstdint>
#include <cstring>
#include <vector>

#include <pls/core/data.h>
#include <pls/nodes/geometry.h>

#include "material_util.h"
#include "vertex_layout.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"

namespace pls
{
namespace backend
{

GeometryCache::GeometryCache(Diligent::IRenderDevice* device) : device_(device) {}

GeometryCache::~GeometryCache() = default;

bool GeometryCache::ensure_cached_buffer(const char* name, const Data* data, CachedBuffer& cached,
                                         Diligent::BIND_FLAGS bind_flags,
                                         Diligent::Uint64 element_size)
{
    pls::ModifiedCount mc_state;
    mc_state.count = cached.modified;
    const bool changed = data->get_modified_count(mc_state);
    if (!cached.buffer || changed)
    {
        const Diligent::Uint64 data_size = data->data_size();
        Diligent::BufferDesc bd;
        bd.Name = name;
        bd.Size = data_size; // IMMUTABLE：缓冲大小必须等于初始数据大小
        bd.Usage = Diligent::USAGE_IMMUTABLE;
        bd.BindFlags = bind_flags;

        // 用 BufferData 在创建时上传初始数据（DG D3D12 推荐方式）。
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

Diligent::IBuffer* GeometryCache::ensure_interleaved(Geometry& geometry, float slice)
{
    Data* pos = geometry.vertex_array.get();
    if (pos == nullptr || !pos->data_available())
    {
        return nullptr;
    }

    const void* image_key = nullptr;
    const Image* img = base_color_image(geometry);
    if (img != nullptr && img->data && img->data->data_available())
    {
        image_key = img->data.get();
    }

    // 分离数组来源（打包内容的输入决定者）。
    Data* uv = geometry.tex_coord_array.get();
    Data* col = geometry.color_array.get();
    Data* nrm = geometry.normal_array.get();
    auto* col_ptr = (col != nullptr && col->data_available())
        ? static_cast<const std::uint8_t*>(col->data_pointer())
        : nullptr;
    const auto col_esz = col_ptr ? col->value_size() : 0u; // 期望 12（vec3）
    const auto* nrm_ptr = (nrm != nullptr && nrm->data_available())
        ? static_cast<const std::uint8_t*>(nrm->data_pointer())
        : nullptr;
    const auto nrm_esz = nrm_ptr ? nrm->value_size() : 0u; // 期望 12（vec3）

    // E3-b：材质主色系数折进每顶点 color（attribute 路线，per-geometry 常量冗余到顶点）。
    // 缓存键含 material/color/uv/normal 来源，杜绝共享 pos 但材质/UV/颜色/法线不同的
    // 几何串用缓冲。
    const pls::vec4 factor = base_color_factor(geometry);
    const float factor_rgb[3] = {factor.x, factor.y, factor.z};
    auto& cached = vertex_buffers_[{pos,
                                    uv != nullptr ? uv : nullptr,
                                    col != nullptr ? col : nullptr,
                                    nrm != nullptr ? nrm : nullptr,
                                    geometry.material.get(),
                                    image_key}];

    // 数据视为静态（DataVariance::StaticData），首次创建后永久复用。
    if (!cached.buffer)
    {
        const auto count = static_cast<size_t>(pos->value_count());
        std::vector<std::uint8_t> packed(count * pls::k_vertex_stride);

        const auto* pos_ptr = static_cast<const std::uint8_t*>(pos->data_pointer());
        const auto pos_esz = pos->value_size(); // 期望 12（vec3）

        const auto* uv_ptr = (uv != nullptr && uv->data_available())
            ? static_cast<const std::uint8_t*>(uv->data_pointer())
            : nullptr;
        const auto uv_esz = uv_ptr ? uv->value_size() : 0u; // 期望 8（vec2）

        const float white[3] = {1.0f, 1.0f, 1.0f};

        for (size_t i = 0; i < count; ++i)
        {
            std::uint8_t* dst = packed.data() + i * pls::k_vertex_stride;
            std::memcpy(dst + pls::k_pos_offset, pos_ptr + i * pos_esz, sizeof(float) * 3);
            if (uv_ptr)
            {
                std::memcpy(dst + pls::k_uv_offset, uv_ptr + i * uv_esz, sizeof(float) * 2);
            }
            else
            {
                std::memset(dst + pls::k_uv_offset, 0, sizeof(float) * 2);
            }
            // color = 顶点色（无则白）× 材质 base_color_factor.rgb（E3-b）。
            if (col_ptr)
            {
                const float* src = reinterpret_cast<const float*>(col_ptr + i * col_esz);
                auto* out = reinterpret_cast<float*>(dst + pls::k_color_offset);
                out[0] = src[0] * factor_rgb[0];
                out[1] = src[1] * factor_rgb[1];
                out[2] = src[2] * factor_rgb[2];
            }
            else
            {
                auto* out = reinterpret_cast<float*>(dst + pls::k_color_offset);
                out[0] = white[0] * factor_rgb[0];
                out[1] = white[1] * factor_rgb[1];
                out[2] = white[2] * factor_rgb[2];
            }
            // E.4：normal（无则兜底 (0,1,0)，有光照不黑死）。法线是逐顶点数据，
            // attribute 路线天然适配（GL 无 per-draw 状态可依赖）。
            if (nrm_ptr)
            {
                std::memcpy(dst + pls::k_normal_offset, nrm_ptr + i * nrm_esz, sizeof(float) * 3);
            }
            else
            {
                const float up[3] = {0.0f, 1.0f, 0.0f};
                std::memcpy(dst + pls::k_normal_offset, up, sizeof(float) * 3);
            }
            // slice 放内存末尾：与 DG AUTO offset（依 InputLayout element 序连续）一致
            //（slice 若插在 color 前会令 ATTRIB2 读到 slice → 贴图偏红/错乱）。
            std::memcpy(dst + pls::k_slice_offset, &slice, sizeof(float));
        }

        Diligent::BufferDesc bd;
        bd.Name = "InterleavedVertexBuffer";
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

Diligent::IBuffer* GeometryCache::ensure_index(const Data* indices)
{
    if (indices == nullptr || !indices->data_available())
    {
        return nullptr;
    }
    auto& idx_cache = index_buffers_[indices];
    if (!ensure_cached_buffer("IndexBuffer", indices, idx_cache, Diligent::BIND_INDEX_BUFFER,
                              indices->value_size()))
    {
        return nullptr;
    }
    return idx_cache.buffer.RawPtr();
}

void GeometryCache::invalidate_vertex_buffers()
{
    // 顶点缓冲里含 slice 层号，texture array 层序变化时须全部重打（索引不含 slice）。
    vertex_buffers_.clear();
}

} // namespace backend
} // namespace pls
