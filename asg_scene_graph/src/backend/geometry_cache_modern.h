#pragma once

// backend 私有组件（v4 F.2a 现代端）：raw interleaved 顶点/索引缓冲打包与缓存。
//
// 与 GeometryCache（GL 兼容路径）相对：现代端顶点只含 pos + uv + color + normal（stride 44），
// **不烘焙世界矩阵、不折材质主色、不含 slice** —— 这三者走 per-draw uniform 槽（draw_item.h）。
// 由此缓存键不含矩阵值/材质/纹理：同一几何的多个实例共享同一顶点缓冲，材质参数或变换变化
// 不再触发顶点重打（结构红利，F.3 的容量与吞吐扩展的基础）。
//
// 顶点数据视为静态（DataVariance::StaticData）：首次创建后复用（索引按 modified 计数重建）。
//
// v6 `V6.3` `M3a`：与 `GeometryCache` 同构拆成**三段式**（`begin` / `prepare` / `commit`），
// 把纯数据的交错打包挪出渲染线程；`ensure_interleaved` 保留为三段的同步等价串联。

#include <cstdint>
#include <map>
#include <tuple>
#include <vector>

#include <asg/core/array.h>
#include <asg/core/ref_ptr.h>
#include <asg/nodes/morph.h> // v7 V7.5 P2: apply_morph

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"

namespace asg
{

class Data;
class Geometry;
class InstancingNode;

namespace backend
{

class GeometryCacheModern
{
public:
    // device：DG 渲染设备观察指针（生命周期归 RenderEngine）。
    explicit GeometryCacheModern(Diligent::IRenderDevice* device);
    ~GeometryCacheModern();
    GeometryCacheModern(const GeometryCacheModern&) = delete;
    GeometryCacheModern& operator=(const GeometryCacheModern&) = delete;

    // 顶点缓存键：pos/uv/color/normal 四个数据指针。**不含**世界矩阵/材质/纹理 slice
    // —— 这些走 per-draw uniform 槽，故同几何多实例可共享顶点缓冲。
    // ⚠️ **公开**（`M3a` 起）：三段式的 `VertexJob` 要带着它跨「编排器 → worker → 编排器」流转。
    // v7 `V7.5`：键里**必须**含 joints/weights 两个数组 —— 否则同 pos/uv/color/normal 但蒙皮数据不同的`r
// 两个几何会**错命中同一顶点缓冲**（改了看不见的哑巴 bug）。
using VertexBufferKey =
    std::tuple<const void*, const void*, const void*, const void*, const void*, const void*>;

    // 顶点打包的**纯输入**（`M3a`）：值 + 只读观察指针，不含 device、不含缓存状态
    //（现代端不烘矩阵/材质，故字段比 GL 版少得多）。
    struct VertexPrepInput
    {
        const std::uint8_t* position = nullptr;
        std::uint64_t position_stride = 0;
        const std::uint8_t* tex_coord = nullptr;
        std::uint64_t tex_coord_stride = 0;
        const std::uint8_t* color = nullptr;
        std::uint64_t color_stride = 0;
        const std::uint8_t* normal = nullptr;
        std::uint64_t normal_stride = 0;
        // v7 `V7.5` 蒙皮源数据（`Vec4Array` 的 float 视图）：nullptr ⇒ 打包成全 0
        // （零权重 = 不受骨骼影响；非蒙皮几何走另一份 VS，读不到也无害）。
        const std::uint8_t* joints = nullptr;
        std::uint64_t joints_stride = 0;
        const std::uint8_t* weights = nullptr;
        std::uint64_t weights_stride = 0;
        std::size_t vertex_count = 0;
    };

    // 一次顶点预热的流转件（语义同 `GeometryCache::VertexJob`）。
    struct VertexJob
    {
        VertexBufferKey key{};
        Geometry* geometry = nullptr;
        VertexPrepInput prep{};
        std::vector<std::uint8_t> packed;
        Diligent::IBuffer* hit_buffer = nullptr;
    };

