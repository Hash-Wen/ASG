// GeometryCacheModern 实现：raw interleaved 顶点/索引缓冲打包与缓存（见 geometry_cache_modern.h）。

#include "geometry_cache_modern.h"

#include <cstddef>
#include <cstring>
#include <vector>

#include <asg/core/data.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/instancing_node.h>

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

        // v7 `V7.5` 蒙皮：`JOINTS_0`（UINT8×4，非归一化）+ `WEIGHTS_0`（UNORM8×4）。
        // 源是 `Vec4Array`（float 承载）：关节索引 0~255 精确可表示；权重 clamp 到 [0,1] 再 ×255。
        // 无蒙皮数据 ⇒ 全 0（关节 0 + 零权重；非蒙皮几何走另一份 VS，读不到也无害）。
        std::uint8_t* out_joints = dst + asg::k_joints_offset;
        std::uint8_t* out_weights = dst + asg::k_weights_offset;
        if (in.joints != nullptr)
        {
            const auto* src = reinterpret_cast<const float*>(in.joints + i * in.joints_stride);
            for (int c = 0; c < 4; ++c)
            {
                const float v = (src[c] > 0.0f) ? src[c] : 0.0f;
                out_joints[c] = static_cast<std::uint8_t>(v > 255.0f ? 255.0f : v); // 截断 = 向零取整
            }
        }
        else
        {
            std::memset(out_joints, 0, 4);
        }
        if (in.weights != nullptr)
        {
            const auto* src = reinterpret_cast<const float*>(in.weights + i * in.weights_stride);
            for (int c = 0; c < 4; ++c)
            {
                const float v = (src[c] > 0.0f) ? (src[c] < 1.0f ? src[c] : 1.0f) : 0.0f;
                out_weights[c] = static_cast<std::uint8_t>(v * 255.0f + 0.5f); // UNORM 编解码对称
            }
        }
        else
        {
            std::memset(out_weights, 0, 4);
        }
    }
    return packed;
}
} // namespace

namespace
{
// 逐实例交错打包：T(3f) + R(4f) + S(3f) + 颜色(3f) = 52 B（元素偏移 0 / 12 / 28 / 40 + stride 52，
// 与 `modern_pipeline.cpp` 的 `instance_elements` **一一对应**）。
// 缺省的逐实例分量写**单位值**（t=(0,0,0) / q=(0,0,0,1) / s=(1,1,1) / c=(1,1,1)）：着色器据此直接
// 合成，不需要任何分支 —— 口径同 `scene_collect.h::instance_matrix` 与 `gltf_read.cpp::read_instance_matrices`。
// ⚠️ 颜色乘 1 = 逐位不变（`x * 1.0f == x` 在 [0,1] 正常浮点上恒等）⇒ `colors` 空时对拍回归不破。
std::vector<std::uint8_t> pack_instances(const asg::InstancingNode& node)
{
    const std::uint32_t count = node.instance_count();
    std::vector<std::uint8_t> packed(static_cast<std::size_t>(count) * asg::k_instance_stride);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        auto* dst = reinterpret_cast<float*>(packed.data() + static_cast<std::size_t>(i) * asg::k_instance_stride);
        const asg::vec3 translation =
            node.translations != nullptr ? (*node.translations)[i] : asg::vec3(0.0f, 0.0f, 0.0f);
        const asg::vec4 rotation =
            node.rotations != nullptr ? (*node.rotations)[i] : asg::vec4(0.0f, 0.0f, 0.0f, 1.0f);
        const asg::vec3 scaling = node.scales != nullptr ? (*node.scales)[i] : asg::vec3(1.0f, 1.0f, 1.0f);
        const asg::vec3 color = node.colors != nullptr ? (*node.colors)[i] : asg::vec3(1.0f, 1.0f, 1.0f);
        dst[0] = translation.x;
        dst[1] = translation.y;
        dst[2] = translation.z;
        dst[3] = rotation.x;
        dst[4] = rotation.y;
        dst[5] = rotation.z;
        dst[6] = rotation.w;
        dst[7] = scaling.x;
        dst[8] = scaling.y;
        dst[9] = scaling.z;
        dst[10] = color.x;
        dst[11] = color.y;
        dst[12] = color.z;
    }
    return packed;
}
} // namespace

