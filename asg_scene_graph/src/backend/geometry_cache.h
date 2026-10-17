#pragma once

// backend 私有组件：interleaved 顶点缓冲 / 索引缓冲的打包与缓存。
//
// 职责（roadmap_v3 E.1.5 geometry_cache 拆分；E3-b 材质折色；ST Scene Transform）：
//   - 把 Geometry 分离顶点数组打包成单 vertex buffer（pos+uv+color+normal+slice，见
//     vertex_layout.h 常量）并缓存（key = pos/uv/color/normal/材质/贴图 指针 +
//     世界矩阵值）；
//   - 打包时把材质的 base_color_factor.rgb 折进每顶点的 color，把**世界矩阵**烘焙进
//     位置/法线（attribute 路线：per-draw uniform 在 DG GL 不可用，变换同样烘焙进
//     顶点而非按 draw 传矩阵，见 docs/troubleshooting/gl_backend.md §8.5）；
//   - 按数据指针缓存各几何的索引缓冲（IMMUTABLE，modified 变化时重建）；
//   - 纹理 array 重建后层序变化 → 编排器调 invalidate_vertex_buffers()。
//
// 与 TextureBank 解耦：打包所需的 slice 层号由**调用方**（编排器）从 TextureBank
// resolve_slice 后传入，本组件不认识纹理层序。
//
// v6 `V6.3` `M3a`：顶点准备拆成**三段式**（`begin` / `prepare` / `commit`）—— 理由见下方
// `VertexStage` 注释；`ensure_interleaved` 保留为三段的**同步等价串联**（录制路径仍在用它）。

#include <array>
#include <cstdint>
#include <map>
#include <tuple>
#include <vector>

#include <asg/core/ref_ptr.h>
#include <asg/maths/mat4.h>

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

class GeometryCache
{
public:
    // device：DG 渲染设备观察指针（生命周期归 RenderEngine）。
    explicit GeometryCache(Diligent::IRenderDevice* device);
    ~GeometryCache();
    GeometryCache(const GeometryCache&) = delete;
    GeometryCache& operator=(const GeometryCache&) = delete;

    // interleaved 顶点缓冲缓存 key：输入决定者指针 + **折入顶点的值**（世界矩阵 / 材质主色 /
    // 自发光系数 / 自定义参数 / PBR metallic+roughness / 半透明 cutoff+系数 alpha / 遮蔽强度 /
    // 有效法线强度）。
    // 任一输入不同（含同一几何挂不同 MT）都必须独立缓冲；折入值按**值**入键（material 指针无法
    // 区分"就地改值"）。
    // ⚠️ 折入值一律以 **IEEE-754 位模式**（`std::uint32_t`）入键，**不直接存 `float`**：
    //    浮点的 `<` 在 NaN 下不满足严格弱序 → `std::map` 行为未定义
    //    （2026-09-11 对抗审查 MED-002；`Material::shader_params` 是公共 API 字段，写 NaN 可达）。
    //    位模式是天然全序，且与数值序一致。
    // ⚠️ **公开**（`M3a` 起）：三段式的 `VertexJob` 要带着它跨「编排器 → worker → 编排器」流转。
    using VertexBufferKey = std::tuple<const void*, const void*, const void*, const void*,
                                       const void*, const void*, const void*, const void*,
                                       const void*,                   // occlusion_image_key（v6 批次 3 步 1）
                                       const void*,                   // normal_image_key（v6 批次 3 步 2）
                                       std::array<std::uint32_t, 16>, // world（列主序扁平化）
                                       std::array<std::uint32_t, 3>,  // base_color factor（.rgb）
                                       std::array<std::uint32_t, 3>,  // emissive factor（.rgb）
                                       std::array<std::uint32_t, 4>,  // shader_params（F.4 收尾）
                                       std::array<std::uint32_t, 2>,  // pbr（metallic/roughness，v5 G2）
                                       std::array<std::uint32_t, 3>,  // alpha（有效 cutoff / 系数 a / BLEND 开关，v6）
                                       std::array<std::uint32_t, 1>,  // occlusion 强度（v6 批次 3 步 1；slice 随贴图指针入键）
                                       std::array<std::uint32_t, 1>>; // 有效法线强度（v6 批次 3 步 2；slice 随贴图指针入键）

    // 顶点打包的**纯输入**（`M3a`）：全是值或**只读**观察指针，不含 device、不含缓存状态。
    // 存在的意义 = 让"打包"成为一个可搬去 worker 的纯函数（见 `prepare_interleaved`）。
    // ⚠️ 指针视图的生命周期由调用方保证（`Geometry` 在 `prepare_interleaved` 期间存活）。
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
        std::size_t vertex_count = 0;