    // 阶段 A 的三态结果（同 `GeometryCache::VertexStage`：`IBuffer*` 单返回分不清
    // "命中" 与 "这个几何没有顶点数据"）。
    enum class VertexStage
    {
        Ready,
        NeedPrep,
        Invalid,
    };

    // 阶段 A —— **渲染线程**：算键 + 查缓存。
    VertexStage begin_interleaved(Geometry& geometry, VertexJob& out_job);

    // 阶段 B —— **任意线程**（worker 可调）：纯数据打包，填 `job.packed`。
    // ⚠️ 不碰 `device_`、不碰缓存表、**不记账**（`upload_ms` 是进程级非原子累加器）。
    void prepare_interleaved(VertexJob& job) const;

    // 阶段 C —— **渲染线程**：IMMUTABLE 创建 + 插表 + 保活。返回缓冲（失败 nullptr）。
    Diligent::IBuffer* commit_interleaved(VertexJob& job);

    // 打包并返回 geometry 的 raw interleaved 顶点缓冲（pos/uv/color/normal，stride 44）。
    // 无顶点数据 / 创建失败返回 nullptr（调用方跳过该 draw）。
    // `M3a` 起 = `begin` → `prepare` → `commit` 的同步串联（预热段仍在用）。
    Diligent::IBuffer* ensure_interleaved(Geometry& geometry);

    // **只查不建**（v6 V6.3 M3b）：录制期用 —— 未命中（含"本帧被分帧额度挡住"）返回 nullptr，
    // 调用方**跳过该 draw**。几何不像贴图那样有兜底：顶点缓冲缺失就没有顶点可画。
    // 语义 = `begin_interleaved` 的三态里**只有 `Ready`** 才给缓冲（`Invalid` / `NeedPrep` 都 → nullptr）。
    // 额度 `0`（不限，默认）时预热段会建齐 ⇒ 这里必命中 ⇒ 与改动前逐位相同。
    Diligent::IBuffer* find_interleaved(Geometry& geometry);

    // 返回 indices 的索引缓冲（IMMUTABLE）。indices 为空返回 nullptr。
    Diligent::IBuffer* ensure_index(const Data* indices);

    // 实例缓冲（v6 `V6.5` 步 2，路线 A）：逐实例 `T`(12) + `R`(16) + `S`(12) 交错成 **stride 40**
    // 的一个顶点缓冲（绑**槽 1**；元素表见 `modern_pipeline.cpp` 的 `instance_elements`）。
    // 键 = 三个逐实例数组的数据指针（同顶点键的"只认指针"）；实例数 = `InstancingNode::instance_count()`。
    // ⚠️ 与顶点缓冲的**关键差异**：逐实例数据是**可动数据**（逐帧改它就是动画）⇒ 命中后仍按
    // `Data::get_modified_count` 判断是否需要重建，不做"一次创建永久复用"。
    // 返回 nullptr = 没有实例可画 / 数组数据不可用 / 创建失败 ⇒ 调用方跳过该 draw。
    Diligent::IBuffer* ensure_instances(const asg::InstancingNode& node);

    // **只查不建**（v6 `V6.5` 步 2 录制期）：语义同 `find_interleaved` 的 `M3b` 口径 ——
    // 未命中（含"本帧未预热到"/数据已变）返回 nullptr，调用方**跳过该 draw**；
    // worker 线程**不建资源、不写缓存**。命中判定含三个数组的修改计数与实例数。
    Diligent::IBuffer* find_instances(const asg::InstancingNode& node);

private:
    // 实例缓冲键：三个逐实例数组（T / R / S）的数据指针。
    using InstanceBufferKey = std::tuple<const void*, const void*, const void*>;

    // 实例缓冲查询件：`find_instances` / `ensure_instances` 的**唯一**查询输入（键 + 只读数组
    // 指针 + 脏检查基准 + 实例数）—— 两个入口共用同一份键/脏检查算术，避免两处漂移。
    struct InstanceProbe
    {
        InstanceBufferKey key{};
        const asg::Data* arrays[3] = {nullptr, nullptr, nullptr}; // T / R / S
        std::uint32_t modified[3] = {0u, 0u, 0u};
        std::uint32_t count = 0;
    };