// v7 `V7.5` P2：morph 静态权重的派生顶点数组（每几何只算一次）。
//
// 诊断开关 `ASG_NO_MORPH=1` 直接禁用 —— 供门禁做"恒等对照"
//（权重全 0 时，开/关 morph 必须**逐位相同**；有权重时必须明显不同）。
Data* GeometryCacheModern::morphed_positions(Geometry& geometry)
{
    if (geometry.morph == nullptr || geometry.vertex_array == nullptr)
    {
        return nullptr;
    }
    if (std::getenv("ASG_NO_MORPH") != nullptr)
    {
        return nullptr; // 诊断：完全按基础形状
    }
    auto base = geometry.vertex_array.cast<Vec3Array>();
    if (base == nullptr)
    {
        return nullptr;
    }

    // 权重取**当前生效值**：静态资产回落到 `mesh.weights`，被 `weights` 通道驱动时用 `current_weights`。
    const float* weights = geometry.morph->effective_weights();
    const std::size_t weight_count = geometry.morph->effective_weight_count();

    MorphState& state = morph_positions_[&geometry];
    bool changed = !state.initialized || state.weights.size() != weight_count;
    for (std::size_t i = 0; !changed && i < weight_count; ++i)
    {
        changed = state.weights[i] != weights[i];
    }
    if (!changed)
    {
        return state.positions.get(); // 权重没变 ⇒ 复用（nullptr 也复用 ⇒ 不会反复尝试）
    }

    // ⚠️ 复用**同一个** `positions` 对象（指针稳定 ⇒ 顶点缓冲键不变）——
    // 若每次 new 一个新数组，键就变了，顶点缓冲会每帧新建（显存无上限增长）。
    ref_ptr<Vec3Array> derived = apply_morph(*base, *geometry.morph, weights, weight_count);
    state.positions = std::move(derived);
    state.weights.assign(weights, weights + weight_count);
    state.initialized = true;
    ++state.revision;
    return state.positions.get();
}

