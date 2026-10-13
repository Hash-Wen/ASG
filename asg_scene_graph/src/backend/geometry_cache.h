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

#include <array>
#include <cstdint>
#include <cstdint>
#include <map>
#include <tuple>

#include <asg/maths/mat4.h>

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"

namespace asg
{

class Data;
class Geometry;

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

    // 打包并返回 geometry 的 interleaved 顶点缓冲（含 base/emissive/mr/occlusion/normal 五个 slice、
    // emissive 系数、PBR metallic/roughness、半透明 cutoff+系数 alpha、遮蔽强度、有效法线强度；
    // ST：world 矩阵烘焙位置/法线，默认单位=不烘焙）。失败/无顶点返回 nullptr。
    Diligent::IBuffer* ensure_interleaved(Geometry& geometry, float base_slice, float emissive_slice,
                                          float mr_slice, float occlusion_slice, float normal_slice,
                                          const asg::mat4& world = {});

    // 返回 indices 的索引缓冲（IMMUTABLE）。indices 为空返回 nullptr。
    Diligent::IBuffer* ensure_index(const Data* indices);

    // 纹理 array 重建后 slice 层序变化，顶点缓冲须全部重打。
    void invalidate_vertex_buffers();

private:
    // 按数据指针缓存一个 DG 缓冲 + 容量 + 修改计数（数据未变时复用，避免每帧重建）。
    struct CachedBuffer
    {
        Diligent::RefCntAutoPtr<Diligent::IBuffer> buffer;
        Diligent::Uint64 capacity = 0;
        uint32_t modified = ~0u;
    };

    // 确保 DG 缓冲与数据匹配（IMMUTABLE，Data::get_modified_count 判断变化）。见
    // 原 record_traversal 注释：IMMUTABLE 要求缓冲大小等于初始数据大小。
    bool ensure_cached_buffer(const char* name, const Data* data, CachedBuffer& cached,
                              Diligent::BIND_FLAGS bind_flags, Diligent::Uint64 element_size);

    Diligent::IRenderDevice* device_ = nullptr;

    // interleaved 顶点缓冲缓存 key：输入决定者指针 + **折入顶点的值**（世界矩阵 / 材质主色 /
    // 自发光系数 / 自定义参数 / PBR metallic+roughness / 半透明 cutoff+系数 alpha / 遮蔽强度 /
    // 有效法线强度）。
    // 任一输入不同（含同一几何挂不同 MT）都必须独立缓冲；折入值按**值**入键（material 指针无法
    // 区分"就地改值"）。
    // ⚠️ 折入值一律以 **IEEE-754 位模式**（`std::uint32_t`）入键，**不直接存 `float`**：
    //    浮点的 `<` 在 NaN 下不满足严格弱序 → `std::map` 行为未定义
    //    （2026-09-11 对抗审查 MED-002；`Material::shader_params` 是公共 API 字段，写 NaN 可达）。
    //    位模式是天然全序，且与数值序一致。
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
    std::map<VertexBufferKey, CachedBuffer> vertex_buffers_;

    // 按数据指针缓存各几何的索引缓冲（有索引时）。
    std::map<const void*, CachedBuffer> index_buffers_;
};

} // namespace backend
} // namespace asg
