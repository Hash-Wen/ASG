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
// 可见性掩码（v5 能力线「可见性剪枝」，2026-10-08）：本文件两条**手工递归**
// （collect_draw_children / collect_light_children）自带掩码门 —— 它们不经
// `accept`，拿不到 `core/inherit.h` 的单点门，故必须在此自行施加同一判据
// （不相交 ⇒ 递归前跳过整棵子树；相交 ⇒ 子树掩码收窄为 `& child->mask()`）。
// `GeometryCollector` 走 accept ⇒ 自动受门，无需重复实现。
//
// 矩阵语义：列主序 mat4，顶点列向量 p_world = M_parent * (M_local * p)（沿祖先链左乘）；
// 法线用世界矩阵 3x3 线性部分（旋转/均匀缩放有效；非均匀缩放的法线应逆转置，见
// geometry_cache 注释）。

#include <algorithm>
#include <vector>

#include <asg/app/view.h>
#include <asg/core/mask.h>
#include <asg/core/visitor.h>
#include <asg/maths/mat4.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/nodes/matrix_transform.h>
#include <asg/state/light.h>

#include "material_util.h"

namespace asg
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
    asg::mat4 world{};
};

// 递归访问子树的内部实现（矩阵栈：进入 MT 左乘其局部矩阵，Group 透传）。
// `traversal_mask` = **已收窄**的可见性掩码（沿途累乘 `& child->mask()`，语义与
// `core/inherit.h` 的掩码门同式）。手工递归未经 accept ⇒ 掩码门在此自行施加。
inline void collect_draw_children(const Group& group, const asg::mat4& parent_world, Mask traversal_mask,
                                  std::vector<DrawGeometry>& out)
{
    for (const auto& child : group.children())
    {
        if (!child)
        {
            continue;
        }
        if (!mask_intersects(traversal_mask, child->mask()))
        {
            continue; // 递归前剪枝：该节点及其整棵子树都不进绘制项
        }
        const Mask child_mask = traversal_mask & child->mask();
        if (const auto* mt = child->cast<const MatrixTransform>())
        {
            const asg::mat4 child_world = parent_world * mt->matrix;
            collect_draw_children(*mt, child_world, child_mask, out);
        }
        else if (const auto* inner_group = child->cast<const Group>())
        {
            collect_draw_children(*inner_group, parent_world, child_mask, out);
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
// `traversal_mask` 默认全 1（既有调用方行为不变）；多视图/多趟（主视图 / 阴影视图 /
// 拾取视图各一位）由调用方给不同位。View 自身掩码参与判定（等价于 VSG 中
// `View::accept` 的那一次判定）。
inline void collect_draw_items(View& view, std::vector<DrawGeometry>& out, Mask traversal_mask = mask_all)
{
    out.clear();
    collect_draw_children(view, asg::mat4{}, traversal_mask & view.mask(), out);
}

// ---------------------------------------------------------------------------
// 灯光收集（v5 G2 收尾：`Light` 改为**场景图节点**，对齐 `vsg::Light`）
// ---------------------------------------------------------------------------

// 一个灯实例：灯节点 + 收集到的**世界变换**（祖先链累乘，与几何同一套矩阵栈）。
// 灯的局部位置/方向由下方两个 helper 转成世界量（见 state/light.h 的变换语义）。
struct LightInstance
{
    const Light* light = nullptr;
    asg::mat4 world{};
};

// 局部位移向量/方向 → 世界方向：只取 world 的 **3×3 线性部分**（忽略平移），与法线变换同式
// （`geometry_cache.cpp` 的 transform_direction 同一算法）。
inline asg::vec3 light_world_direction(const asg::vec3& local, const asg::mat4& world)
{
    return asg::vec3{world.value[0][0] * local.x + world.value[1][0] * local.y + world.value[2][0] * local.z,
                     world.value[0][1] * local.x + world.value[1][1] * local.y + world.value[2][1] * local.z,
                     world.value[0][2] * local.x + world.value[1][2] * local.y + world.value[2][2] * local.z};
}

// 本地位置（点）→ 世界位置：`world × (position, 1)`（含平移）。
// ⚠️ 单位矩阵时与"直接用局部值"**逐位一致**（1× 与 +0.0 均为精确运算），这是既有场景
// 画面不变的前提（所有既有灯都挂在 View 下 → 单位变换）。
inline asg::vec3 light_world_position(const asg::vec3& local, const asg::mat4& world)
{
    return asg::vec3{world.value[0][0] * local.x + world.value[1][0] * local.y + world.value[2][0] * local.z +
                         world.value[3][0],
                     world.value[0][1] * local.x + world.value[1][1] * local.y + world.value[2][1] * local.z +
                         world.value[3][1],
                     world.value[0][2] * local.x + world.value[1][2] * local.y + world.value[2][2] * local.z +
                         world.value[3][2]};
}

// 递归收集子树里的灯（矩阵栈语义与 collect_draw_children 一致：进 MatrixTransform 左乘其
// 局部矩阵，Group 透传）。灯是**叶子**（`Light : Node`，非 Group），故先判灯再判容器。
// `traversal_mask` 同 collect_draw_children：手工递归自带掩码门（隐藏的组连带其灯一起不参与）。
inline void collect_light_children(const Group& group, const asg::mat4& parent_world, Mask traversal_mask,
                                   std::vector<LightInstance>& out)
{
    for (const auto& child : group.children())
    {
        if (!child)
        {
            continue;
        }
        if (!mask_intersects(traversal_mask, child->mask()))
        {
            continue; // 递归前剪枝
        }
        const Mask child_mask = traversal_mask & child->mask();
        if (const auto* light = child->cast<const Light>())
        {
            out.push_back(LightInstance{light, parent_world});
        }
        else if (const auto* mt = child->cast<const MatrixTransform>())
        {
            collect_light_children(*mt, parent_world * mt->matrix, child_mask, out);
        }
        else if (const auto* inner_group = child->cast<const Group>())
        {
            collect_light_children(*inner_group, parent_world, child_mask, out);
        }
    }
}

// 收集整棵场景树的灯（View 本身是 Group 派生，identity 起步）。掩码语义同上（View 自身掩码参与）。
inline void collect_lights(const Group& root, std::vector<LightInstance>& out, Mask traversal_mask = mask_all)
{
    out.clear();
    collect_light_children(root, asg::mat4{}, traversal_mask & root.mask(), out);
}

// 取**环境图**（v5 G3，IBL 的光源本体）：收集到的灯里首个带环境图的环境光即返回其像素数据。
// 语义：环境图随 `AmbientLight` 携带（`state/light.h`）⇒ "有没有环境" = "有没有挂带图的环境光"。
// 返回 nullptr = 无环境图 → backend 回退**程序生成的渐变天空**（零资产也能跑，见 ibl_cache.h）。
// 只取**首个**（多盏环境光时后者忽略，与 `pack_light_params` 对环境光的处理一致）。
inline const asg::Image* environment_image(const std::vector<LightInstance>& lights)
{
    for (const auto& instance : lights)
    {
        if (instance.light == nullptr)
        {
            continue;
        }
        if (const auto* ambient = instance.light->cast<AmbientLight>())
        {
            if (ambient->environment_image)
            {
                return ambient->environment_image.get();
            }
        }
    }
    return nullptr;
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

// 遍历场景收集所有 Geometry 的 **MR 贴图**（metallicRoughness）像素数据指针
// （v5 G2 收尾；去重、供排序）。与 collect_emissive_keys 同形——TextureBank 的第三个 array 用。
inline std::vector<const void*> collect_mr_keys(View& view)
{
    std::vector<const void*> keys;
    GeometryCollector collector;
    collector.handler = [](Geometry& geometry, void* user) {
        auto* vec = static_cast<std::vector<const void*>*>(user);
        const Image* img = metallic_roughness_image(geometry);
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

// 遍历场景收集所有 Geometry 的**遮蔽贴图**（occlusion，v6 批次 3 步 1；去重、供排序）。
// 与 collect_mr_keys 同形——TextureBank 的第四个 array 用（线性 UNORM，R 通道为遮蔽因子）。
inline std::vector<const void*> collect_occlusion_keys(View& view)
{
    std::vector<const void*> keys;
    GeometryCollector collector;
    collector.handler = [](Geometry& geometry, void* user) {
        auto* vec = static_cast<std::vector<const void*>*>(user);
        const Image* img = occlusion_image(geometry);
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

// 遍历场景收集所有 Geometry 的**法线贴图**（normal，v6 批次 3 步 2；去重、供排序）。
// 与 collect_occlusion_keys 同形——TextureBank 的第五个 array 用（线性 UNORM，切线空间扰动法线）。
inline std::vector<const void*> collect_normal_keys(View& view)
{
    std::vector<const void*> keys;
    GeometryCollector collector;
    collector.handler = [](Geometry& geometry, void* user) {
        auto* vec = static_cast<std::vector<const void*>*>(user);
        const Image* img = normal_image(geometry);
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
} // namespace asg