GeometryCacheModern::VertexStage GeometryCacheModern::begin_interleaved(Geometry& geometry,
                                                                       VertexJob& out_job)
{
    out_job = VertexJob{};

    Data* pos = geometry.vertex_array.get();
    if (pos == nullptr || !pos->data_available())
    {
        return VertexStage::Invalid;
    }

    // v7 `V7.5` P2：morph（**静态权重**档）—— 在打包前换成**派生**的顶点数组。
    // 为什么必须在打包前：`pack_vertices` 只认一个位置数组，且顶点缓冲缓存以数据指针为键。
    // 派生数组是新对象（指针变）⇒ 键天然失配 ⇒ 不会命中基础几何的缓冲。
    if (Data* morphed = morphed_positions(geometry); morphed != nullptr)
    {
        pos = morphed;
    }

    Data* uv = geometry.tex_coord_array.get();
    Data* col = geometry.color_array.get();
    Data* nrm = geometry.normal_array.get();
    Data* joints = geometry.joints_array.get();   // v7 `V7.5` 蒙皮（可空）
    Data* weights = geometry.weights_array.get();

    const VertexBufferKey key{pos, uv, col, nrm, joints, weights};
    auto& cached = vertex_buffers_[key];
    if (cached.buffer)
    {
        // v7 `V7.5` P3b-2：morph 的权重会变 ⇒ 命中也必须核对**代次**。
        // 代次相同 ⇒ 真的可以复用（绝大多数几何走这条，零额外开销）；
        // 不同 ⇒ 落到下面的 prep 路径重新打包（`commit_interleaved` 会重建缓冲）。
        const auto morph_state = morph_positions_.find(&geometry);
        const std::uint32_t wanted =
            (morph_state != morph_positions_.end()) ? morph_state->second.revision : 0u;
        if (cached.modified == wanted)
        {
            out_job.hit_buffer = cached.buffer.RawPtr();
            return VertexStage::Ready;
        }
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
    // ⚠️ 必须同时判 **count**：空数组（`value_count()==0`）的 `data_pointer()` 可能非空，
    // 只判"可用"会让下游 `memcpy` **越界读垃圾法线** ⇒ 立方体棱边出现怪亮线、面间明暗不连续（实测）。
    const auto* nrm_ptr = (nrm != nullptr && nrm->data_available() && nrm->value_count() > 0u)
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

    // v7 `V7.5` 蒙皮：`Vec4Array`（16 B/顶点）。
    const auto* joints_ptr = (joints != nullptr && joints->data_available())
        ? static_cast<const std::uint8_t*>(joints->data_pointer())
        : nullptr;
    const auto* weights_ptr = (weights != nullptr && weights->data_available())
        ? static_cast<const std::uint8_t*>(weights->data_pointer())
        : nullptr;
    prep.joints = joints_ptr;
    prep.joints_stride = joints_ptr ? joints->value_size() : 0u; // 期望 16（vec4）
    prep.weights = weights_ptr;
    prep.weights_stride = weights_ptr ? weights->value_size() : 0u; // 期望 16（vec4）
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

    // v7 `V7.5` P3b-2：被 `weights` 通道驱动的 morph 几何 —— 权重变了就作废旧缓冲重建。
    // （`USAGE_IMMUTABLE` 不能就地更新；P9 已实证 `DEFAULT + UpdateBuffer` 四端可行，
    //   后续优化成就地更新可省掉这里的每帧重建。）
    if (cached.buffer && job.geometry != nullptr && job.geometry->morph != nullptr)
    {
        cached.buffer.Release();
        cached.capacity = 0;
    }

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

    // 记下"这条缓冲对应哪个 morph 代次"（否则 `begin_interleaved` 会每帧都判为"变了"⇒ 每帧重建）。
    if (job.geometry != nullptr)
    {
        const auto state = morph_positions_.find(job.geometry);
        cached.modified = (state != morph_positions_.end()) ? state->second.revision : 0u;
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

bool GeometryCacheModern::build_instance_probe(const asg::InstancingNode& node, InstanceProbe& out) const
{
    out = InstanceProbe{};
    const std::uint32_t count = node.instance_count();
    if (count == 0u)
    {
        return false; // 无逐实例数据 ⇒ 不知道画几份 ⇒ 不画（口径同 `InstancingNode`）
    }
    out.count = count;
    out.arrays[0] = node.translations.get();
    out.arrays[1] = node.rotations.get();
    out.arrays[2] = node.scales.get();
    for (const asg::Data* array : out.arrays)
    {
        // 非空数组必须**取得到数据**：否则打包会读到空指针（几何侧由 `data_available()` 守同一关）。
        if (array != nullptr && !array->data_available())
        {
            return false;
        }
    }
    out.key = InstanceBufferKey{out.arrays[0] != nullptr ? out.arrays[0]->data_pointer() : nullptr,
                                out.arrays[1] != nullptr ? out.arrays[1]->data_pointer() : nullptr,
                                out.arrays[2] != nullptr ? out.arrays[2]->data_pointer() : nullptr};
    for (std::size_t i = 0; i < 3u; ++i)
    {
        // `get_modified_count(mc)` 把 mc 同步为**当前**计数（初值 0 与"从未 dirty"同值 ⇒ 取值正确）。
        asg::ModifiedCount mc_state;
        if (out.arrays[i] != nullptr)
        {
            out.arrays[i]->get_modified_count(mc_state);
        }
        out.modified[i] = mc_state.count;
    }
    return true;
}

Diligent::IBuffer* GeometryCacheModern::query_instances(const InstanceProbe& probe) const
{
    // ⚠️ 一律走 `find` 而**不**用 `operator[]`：本函数是"只查"语义，且录制期可能被多 worker 并发进入
    //（`operator[]` 会插条目 = 并发写 `std::map`）。
    const auto it = instance_buffers_.find(probe.key);
    if (it == instance_buffers_.end())
    {
        return nullptr;
    }
    const CachedInstances& cached = it->second;
    // 逐实例数据是**可动数据**：三个数组的修改计数任一变化（或实例数变化）⇒ 视为未命中。
    if (!cached.buffer || cached.count != probe.count)
    {
        return nullptr;
    }
    for (std::size_t i = 0; i < 3u; ++i)
    {
        if (cached.modified[i] != probe.modified[i])
        {
            return nullptr;
        }
    }
    return cached.buffer.RawPtr();
}

Diligent::IBuffer* GeometryCacheModern::find_instances(const asg::InstancingNode& node)
{
    InstanceProbe probe;
    if (!build_instance_probe(node, probe))
    {
        return nullptr;
    }
    return query_instances(probe);
}

Diligent::IBuffer* GeometryCacheModern::ensure_instances(const asg::InstancingNode& node)
{
    InstanceProbe probe;
    if (!build_instance_probe(node, probe))
    {
        return nullptr;
    }
    if (Diligent::IBuffer* hit = query_instances(probe))
    {
        return hit;
    }

    const std::vector<std::uint8_t> packed = pack_instances(node);

    // v6 V6.3 M1：本段 = 实例缓冲的 GPU 创建（上行耗时口径之一，同顶点/索引缓冲）。
    const UploadScope upload_scope;
    Diligent::BufferDesc bd;
    bd.Name = "ModernInstanceBuffer";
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
    // 只有本函数插表（**渲染线程**专有：worker 走 `find_instances`）。
    CachedInstances& cached = instance_buffers_[probe.key];
    cached.buffer = std::move(new_buffer);
    cached.modified[0] = probe.modified[0];
    cached.modified[1] = probe.modified[1];
    cached.modified[2] = probe.modified[2];
    cached.count = probe.count;
    // 保活（M2 口径）：键就是这三个数组 ⇒ 条目持它们，避免键指向已释放内存。
    cached.keep_alive.clear();
    for (const asg::Data* array : probe.arrays)
    {
        if (array != nullptr)
        {
            cached.keep_alive.emplace_back(array);
        }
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