    // 构造查询件；返回 false = 无实例 / 数组数据不可用（调用方一律返回 nullptr，不画）。
    bool build_instance_probe(const asg::InstancingNode& node, InstanceProbe& out) const;

    // 按查询件查表：**只读**（`map::find`，不插条目）+ 键/修改计数/实例数全匹配 ⇒ 返回缓冲。
    Diligent::IBuffer* query_instances(const InstanceProbe& probe) const;

    // 实例缓冲缓存条目：缓冲 + **三个**修改计数（任一变化 ⇒ 重建）+ 实例数 + 保活引用。
    struct CachedInstances
    {
        Diligent::RefCntAutoPtr<Diligent::IBuffer> buffer;
        std::uint32_t modified[3] = {~0u, ~0u, ~0u};
        std::uint32_t count = 0;
        // v6 V6.3 M2 保活口径（同 `CachedBuffer::keep_alive`）：条目持这三个 `Data` ⇒ 键有效。
        std::vector<asg::ref_ptr<const asg::Object>> keep_alive;
    };

    // 按数据指针缓存一个 DG 缓冲 + 容量 + 修改计数（数据未变时复用）。
    struct CachedBuffer
    {
        Diligent::RefCntAutoPtr<Diligent::IBuffer> buffer;
        Diligent::Uint64 capacity = 0;
        std::uint32_t modified = ~0u;
        // v6 V6.3 M2 保活（`mt_upload.md` §4.2；对齐 VSG"持有者持 ref_ptr"范式）：
        // 顶点条目持 `Geometry`（键 = pos/uv/color/normal 四个数组，全部由它派生）；
        // 索引条目持该 `Data`（键就是它）。⇒ 键不会指向已释放内存。
        // ⚠️ 只允许单向引用：场景对象**绝不**反向持缓存/SRB（否则成环永久泄漏）。
        std::vector<asg::ref_ptr<const asg::Object>> keep_alive;
    };

    // 确保 DG 缓冲与数据匹配（IMMUTABLE；Data::get_modified_count 判断变化）。
    bool ensure_cached_buffer(const char* name, const Data* data, CachedBuffer& cached,
                              Diligent::BIND_FLAGS bind_flags);

    Diligent::IRenderDevice* device_ = nullptr;

    std::map<VertexBufferKey, CachedBuffer> vertex_buffers_;

    // v7 `V7.5` P2：morph **静态权重**的派生顶点数组（按 `Geometry*` 缓存，只算一次）。
    // 值是**新数组**（指针变 ⇒ `VertexBufferKey` 天然失配），因此不会与基础缓冲互相污染。
    // v7 `V7.5` P3b-2：morph 的**代次**状态 —— 权重变了就 +1 ⇒ 顶点缓冲需要重新上传。
    struct MorphState
    {
        std::vector<float> weights;   // 上次求值用的权重（判"变没变"）
        ref_ptr<Vec3Array> positions; // 派生位置数组（**复用同一对象** ⇒ 顶点缓冲键稳定）
        std::uint32_t revision = 0;   // 每变一次 +1
        bool initialized = false;     // 权重全 0 时 positions 为空，需此标记避免反复重算
    };
    std::map<const Geometry*, MorphState> morph_positions_;

    // 返回派生的顶点数组；`nullptr` = 该几何没有启用 morph（沿用基础数组，逐位不变）。
    Data* morphed_positions(Geometry& geometry);

    // 按数据指针缓存各几何的索引缓冲（有索引时）。
    std::map<const void*, CachedBuffer> index_buffers_;

    // 实例缓冲（按三个逐实例数组的数据指针去重 ⇒ 同一份逐实例数据被多个实例组复用时共享缓冲）。
    std::map<InstanceBufferKey, CachedInstances> instance_buffers_;
};

} // namespace backend
} // namespace asg