        asg::mat4 world{};

        // 五个贴图 array slice（直接折进顶点；无贴图时由调用方传白层）。
        float base_slice = 0.0f;
        float emissive_slice = 0.0f;
        float mr_slice = 0.0f;
        float occlusion_slice = 0.0f;
        float normal_slice = 0.0f;
        // 折入顶点的逐几何常量（与 `VertexBufferKey` 里的位模式**同源**）。
        float factor_rgb[3] = {1.0f, 1.0f, 1.0f};
        float emissive_rgb[3] = {0.0f, 0.0f, 0.0f};
        float params[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float metallic = 1.0f;
        float roughness = 1.0f;
        float alpha_cutoff = 0.0f;
        float alpha_factor = 1.0f;
        float blend_flag = 0.0f;
        float occlusion_strength = 1.0f;
        float normal_scale = 0.0f;
    };

    // 一次顶点预热的**流转件**（`M3a`）：`begin` 在渲染线程填，`prepare` 在 worker 上跑，
    // `commit` 再回渲染线程。只在本帧内有效（`prep` 里的指针是观察指针）。
    struct VertexJob
    {
        VertexBufferKey key{};            // 阶段 A：缓存定位（commit 用）
        Geometry* geometry = nullptr;     // 阶段 A：保活对象（commit 写进 keep_alive）
        VertexPrepInput prep{};           // 阶段 A：打包输入
        std::vector<std::uint8_t> packed; // 阶段 B：打包结果（worker 只写这里）
        Diligent::IBuffer* hit_buffer = nullptr; // 阶段 A：命中时的现成缓冲（非空 ⇒ 无需 B/C）
    };

    // 阶段 A（`begin_interleaved`）的三态结果。为什么不是 `IBuffer*` 单返回：既要表达
    // "命中"，也要表达"这个几何根本没有顶点数据（跳过）"，二者都是 nullptr。
    enum class VertexStage
    {
        Ready,    // 命中：`job.hit_buffer` 有效，无需 B/C
        NeedPrep, // 未命中：`job` 的键与输入已填，走 B → C
        Invalid,  // 无顶点数据 / 数据不可用：调用方跳过该 draw
    };

    // 阶段 A —— **渲染线程**：算键 + 查缓存（命中即 `Ready`；未命中则把键与打包输入填进 `job`）。
    VertexStage begin_interleaved(Geometry& geometry, float base_slice, float emissive_slice,
                                  float mr_slice, float occlusion_slice, float normal_slice,
                                  const asg::mat4& world, VertexJob& out_job);

    // 阶段 B —— **任意线程**（worker 可调）：纯数据打包，填 `job.packed`。
    // ⚠️ 不碰 `device_`、不碰缓存表、**不记账**（`upload_ms` 是进程级全局累加器，非原子，
    //     worker 上写就是数据竞争 ⇒ 并行批次的那段墙钟由编排器在 `parallel_for` 外面记）。
    void prepare_interleaved(VertexJob& job) const;

    // 阶段 C —— **渲染线程**：IMMUTABLE 创建 + 插表 + 保活。返回缓冲（失败 nullptr）。
    Diligent::IBuffer* commit_interleaved(VertexJob& job);

    // 打包并返回 geometry 的 interleaved 顶点缓冲（含 base/emissive/mr/occlusion/normal 五个 slice、
    // emissive 系数、PBR metallic/roughness、半透明 cutoff+系数 alpha、遮蔽强度、有效法线强度；
    // ST：world 矩阵烘焙位置/法线，默认单位=不烘焙）。失败/无顶点返回 nullptr。
    // `M3a` 起 = `begin` → `prepare` → `commit` 的同步串联（录制路径仍在用：预热已建 ⇒ 命中即返回）。
    Diligent::IBuffer* ensure_interleaved(Geometry& geometry, float base_slice, float emissive_slice,
                                          float mr_slice, float occlusion_slice, float normal_slice,
                                          const asg::mat4& world = {});

    // 返回 indices 的索引缓冲（IMMUTABLE）。indices 为空返回 nullptr。
    Diligent::IBuffer* ensure_index(const Data* indices);

