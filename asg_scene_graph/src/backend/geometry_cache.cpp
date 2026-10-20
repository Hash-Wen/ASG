// GeometryCache 实现：interleaved 顶点/索引缓冲打包与缓存（见 geometry_cache.h）。

#include "geometry_cache.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include <asg/core/data.h>
#include <asg/maths/transform.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/instancing_node.h>

#include "material_util.h"
#include "scene_collect.h" // `instance_matrix`（逐实例局部变换的**唯一**算式：展开档 / 实例化档 / 着色器同源）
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
        // v6 V6.3 M2 保活：索引缓冲的键就是该 `Data` ⇒ 条目持它以钉住键（上游 release 不悬垂）。
        cached.keep_alive.clear();
        cached.keep_alive.emplace_back(data);
    }
    return true;
}

// ---------------------------------------------------------------------------
// v6 V6.3 M3a：顶点打包的**纯数据**实现
//
// 从原 `ensure_interleaved` 的内联段整体拎出来。它是本文件最重的 CPU 工作，而它
// **不碰 `device_`、不碰缓存表、不记账** ⇒ 可以完整地在 worker 线程上跑
//（`prepare_interleaved` 只是它的薄壳）。
//
// 放匿名命名空间：只服务本文件，不进头（调用方一律经 `prepare_interleaved`）。
// ⚠️ `in` 里的指针是**只读观察指针**，生命周期由调用方保证（见 VertexPrepInput 注释）。
// ---------------------------------------------------------------------------
namespace
{
std::vector<std::uint8_t> pack_vertices(const GeometryCache::VertexPrepInput& in)
{
    const std::size_t count = in.vertex_count;
    std::vector<std::uint8_t> packed(count * asg::k_vertex_stride);

    // ST：法线是方向（不受平移影响），但非均匀缩放下不能直接乘世界矩阵 3x3
    // 线性部分——那样法线会随缩放歪斜、不再垂直于表面。正确做法是乘该线性
    // 部分的**逆转置**（inverse transpose）：对纯旋转/均匀缩放其退化为原 3x3
    // 变换（结果一致），对非均匀缩放则保持法线语义。逆矩阵每个几何求一次，
    // 顶点循环只做 3x3 乘向量 + 归一化。
    const asg::mat3 normal_matrix = asg::transpose(asg::inverse_3x3(in.world));
    auto transform_direction = [&normal_matrix](const asg::vec3& n) {
        const asg::vec3 out = normal_matrix * n;
        const float len = asg::length(out);
        return (len > 1e-6f) ? asg::vec3{out.x / len, out.y / len, out.z / len} : out;
    };

    const float white[3] = {1.0f, 1.0f, 1.0f};
    for (std::size_t i = 0; i < count; ++i)
    {
        std::uint8_t* dst = packed.data() + i * asg::k_vertex_stride;
        // 位置：p_world = world * p（齐次乘，含平移；矩阵库 operator* 处理 w=1）。
        asg::vec3 p;
        std::memcpy(&p, in.position + i * in.position_stride, sizeof(float) * 3);
        p = in.world * p;
        auto* out_pos = reinterpret_cast<float*>(dst + asg::k_pos_offset);
        out_pos[0] = p.x;
        out_pos[1] = p.y;
        out_pos[2] = p.z;
        if (in.tex_coord != nullptr)
        {
            std::memcpy(dst + asg::k_uv_offset, in.tex_coord + i * in.tex_coord_stride, sizeof(float) * 2);
        }
        else
        {
            std::memset(dst + asg::k_uv_offset, 0, sizeof(float) * 2);
        }
        // color = 顶点色（无则白）× 材质 base_color_factor.rgb（E3-b）。
        if (in.color != nullptr)
        {
            const float* src = reinterpret_cast<const float*>(in.color + i * in.color_stride);
            auto* out = reinterpret_cast<float*>(dst + asg::k_color_offset);
            out[0] = src[0] * in.factor_rgb[0];
            out[1] = src[1] * in.factor_rgb[1];
            out[2] = src[2] * in.factor_rgb[2];
        }
        else
        {
            auto* out = reinterpret_cast<float*>(dst + asg::k_color_offset);
            out[0] = white[0] * in.factor_rgb[0];
            out[1] = white[1] * in.factor_rgb[1];
            out[2] = white[2] * in.factor_rgb[2];
        }
        // E.4 normal + ST 世界变换：源法线（无则兜底 (0,1,0)）经 3x3 线性部分变换
        // 并归一化。attribute 路线天然适配（GL 无 per-draw 状态可依赖）。
        asg::vec3 n{0.0f, 1.0f, 0.0f};
        if (in.normal != nullptr)
        {
            std::memcpy(&n, in.normal + i * in.normal_stride, sizeof(float) * 3);
        }
        n = transform_direction(n);
        auto* out_normal = reinterpret_cast<float*>(dst + asg::k_normal_offset);
        out_normal[0] = n.x;
        out_normal[1] = n.y;
        out_normal[2] = n.z;
        // slice 放内存末尾：与 DG AUTO offset（依 InputLayout element 序连续）一致
        //（slice 若插在 color 前会令 ATTRIB2 读到 slice → 贴图偏红/错乱）。
        std::memcpy(dst + asg::k_slice_offset, &in.base_slice, sizeof(float));
        // v4 F.2b：自发光贴图 slice + 自发光系数（系数为逐几何常量，按顶点冗余表达，
        // 与 GL 的 attribute 折入惯例一致）。
        std::memcpy(dst + asg::k_emissive_slice_offset, &in.emissive_slice, sizeof(float));
        // v5 G2：MR 贴图 array slice（ATTRIB9；无 MR 贴图时为白层 → 采样 (1,1) 零扰动）。
        std::memcpy(dst + asg::k_mr_slice_offset, &in.mr_slice, sizeof(float));
        auto* out_emissive = reinterpret_cast<float*>(dst + asg::k_emissive_offset);
        out_emissive[0] = in.emissive_rgb[0];
        out_emissive[1] = in.emissive_rgb[1];
        out_emissive[2] = in.emissive_rgb[2];
        // v4 F.4 收尾（验证实例）：自定义参数折入顶点（ATTRIB7，float4）——GL 无 per-draw
        // uniform 通道，故与 emissive 同路线（逐几何常量按顶点冗余）。
        std::memcpy(dst + asg::k_params_offset, in.params, sizeof(in.params));
        // v5 G2：PBR metallic/roughness 折入顶点（ATTRIB8，float2）——与 emissive/params 同路线
        //（DG GL 无 per-draw uniform 通道；逐几何常量按顶点冗余表达）。
        auto* out_pbr = reinterpret_cast<float*>(dst + asg::k_pbr_offset);
        out_pbr[0] = in.metallic;
        out_pbr[1] = in.roughness;
        // v6 批次 1：半透明（ATTRIB10，float3）——x = **有效** cutoff（非 MASK ⇒ 0 ⇒
        // shader 的 `clip(a - 0)` 永不触发，既有画面逐位不变的构造性保证）；y = 主色系数
        // alpha（GL 端主色只折 RGB，见上方 out_color；glTF 语义 alpha = 贴图 .a × 系数 .a）；
        // z = BLEND 开关（1.0 ⇒ PS 输出真 alpha 供 PSO 混合）。
        auto* out_alpha = reinterpret_cast<float*>(dst + asg::k_alpha_offset);
        out_alpha[0] = in.alpha_cutoff;
        out_alpha[1] = in.alpha_factor;
        out_alpha[2] = in.blend_flag;
        // v6 批次 3 步 1：遮蔽（ATTRIB11，float2）——x = array slice（无贴图 = 白层 ⇒ 采样
        // .r = 1），y = 遮蔽强度（规范默认 1.0）。PS 只乘环境 / 间接光项（glTF 语义；
        // 对齐现代端 record.hlsl:167-170）。
        auto* out_occlusion = reinterpret_cast<float*>(dst + asg::k_occlusion_offset);
        out_occlusion[0] = in.occlusion_slice;
        out_occlusion[1] = in.occlusion_strength;
        // v6 批次 3 步 2：法线贴图（ATTRIB12，float2）——x = array slice（无贴图 = 白层，反正
        // y = 0 时 PS 短路、采样值不参与结果），y = **有效**法线强度（**无贴图 ⇒ 0**）。
        // PS 侧 `asg_normal_map`：y == 0 ⇒ 首行直接返回几何法线 ⇒ 逐位不变（构造性零扰动）。
        auto* out_normal_map = reinterpret_cast<float*>(dst + asg::k_normal_map_offset);
        out_normal_map[0] = in.normal_slice;
        out_normal_map[1] = in.normal_scale;
    }
    return packed;
}
} // namespace

