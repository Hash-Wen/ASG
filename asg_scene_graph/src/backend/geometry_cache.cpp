// GeometryCache 实现：interleaved 顶点/索引缓冲打包与缓存（见 geometry_cache.h）。

#include "geometry_cache.h"

#include <cstdint>
#include <cstring>
#include <vector>

#include <asg/core/data.h>
#include <asg/maths/transform.h>
#include <asg/nodes/geometry.h>

#include "material_util.h"
#include "upload_stats.h"
#include "vertex_layout.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"

namespace asg
{
namespace backend
{

GeometryCache::GeometryCache(Diligent::IRenderDevice* device) : device_(device) {}

GeometryCache::~GeometryCache() = default;

bool GeometryCache::ensure_cached_buffer(const char* name, const Data* data, CachedBuffer& cached,
                                         Diligent::BIND_FLAGS bind_flags,
                                         Diligent::Uint64 element_size)
{
    asg::ModifiedCount mc_state;
    mc_state.count = cached.modified;
    const bool changed = data->get_modified_count(mc_state);
    if (!cached.buffer || changed)
    {
        // v6 V6.3 M1：本段 = 索引/顶点缓冲的 GPU 创建（上行耗时口径之一，见 upload_stats.h）。
        const UploadScope upload_scope;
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

Diligent::IBuffer* GeometryCache::ensure_interleaved(Geometry& geometry, float base_slice,
                                                     float emissive_slice, float mr_slice,
                                                     float occlusion_slice, float normal_slice,
                                                     const asg::mat4& world)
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

    // v4 F.2b：自发光贴图来源（决定 emissive slice 是否有效）+ 自发光系数（折入顶点）。
    const void* emissive_image_key = nullptr;
    const Image* emissive_img = emissive_image(geometry);
    if (emissive_img != nullptr && emissive_img->data && emissive_img->data->data_available())
    {
        emissive_image_key = emissive_img->data.get();
    }
    // v5 G2 收尾：MR 贴图来源（决定 mr_slice 是否有效，且参与缓存键——同一几何换 MR 贴图须重打顶点）。
    const void* mr_image_key = nullptr;
    const Image* mr_img = metallic_roughness_image(geometry);
    if (mr_img != nullptr && mr_img->data && mr_img->data->data_available())
    {
        mr_image_key = mr_img->data.get();
    }
    // v6 批次 3 步 1：遮蔽贴图来源（决定 occlusion slice 是否有效，且参与缓存键——同一几何换
    // 遮蔽贴图须重打顶点，与 MR 同口径）。
    const void* occlusion_image_key = nullptr;
    const Image* occlusion_img = occlusion_image(geometry);
    if (occlusion_img != nullptr && occlusion_img->data && occlusion_img->data->data_available())
    {
        occlusion_image_key = occlusion_img->data.get();
    }
    // v6 批次 3 步 2：法线贴图来源（决定 normal slice 是否有效，且参与缓存键——同一几何换法线
    // 贴图须重打顶点，与 MR / 遮蔽同口径）。
    const void* normal_image_key = nullptr;
    const Image* normal_img = normal_image(geometry);
    if (normal_img != nullptr && normal_img->data && normal_img->data->data_available())
    {
        normal_image_key = normal_img->data.get();
    }
    const asg::vec4 emissive_value = emissive_factor(geometry);
    const float emissive_rgb[3] = {emissive_value.x, emissive_value.y, emissive_value.z};
    // v5 G2：PBR metallic/roughness——折入顶点（ATTRIB8）并参与缓存键（值按位模式入键）。
    const float metallic = metallic_factor(geometry);
    const float roughness = roughness_factor(geometry);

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
    // 缓存键含 material/color/uv/normal/贴图来源 + 世界矩阵值（ST）：同一几何挂不同
    // MT 变换结果不同，须独立缓冲。
    const asg::vec4 factor = base_color_factor(geometry);
    const float factor_rgb[3] = {factor.x, factor.y, factor.z};
    // 折入顶点的值一律以**位模式**入键（见 geometry_cache.h 注释：float 的 `<` 在 NaN 下非严格弱序）。
    auto bits_of = [](float value) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        return bits;
    };
    std::array<std::uint32_t, 16> world_key{};
    for (int c = 0; c < 4; ++c)
    {
        for (int r = 0; r < 4; ++r)
        {
            world_key[static_cast<size_t>(c) * 4 + static_cast<size_t>(r)] = bits_of(world.value[c][r]);
        }
    }
    const std::array<std::uint32_t, 3> factor_key{bits_of(factor_rgb[0]), bits_of(factor_rgb[1]),
                                                  bits_of(factor_rgb[2])};
    const asg::vec4 emissive_val = backend::emissive_factor(geometry);
    const std::array<std::uint32_t, 3> emissive_key{bits_of(emissive_val.x), bits_of(emissive_val.y),
                                                    bits_of(emissive_val.z)};
    // v4 F.4 收尾（验证实例）：自定义参数折入顶点（ATTRIB7），同一同按值入键。
    const asg::vec4 params = backend::shader_params(geometry);
    const std::array<std::uint32_t, 4> params_key{bits_of(params.value[0]), bits_of(params.value[1]),
                                                  bits_of(params.value[2]), bits_of(params.value[3])};
    // v5 G2：PBR metallic/roughness 折入顶点（ATTRIB8），同样按值入键——同一几何换材质参数
    // 必须得到独立缓冲（material 指针区分不了"就地改值"）。
    const std::array<std::uint32_t, 2> pbr_key{bits_of(metallic), bits_of(roughness)};
    // v6 批次 1：半透明（有效 cutoff + 主色系数 alpha + BLEND 开关）折入顶点（ATTRIB10），同样
    // 按值入键（同一几何改材质 alphaMode/alphaCutoff 必须重打顶点；**BLEND 开关也在键里**——
    // 它改变顶点数据本身，漏了会复用旧缓冲 ⇒ 混合静默不生效）。
    const float alpha_cutoff = effective_alpha_cutoff(geometry);
    const float blend_flag = uses_alpha_blend(geometry) ? 1.0f : 0.0f;
    const std::array<std::uint32_t, 3> alpha_key{bits_of(alpha_cutoff), bits_of(factor.w),
                                                 bits_of(blend_flag)};
    // v6 批次 3 步 1：遮蔽强度折入顶点（ATTRIB11.y），同样按值入键（同几何改 occlusionStrength
    // 须重打顶点）。slice 不入值键——它由贴图指针（已在键里）与 array 层序决定，array 重建时
    // invalidate_vertex_buffers() 已整体作废（同 base/emissive/mr 口径）。
    const float occlusion_strength = occlusion_factor(geometry);
    const std::array<std::uint32_t, 1> occlusion_key{bits_of(occlusion_strength)};
    // v6 批次 3 步 2：**有效法线强度**折入顶点（ATTRIB12.y），同样按值入键（同几何改
    // `normal_scale`／挂上／摘掉法线贴图都须重打顶点——后者已由 `normal_image_key` 覆盖，
    // 前者靠本值）。注意存的是 `effective_normal_scale`（**无贴图 ⇒ 0**）而非原始 `normal_scale`：
    // 顶点里折的就是它，键必须与折入值同源。
    const float normal_scale = effective_normal_scale(geometry);
    const std::array<std::uint32_t, 1> normal_key{bits_of(normal_scale)};
    auto& cached = vertex_buffers_[{pos,
                                    uv != nullptr ? uv : nullptr,
                                    col != nullptr ? col : nullptr,
                                    nrm != nullptr ? nrm : nullptr,
                                    geometry.material.get(),
                                    image_key,
                                    emissive_image_key,
                                    mr_image_key,
                                    occlusion_image_key,
                                    normal_image_key,
                                    world_key,
                                    factor_key,
                                    emissive_key,
                                    params_key,
                                    pbr_key,
                                    alpha_key,
                                    occlusion_key,
                                    normal_key}];

    // 数据视为静态（DataVariance::StaticData），首次创建后永久复用。
    if (!cached.buffer)
    {
        // v6 V6.3 M1：本段 = CPU 交错打包（含世界矩阵/材质折入）+ 顶点缓冲创建
        // （上行耗时口径之一，见 upload_stats.h）。
        const UploadScope upload_scope;
        const auto count = static_cast<size_t>(pos->value_count());
        std::vector<std::uint8_t> packed(count * asg::k_vertex_stride);

        const auto* pos_ptr = static_cast<const std::uint8_t*>(pos->data_pointer());
        const auto pos_esz = pos->value_size(); // 期望 12（vec3）

        const auto* uv_ptr = (uv != nullptr && uv->data_available())
            ? static_cast<const std::uint8_t*>(uv->data_pointer())
            : nullptr;
        const auto uv_esz = uv_ptr ? uv->value_size() : 0u; // 期望 8（vec2）

        const float white[3] = {1.0f, 1.0f, 1.0f};

        // ST：法线是方向（不受平移影响），但非均匀缩放下不能直接乘世界矩阵 3x3
        // 线性部分——那样法线会随缩放歪斜、不再垂直于表面。正确做法是乘该线性
        // 部分的**逆转置**（inverse transpose）：对纯旋转/均匀缩放其退化为原 3x3
        // 变换（结果一致），对非均匀缩放则保持法线语义。逆矩阵每个几何求一次，
        // 顶点循环只做 3x3 乘向量 + 归一化。
        const asg::mat3 normal_matrix = asg::transpose(asg::inverse_3x3(world));
        auto transform_direction = [&normal_matrix](const asg::vec3& n) {
            const asg::vec3 out = normal_matrix * n;
            const float len = asg::length(out);
            return (len > 1e-6f) ? asg::vec3{out.x / len, out.y / len, out.z / len} : out;
        };

        for (size_t i = 0; i < count; ++i)
        {
            std::uint8_t* dst = packed.data() + i * asg::k_vertex_stride;
            // 位置：p_world = world * p（齐次乘，含平移；矩阵库 operator* 处理 w=1）。
            asg::vec3 p;
            std::memcpy(&p, pos_ptr + i * pos_esz, sizeof(float) * 3);
            p = world * p;
            auto* out_pos = reinterpret_cast<float*>(dst + asg::k_pos_offset);
            out_pos[0] = p.x;
            out_pos[1] = p.y;
            out_pos[2] = p.z;
            if (uv_ptr)
            {
                std::memcpy(dst + asg::k_uv_offset, uv_ptr + i * uv_esz, sizeof(float) * 2);
            }
            else
            {
                std::memset(dst + asg::k_uv_offset, 0, sizeof(float) * 2);
            }
            // color = 顶点色（无则白）× 材质 base_color_factor.rgb（E3-b）。
            if (col_ptr)
            {
                const float* src = reinterpret_cast<const float*>(col_ptr + i * col_esz);
                auto* out = reinterpret_cast<float*>(dst + asg::k_color_offset);
                out[0] = src[0] * factor_rgb[0];
                out[1] = src[1] * factor_rgb[1];
                out[2] = src[2] * factor_rgb[2];
            }
            else
            {
                auto* out = reinterpret_cast<float*>(dst + asg::k_color_offset);
                out[0] = white[0] * factor_rgb[0];
                out[1] = white[1] * factor_rgb[1];
                out[2] = white[2] * factor_rgb[2];
            }
            // E.4 normal + ST 世界变换：源法线（无则兜底 (0,1,0)）经 3x3 线性部分变换
            // 并归一化。attribute 路线天然适配（GL 无 per-draw 状态可依赖）。
            asg::vec3 n{0.0f, 1.0f, 0.0f};
            if (nrm_ptr)
            {
                std::memcpy(&n, nrm_ptr + i * nrm_esz, sizeof(float) * 3);
            }
            n = transform_direction(n);
            auto* out_normal = reinterpret_cast<float*>(dst + asg::k_normal_offset);
            out_normal[0] = n.x;
            out_normal[1] = n.y;
            out_normal[2] = n.z;
            // slice 放内存末尾：与 DG AUTO offset（依 InputLayout element 序连续）一致
            //（slice 若插在 color 前会令 ATTRIB2 读到 slice → 贴图偏红/错乱）。
            std::memcpy(dst + asg::k_slice_offset, &base_slice, sizeof(float));
            // v4 F.2b：自发光贴图 slice + 自发光系数（系数为逐几何常量，按顶点冗余表达，
            // 与 GL 的 attribute 折入惯例一致）。
            std::memcpy(dst + asg::k_emissive_slice_offset, &emissive_slice, sizeof(float));
            // v5 G2：MR 贴图 array slice（ATTRIB9；无 MR 贴图时为白层 → 采样 (1,1) 零扰动）。
            std::memcpy(dst + asg::k_mr_slice_offset, &mr_slice, sizeof(float));
            auto* out_emissive = reinterpret_cast<float*>(dst + asg::k_emissive_offset);
            out_emissive[0] = emissive_rgb[0];
            out_emissive[1] = emissive_rgb[1];
            out_emissive[2] = emissive_rgb[2];
            // v4 F.4 收尾（验证实例）：自定义参数折入顶点（ATTRIB7，float4）——GL 无 per-draw
            // uniform 通道，故与 emissive 同路线（逐几何常量按顶点冗余）。
            std::memcpy(dst + asg::k_params_offset, params.value, sizeof(params.value));
            // v5 G2：PBR metallic/roughness 折入顶点（ATTRIB8，float2）——与 emissive/params 同路线
            //（DG GL 无 per-draw uniform 通道；逐几何常量按顶点冗余表达）。
            auto* out_pbr = reinterpret_cast<float*>(dst + asg::k_pbr_offset);
            out_pbr[0] = metallic;
            out_pbr[1] = roughness;
            // v6 批次 1：半透明（ATTRIB10，float3）——x = **有效** cutoff（非 MASK ⇒ 0 ⇒
            // shader 的 `clip(a - 0)` 永不触发，既有画面逐位不变的构造性保证）；y = 主色系数
            // alpha（GL 端主色只折 RGB，见上方 out_color；glTF 语义 alpha = 贴图 .a × 系数 .a）；
            // z = BLEND 开关（1.0 ⇒ PS 输出真 alpha 供 PSO 混合）。
            auto* out_alpha = reinterpret_cast<float*>(dst + asg::k_alpha_offset);
            out_alpha[0] = alpha_cutoff;
            out_alpha[1] = factor.w;
            out_alpha[2] = blend_flag;
            // v6 批次 3 步 1：遮蔽（ATTRIB11，float2）——x = array slice（无贴图 = 白层 ⇒ 采样
            // .r = 1），y = 遮蔽强度（规范默认 1.0）。PS 只乘环境 / 间接光项（glTF 语义；
            // 对齐现代端 record.hlsl:167-170）。
            auto* out_occlusion = reinterpret_cast<float*>(dst + asg::k_occlusion_offset);
            out_occlusion[0] = occlusion_slice;
            out_occlusion[1] = occlusion_strength;
            // v6 批次 3 步 2：法线贴图（ATTRIB12，float2）——x = array slice（无贴图 = 白层，反正
            // y = 0 时 PS 短路、采样值不参与结果），y = **有效**法线强度（**无贴图 ⇒ 0**）。
            // PS 侧 `asg_normal_map`：y == 0 ⇒ 首行直接返回几何法线 ⇒ 逐位不变（构造性零扰动）。
            auto* out_normal_map = reinterpret_cast<float*>(dst + asg::k_normal_map_offset);
            out_normal_map[0] = normal_slice;
            out_normal_map[1] = normal_scale;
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
} // namespace asg