    // ===== 实例矩阵缓冲（v6 `V6.5` 步 3，GL 端专用）=====
    // 逐实例 `W_i = parent_world · (T_i · R_i · S_i)` 的 **4×3**（`k_instance_matrix_stride` = 48 B，
    // 行主序：行 r = `{ M(r,0), M(r,1), M(r,2), t_r }`），绑**槽 1**、步进 1（布局见
    // `scene_pipeline.cpp` 的实例化元素；着色器见 `resources/shaders/record_vs_gl_instanced.hlsl`）。
    //
    // 为什么 GL 端传"合成后的矩阵"而现代端传 T/R/S（40 B）：GL 端**没有** per-draw uniform 通道
    //（DG GL 不按 draw 重放状态），父级 `world` 无处可传；而 GL 的属性只剩 3 个余量（现 13 /
    // 上限 16）⇒ 只能在 CPU 侧预乘、整槽传下来。实测依据 = `docs/verification/instancing.md` **P7**。
    //
    // ⚠️ 与顶点缓冲的**关键差异**：本缓冲含**父级 world**（合成结果），故键里必须带它的位模式
    // —— 同一个 `InstancingNode` 挂在不同父级变换下（例如父节点在动画）必须各自重打。
    //（现代端的 T/R/S 缓冲不含父级 ⇒ 不需要这一维。）
    // 实例数为 0 ⇒ 返回 nullptr（调用方不画；口径同 `InstancingNode`）。
    Diligent::IBuffer* ensure_instance_matrices(const asg::InstancingNode& node, const asg::mat4& parent_world);

    // 纹理 array 重建后 slice 层序变化，顶点缓冲须全部重打。
    void invalidate_vertex_buffers();

private:
    // 按数据指针缓存一个 DG 缓冲 + 容量 + 修改计数（数据未变时复用，避免每帧重建）。
    struct CachedBuffer
    {
        Diligent::RefCntAutoPtr<Diligent::IBuffer> buffer;
        Diligent::Uint64 capacity = 0;
        uint32_t modified = ~0u;
        // v6 V6.3 M2 保活（`mt_upload.md` §4.2 / §10.2 Q1；对齐 VSG"持有者持 ref_ptr"范式）：
        // 本条目**持上游源对象的强引用** ⇒ 键里的指针不会指向已释放内存。
        //   - 顶点条目：持 `Geometry`（键的输入决定者全部由它派生：顶点/UV/颜色/法线数组、
        //     `material`、五张贴图的像素 `Data`）⇒ 持它就一次性钉住全部键引用；
        //   - 索引条目：持该 `Data`（键就是它）。
        // ⚠️ **只允许单向引用**：缓存持场景对象，场景对象**绝不**反向持缓存/SRB，否则成环永久泄漏。
        std::vector<asg::ref_ptr<const asg::Object>> keep_alive;
    };

    // 确保 DG 缓冲与数据匹配（IMMUTABLE，Data::get_modified_count 判断变化）。见
    // 原 record_traversal 注释：IMMUTABLE 要求缓冲大小等于初始数据大小。
    bool ensure_cached_buffer(const char* name, const Data* data, CachedBuffer& cached,
                              Diligent::BIND_FLAGS bind_flags, Diligent::Uint64 element_size);

    Diligent::IRenderDevice* device_ = nullptr;

    std::map<VertexBufferKey, CachedBuffer> vertex_buffers_;

    // 实例矩阵缓冲键 = (三个逐实例数组的**对象**指针, 实例数, **父级 world 位模式**)。
    // 用对象指针而非 `data_pointer()`：缺省属性的空数组会让后者都是 nullptr ⇒ 撞键。
    //
    // ⚠️ 用位模式而非 `float`：NaN 下 `float` 的 `<` 非严格弱序（同 `VertexBufferKey` 的理由）。
    // 位模式（而非 `float`）入键的理由同 `VertexBufferKey`：NaN 下 `float` 的 `<` 非严格弱序。
    using InstanceMatrixKey = std::tuple<const void*, const void*, const void*, std::uint32_t,
                                         std::array<std::uint32_t, 16>>;
    struct InstanceMatrixEntry
    {
        Diligent::RefCntAutoPtr<Diligent::IBuffer> buffer;
        // 逐实例数组是**可动数据**：就地改内容时键（指针）不变 ⇒ 必须靠三个 `get_modified_count`
        // 发现陈旧（口径同现代端 `GeometryCacheModern::query_instances`）。
        std::uint32_t modified[3] = {~0u, ~0u, ~0u};
        std::uint32_t count = 0;
        // M2 保活：键就是那三个数组 ⇒ 条目持它们（节点本身不进键，不必持）。
        std::vector<asg::ref_ptr<const asg::Object>> keep_alive;
    };
    std::map<InstanceMatrixKey, InstanceMatrixEntry> instance_matrix_buffers_;

    // 按数据指针缓存各几何的索引缓冲（有索引时）。
    std::map<const void*, CachedBuffer> index_buffers_;
};

} // namespace backend
} // namespace asg