GeometryCache::VertexStage GeometryCache::begin_interleaved(Geometry& geometry, float base_slice,
                                                            float emissive_slice, float mr_slice,
                                                            float occlusion_slice, float normal_slice,
                                                            const asg::mat4& world, VertexJob& out_job)
{
    out_job = VertexJob{};

    Data* pos = geometry.vertex_array.get();
    if (pos == nullptr || !pos->data_available())
    {
        return VertexStage::Invalid;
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

    auto make_key = [&]() {
        return VertexBufferKey{pos,
                               uv,
                               col,
                               nrm,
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
                               normal_key};
    };

    auto& cached = vertex_buffers_[make_key()];
    if (cached.buffer)
    {
        // 命中：数据视为静态（DataVariance::StaticData），首次创建后永久复用。
        out_job.hit_buffer = cached.buffer.RawPtr();
        return VertexStage::Ready;
    }

    // 未命中：填键 + **打包输入**（阶段 B 只依赖这些值 / 只读指针，不依赖缓存与 device）。
    out_job.key = make_key();
    out_job.geometry = &geometry;

    VertexPrepInput& prep = out_job.prep;
    prep.position = static_cast<const std::uint8_t*>(pos->data_pointer());
    prep.position_stride = pos->value_size(); // 期望 12（vec3）
    prep.vertex_count = static_cast<std::size_t>(pos->value_count());
    const auto* uv_ptr = (uv != nullptr && uv->data_available())
        ? static_cast<const std::uint8_t*>(uv->data_pointer())
        : nullptr;
    prep.tex_coord = uv_ptr;
    prep.tex_coord_stride = uv_ptr ? uv->value_size() : 0u; // 期望 8（vec2）
    prep.color = col_ptr;
    prep.color_stride = col_esz;
    prep.normal = nrm_ptr;
    prep.normal_stride = nrm_esz;
    prep.world = world;
    prep.base_slice = base_slice;
    prep.emissive_slice = emissive_slice;
    prep.mr_slice = mr_slice;
    prep.occlusion_slice = occlusion_slice;
    prep.normal_slice = normal_slice;
    prep.factor_rgb[0] = factor_rgb[0];
    prep.factor_rgb[1] = factor_rgb[1];
    prep.factor_rgb[2] = factor_rgb[2];
    prep.emissive_rgb[0] = emissive_rgb[0];
    prep.emissive_rgb[1] = emissive_rgb[1];
    prep.emissive_rgb[2] = emissive_rgb[2];
    prep.params[0] = params.value[0];
    prep.params[1] = params.value[1];
    prep.params[2] = params.value[2];
    prep.params[3] = params.value[3];
    prep.metallic = metallic;
    prep.roughness = roughness;
    prep.alpha_cutoff = alpha_cutoff;
    prep.alpha_factor = factor.w;
    prep.blend_flag = blend_flag;
    prep.occlusion_strength = occlusion_strength;
    prep.normal_scale = normal_scale;
    return VertexStage::NeedPrep;
}

void GeometryCache::prepare_interleaved(VertexJob& job) const
{
    // ⚠️ 本函数**只允许纯数据**：不碰 `device_`、不碰 `vertex_buffers_`、不记账
    //（`upload_ms` 是进程级非原子累加器，worker 上写即数据竞争）。
    job.packed = pack_vertices(job.prep);
}

Diligent::IBuffer* GeometryCache::commit_interleaved(VertexJob& job)
{
    auto& cached = vertex_buffers_[job.key];
    if (!cached.buffer)
    {
        // v6 V6.3 M1：本段 = 顶点缓冲的 GPU 创建（上行耗时口径之一，见 upload_stats.h）。
        // ⚠️ **只允许渲染线程**（GL 的 `CreateBuffer` 需要 current context）。
        const UploadScope upload_scope;
        Diligent::BufferDesc bd;
        bd.Name = "InterleavedVertexBuffer";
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
    // v6 V6.3 M2 保活：顶点条目持**顶层源对象** `Geometry` —— 键里的指针（四个数组 / `material` /
    // 五张贴图像素 `Data`）全部由它派生，持它一次性钉住全部键引用（上游 release 后仍可安全命中）。
    // 只在插入路径上写一次（命中路径 keep_alive 已就位，重复 push 会白涨引用计数）。
    if (cached.keep_alive.empty() && job.geometry != nullptr)
    {
        cached.keep_alive.emplace_back(job.geometry);
    }
    return cached.buffer.RawPtr();
}

Diligent::IBuffer* GeometryCache::ensure_interleaved(Geometry& geometry, float base_slice,
                                                     float emissive_slice, float mr_slice,
                                                     float occlusion_slice, float normal_slice,
                                                     const asg::mat4& world)
{
    // v6 V6.3 M3a：三段式的**同步等价串联**（同一份代码，不复制逻辑）。录制路径仍走这里
    //（预热已建 ⇒ `begin` 命中即返回，与拆分前逐位等价）。
    VertexJob job;
    const VertexStage stage = begin_interleaved(geometry, base_slice, emissive_slice, mr_slice,
                                                occlusion_slice, normal_slice, world, job);
    if (stage == VertexStage::Invalid)
    {
        return nullptr;
    }
    if (stage == VertexStage::Ready)
    {
        return job.hit_buffer;
    }
    {
        // v6 V6.3 M1：本段 = CPU 交错打包（上行耗时口径之一）。**同步路径在此记账**；并行路径
        // 同一段墙钟由编排器在 `prep_pool.parallel_for` 外面记（阶段 B 本身不记账，见其注释）。
        const UploadScope upload_scope;
        prepare_interleaved(job);
    }
    return commit_interleaved(job);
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

Diligent::IBuffer* GeometryCache::ensure_instance_matrices(const asg::InstancingNode& node,
                                                           const asg::mat4& parent_world)
{
    const std::uint32_t count = node.instance_count();
    if (count == 0u)
    {
        return nullptr; // 无逐实例数据 ⇒ 不知道画几份 ⇒ 调用方不画（口径同 `InstancingNode`）
    }

    // 折入值以**位模式**入键（理由同 `VertexBufferKey`：NaN 下 `float` 的 `<` 非严格弱序）。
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
            world_key[static_cast<std::size_t>(c) * 4 + static_cast<std::size_t>(r)] =
                bits_of(parent_world.value[c][r]);
        }
    }

    // ⚠️ 键用**数组对象**指针（不是 `data_pointer()`）：缺省属性的空数组会让数据指针都是 nullptr
    // ⇒ 两个"只带平移"与"只带缩放"的节点会撞键（内容其实不同）。
    const asg::Data* arrays[3] = {node.translations.get(), node.rotations.get(), node.scales.get()};
    std::uint32_t modified[3] = {0u, 0u, 0u};
    for (std::size_t i = 0; i < 3u; ++i)
    {
        if (arrays[i] != nullptr)
        {
            asg::ModifiedCount mc_state;
            arrays[i]->get_modified_count(mc_state);
            modified[i] = mc_state.count;
        }
    }

    const InstanceMatrixKey key{node.translations.get(), node.rotations.get(), node.scales.get(), count, world_key};
    auto& cached = instance_matrix_buffers_[key];
    // 逐实例数据是**可动数据**（逐帧改 `T/R/S` 就是动画）⇒ 三个修改计数任一变化都要重打。
    const bool fresh = cached.buffer != nullptr && cached.count == count && cached.modified[0] == modified[0] &&
                       cached.modified[1] == modified[1] && cached.modified[2] == modified[2];
    if (fresh)
    {
        return cached.buffer.RawPtr();
    }

    // 打包：`W_i = parent · (T_i · R_i · S_i)` 的 **4×3**（行主序 12 floats）。⚠️ 与"展开档"
    //（`scene_collect.h` 的 `item.world * local`）以及着色器（`mul(a, p) + t`）**三者同源** ——
    // 差任何一处，实例化档与展开档的对拍都不会通过。
    // v7 `M3`：每实例 **4 个 float4**（16 floats）——
    //   [0..2] = 矩阵 3 行（VS 读，父级已烘焙）
    //   [3]    = (radius, color.rgb) —— **GL 版 cull CS 靠它取 center/radius**
    // 为什么不在 [0..2] 里腾地方：那 12 个数是 VS 的全部输入，加一位会破坏既有布局。
    constexpr std::size_t k_floats_per_instance = 16;
    // 单位立方体半对角线（`sqrt(3)/2`）—— 与世界端 `build_instance_gpu_data` 同口径。
    constexpr float k_unit_half_diagonal = 0.8660254f;
    std::vector<float> packed(static_cast<std::size_t>(count) * k_floats_per_instance);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        const asg::mat4 world = parent_world * backend::instance_matrix(node, i);
        float* dst = packed.data() + static_cast<std::size_t>(i) * k_floats_per_instance;
        for (int r = 0; r < 3; ++r)
        {
            // `mat4` 为列主序存储（`value[col][row]`）⇒ 行 r = (M(r,0), M(r,1), M(r,2), t_r)
            const auto row = static_cast<std::size_t>(r);
            dst[row * 4 + 0] = world.value[0][row];
            dst[row * 4 + 1] = world.value[1][row];
            dst[row * 4 + 2] = world.value[2][row];
            dst[row * 4 + 3] = world.value[3][row];
        }
        // 第 4 个 float4：包围球半径 + 逐实例颜色（cull CS 只读前两个分量里的 radius）。
        // 半径口径同现代端：`max(|S|) × 单位半对角线`；父级的缩放也要算进去，故从 `world` 取 3×3 的行长。
        // ⚠️ mat4 是**列主序**（`value[col][row]`）⇒ 行 r 的三个分量取 `value[0..2][r]`。
        const float sx = std::sqrt(world.value[0][0] * world.value[0][0]
                                   + world.value[1][0] * world.value[1][0]
                                   + world.value[2][0] * world.value[2][0]);
        const float sy = std::sqrt(world.value[0][1] * world.value[0][1]
                                   + world.value[1][1] * world.value[1][1]
                                   + world.value[2][1] * world.value[2][1]);
        const float sz = std::sqrt(world.value[0][2] * world.value[0][2]
                                   + world.value[1][2] * world.value[1][2]
                                   + world.value[2][2] * world.value[2][2]);
        const float max_scale = std::max({sx, sy, sz});
        const vec3 color = node.colors != nullptr ? (*node.colors)[i] : vec3(1.0f, 1.0f, 1.0f);
        dst[12] = max_scale * k_unit_half_diagonal;
        dst[13] = color.x;
        dst[14] = color.y;
        dst[15] = color.z;
    }

    // v6 V6.3 M1：本段 = 实例矩阵缓冲的 GPU 创建（上行耗时口径之一，同顶点/索引缓冲）。
    // ⚠️ **只允许渲染线程**（GL 的 `CreateBuffer` 需要 current context）——GL 录制路径本为单线程。
    const UploadScope upload_scope;
    Diligent::BufferDesc bd;
    bd.Name = "GlInstanceMatrixBuffer";
    bd.Size = static_cast<Diligent::Uint64>(packed.size() * sizeof(float));
    bd.Usage = Diligent::USAGE_IMMUTABLE;
    // v7 `M2`：逐实例矩阵改作 **StructuredBuffer**（VS 里 `g_instances`），不再当顶点缓冲 ——
    // 不再占用槽 1 的三个属性（GL 属性 16 → 13），给蒙皮/morph 腾额度。
    bd.BindFlags = Diligent::BIND_SHADER_RESOURCE;
    bd.Mode = Diligent::BUFFER_MODE_STRUCTURED;
    bd.ElementByteStride = 16u * sizeof(float); // v7 `M3`：每实例 4 个 float4（3 行矩阵 + radius/color）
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
    cached.modified[0] = modified[0];
    cached.modified[1] = modified[1];
    cached.modified[2] = modified[2];
    cached.count = count;
    // 保活（M2 口径）：键就是这三个数组对象 ⇒ 条目持它们（换数组 ⇒ 换键 ⇒ 新条目）。
    cached.keep_alive.clear();
    for (const asg::Data* array : arrays)
    {
        if (array != nullptr)
        {
            cached.keep_alive.emplace_back(array);
        }
    }
    return cached.buffer.RawPtr();
}

void GeometryCache::invalidate_vertex_buffers()
{
    // 顶点缓冲里含 slice 层号，texture array 层序变化时须全部重打（索引不含 slice）。
    vertex_buffers_.clear();
}

} // namespace backend
} // namespace asg
