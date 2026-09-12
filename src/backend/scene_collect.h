#pragma once

// backend 私有共享：场景遍历收集工具（单头实现）。
//
//   - collect_image_keys：沿场景树收集所有 Geometry 的贴图像素指针（TextureBank 重建
//     texture array 用，去重）。用 GeometryCollector（Visitor 双重派发）。
//   - collect_draw_items：收集「Geometry + 世界矩阵」的绘制项（record/worker 用）。
//     手工递归（非 Visitor）：MatrixTransform 在遍历期把局部矩阵累乘为世界矩阵——
//     变换节点继承 Group 会被 GeometryCollector 自动递归（apply(Group&) 降级派发），
//     但绘制收集需要世界矩阵，故走本函数专用栈。
//
// 矩阵语义：列主序 mat4，顶点列向量 p_world = M_parent * (M_local * p)（沿祖先链左乘）；
// 法线用世界矩阵 3x3 线性部分（旋转/均匀缩放有效；非均匀缩放的法线应逆转置，见
// geometry_cache 注释）。

#include <algorithm>
#include <vector>

#include <pls/app/view.h>
#include <pls/core/visitor.h>
#include <pls/maths/mat4.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>
#include <pls/nodes/matrix_transform.h>

#include "material_util.h"

namespace pls
{
namespace backend
{

// 场景遍历器：收集所有 Geometry，交给资源装配回调处理（绘制命令的发起端）。
// 仅保留贴图键收集用；绘制收集见 collect_draw_items。
class GeometryCollector : public Visitor
{
public:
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

// 一个可绘制几何 + 其世界矩阵（Scene Transform：MT 子树累乘结果）。
struct DrawGeometry
{
    Geometry* geometry = nullptr;
    pls::mat4 world{};
};

// 递归访问子树的内部实现（矩阵栈：进入 MT 左乘其局部矩阵，Group 透传）。
inline void collect_draw_children(const Group& group, const pls::mat4& parent_world,
                                  std::vector<DrawGeometry>& out)
{
    for (const auto& child : group.children())
    {
        if (!child)
        {
            continue;
        }
        if (const auto* mt = child->cast<const MatrixTransform>())
        {
            const pls::mat4 child_world = parent_world * mt->matrix;
            collect_draw_children(*mt, child_world, out);
        }
        else if (const auto* inner_group = child->cast<const Group>())
        {
            collect_draw_children(*inner_group, parent_world, out);
        }
        else if (const auto* geometry = child->cast<const Geometry>())
        {
            if (geometry->vertex_array && geometry->vertex_array->data_available())
            {
                out.push_back({const_cast<Geometry*>(geometry), parent_world});
            }
        }
        // 其他节点类型（如 Camera/Event 等按需扩展）：当前忽略。
    }
}

// 收集全部可绘制项（Geometry + 世界矩阵）。View 本身是 Group 派生，identity 起步。
inline void collect_draw_items(View& view, std::vector<DrawGeometry>& out)
{
    out.clear();
    collect_draw_children(view, pls::mat4{}, out);
}

// 遍历场景收集所有 Geometry 的主色贴图像素数据指针（去重、保持原样供调用方排序）。
inline std::vector<const void*> collect_base_color_keys(View& view)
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

// 遍历场景收集所有 Geometry 的**自发光**贴图像素数据指针（v4 F.2b；去重、供排序）。
inline std::vector<const void*> collect_emissive_keys(View& view)
{
    std::vector<const void*> keys;
    GeometryCollector collector;
    collector.handler = [](Geometry& geometry, void* user) {
        auto* vec = static_cast<std::vector<const void*>*>(user);
        const Image* img = emissive_image(geometry);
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
