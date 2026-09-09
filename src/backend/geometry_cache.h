#pragma once

// backend 私有组件：interleaved 顶点缓冲 / 索引缓冲的打包与缓存。
//
// 职责（roadmap_v3 E.1.5 geometry_cache 拆分；E3-b 材质参数折色）：
//   - 把 Geometry 分离顶点数组打包成单 vertex buffer（pos+uv+color+slice，见
//     vertex_layout.h 常量）并缓存（key = pos/uv/color/材质/贴图 数据指针五元组）；
//   - 打包时把材质的 base_color_factor.rgb 折进每顶点的 color（attribute 路线，
//     DG GL 无法按 draw 改 uniform——per-geometry 常量按顶点冗余表达）；
//   - 按数据指针缓存各几何的索引缓冲（IMMUTABLE，modified 变化时重建）；
//   - 纹理 array 重建后层序变化 → 编排器调 invalidate_vertex_buffers()。
//
// 与 TextureBank 解耦：打包所需的 slice 层号由**调用方**（编排器）从 TextureBank
// resolve_slice 后传入，本组件不认识纹理层序。

#include <cstdint>
#include <map>
#include <tuple>

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"

namespace pls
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

    // 打包并返回 geometry 的 interleaved 顶点缓冲（含 slice）。失败返回 nullptr。
    // 无顶点数据返回 nullptr（调用方据此跳过该几何）。
    Diligent::IBuffer* ensure_interleaved(Geometry& geometry, float slice);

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

    // interleaved 顶点缓冲缓存：key = (pos, uv, color, normal, material, image) 指针六元组。
    // 打包内容含 slice 层号、「color × material.base_color_factor」与 normal，任一输入
    // 不同（尤其两个共享 pos 的 Geometry 挂不同材质/UV/颜色/法线）都必须独立缓冲，不得串用。
    std::map<std::tuple<const void*, const void*, const void*, const void*, const void*, const void*>,
             CachedBuffer>
        vertex_buffers_;

    // 按数据指针缓存各几何的索引缓冲（有索引时）。
    std::map<const void*, CachedBuffer> index_buffers_;
};

} // namespace backend
} // namespace pls
