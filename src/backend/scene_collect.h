#pragma once

// backend 私有共享：场景遍历收集工具（单头实现）。
//
// GeometryCollector：沿场景树收集所有 Geometry 叶子并回调（对齐 VSG 遍历的收集语义）。
// collect_geometries / collect_image_keys 分别被 record_parallel（几何切块）与
// TextureBank（texture array 重建时的贴图收集）使用——两个组件共用同一遍历器，
// 避免各自重复实现 Visitor 派发。

#include <algorithm>
#include <vector>

#include <pls/app/view.h>
#include <pls/core/visitor.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>

#include "material_util.h"

namespace pls
{
namespace backend
{

// 场景遍历器：收集所有 Geometry，交给资源装配回调处理（绘制命令的发起端）。
class GeometryCollector : public Visitor
{
public:
    // 每遇到一个 Geometry 回调（参数为引用，生命周期持续到遍历结束）。
    using Handler = void (*)(Geometry&, void*);
    Handler handler = nullptr;
    void* user = nullptr;

    void apply(Group& group) override
    {
        for (const auto& child : group.children())
        {
            if (child)
            {
                child->accept(*this);
            }
        }
    }

    void apply(View& view) override
    {
        // View 继承 Group，双重派发会精确分发到 apply(View&)；转调 Group 逻辑。
        apply(static_cast<Group&>(view));
    }

    void apply(Geometry& geometry) override
    {
        if (handler)
        {
            handler(geometry, user);
        }
    }
};

// 遍历场景收集有顶点的 Geometry（主线程轻量收集 → 切块分发到 worker；O(n) 遍历成本
// 远小于每 worker 各自重复遍历/计数）。
inline void collect_geometries(View& view, std::vector<Geometry*>& out)
{
    out.clear();
    GeometryCollector collector;
    collector.handler = [](Geometry& geometry, void* user) {
        auto* vec = static_cast<std::vector<Geometry*>*>(user);
        if (geometry.vertex_array && geometry.vertex_array->data_available())
        {
            vec->push_back(&geometry);
        }
    };
    collector.user = &out;
    view.accept(collector);
}

// 遍历场景收集所有 Geometry 的贴图像素数据指针（去重、保持原样供调用方排序）。
inline std::vector<const void*> collect_image_keys(View& view)
{
    std::vector<const void*> keys;
    GeometryCollector collector;
    collector.handler = [](Geometry& geometry, void* user) {
        auto* vec = static_cast<std::vector<const void*>*>(user);
        const Image* img = base_color_image(geometry);
        if (!img || !img->data || !img->data->data_available())
        {
            return;
        }
        const void* key = img->data.get();
        if (std::find(vec->begin(), vec->end(), key) == vec->end())
        {
            vec->push_back(key);
        }
    };
    collector.user = &keys;
    view.accept(collector);
    return keys;
}

} // namespace backend
} // namespace pls
