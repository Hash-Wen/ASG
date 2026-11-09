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
#include <unordered_map>
#include <vector>

#include <asg/app/view.h>
#include <asg/core/mask.h>
#include <asg/core/visitor.h>
#include <asg/maths/frustum.h> // CPU 视锥剔除（与 GPU 剔除共用同一份平面提取）
#include <asg/maths/mat4.h>
#include <asg/maths/transform.h> // 实例矩阵合成（translate/rotate/scale + length(quat)）
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/nodes/instancing_node.h>
#include <asg/nodes/lod.h> // v8 B.3：LOD 收集期按距离选级
#include <asg/nodes/paged_lod.h> // fallback 需要 filenames 判断「本地几何级」
#include <asg/nodes/matrix_transform.h>
#include <asg/nodes/mesh.h>
#include <asg/state/light.h>

#include "gpu_cull.h" // v7 V7.2：GPU 剔除载荷（`DrawGeometry::gpu_cull`）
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

    // Mesh（v8 拆分）：遍历 primitives，让 handler 收到每个 Geometry。
    void apply(Mesh& mesh) override
    {
        for (const auto& primitive : mesh.primitives())
        {
            if (primitive)
            {
                primitive->accept(*this);
            }
        }
    }
};

// 一个可绘制几何 + 其世界矩阵（Scene Transform：MT 子树累乘结果）。
struct DrawGeometry
{
    Geometry* geometry = nullptr;
    asg::mat4 world{};

    // 实例化（v6 `V6.5` 步 2，路线 A）：非空 ⇒ 本项要**一次提交**画 N 个实例（逐实例 TRS 走
    // 实例率顶点槽，见 `nodes/instancing_node.h`）。此时 `world` 的语义 = 该实例组的**父级**
    // 世界矩阵（着色器里再乘逐实例 `T·R·S` ⇒ 与"展开成 N 个节点"逐位同源）。
    // 由"展开档"（`expand_instancing = true`，GL 过渡桥）产出的项此字段恒为空。
    const asg::InstancingNode* instancing = nullptr;

    // v7 `V7.2`：**GPU 剔除**载荷（现代三端）。非空 ⇒ 本项用 SSBO 驱动 VS + `DrawIndexedIndirect`：
    // 可见实例数由 GPU 决定（`instance_data_srv` / `visible_srv` / `args_buffer` 见 `gpu_cull.h`）。
    // 由 `ModernPath` 的预热段产出；GL 路径恒为空（走逐实例属性档）。
    const GpuCullData* gpu_cull = nullptr;

    // v7 `V7.3` 渲染分桶：遍历期从祖先 `Group::set_render_bin` 继承（默认 `(0, 0)`）。
    // 排序键次序 = **alpha 段 → bin → value → 自然序**（理由见 `nodes/group.h`）。
    std::int32_t bin = 0;
    float bin_value = 0.0f;

    // v7 `V7.5`：所属骨架索引（`-1` = 非蒙皮），同样从祖先 `Group::set_skin` 继承。
    const SkeletonData* skeleton = nullptr;
};

// 遍历期的分桶状态（按值在递归中传递 ⇒ 天然成对，不会"压栈未弹"）。
struct RenderBinState
{
    std::int32_t bin = 0;
    float value = 0.0f;
    const SkeletonData* skeleton = nullptr; // v7 `V7.5`：所属骨架（`-1` = 非蒙皮）
};

// 第 i 个实例的局部变换 `M_i = T_i · R_i · S_i`（缺省属性 = 单位变换；`ROTATION` 非单位先归一、
// 零四元数按无旋转）—— 与读侧 `gltf_read.cpp:read_instance_matrices` **同一口径**，
// 也是"展开档"与"着色器合成"必须逐位一致的那个算式。
inline asg::mat4 instance_matrix(const InstancingNode& node, std::uint32_t index)
{
    const asg::vec3 translation = node.translations != nullptr ? (*node.translations)[index] : asg::vec3(0.0f, 0.0f, 0.0f);
    const asg::vec3 scaling = node.scales != nullptr ? (*node.scales)[index] : asg::vec3(1.0f, 1.0f, 1.0f);
    asg::quat rotation(0.0f, 0.0f, 0.0f, 1.0f);
    if (node.rotations != nullptr)
    {
        const asg::vec4 q = (*node.rotations)[index];
        const asg::quat raw(q.x, q.y, q.z, q.w);
        const float norm = length(raw);
        if (norm == 1.0f)
        {
            rotation = raw;
        }
        else if (norm != 0.0f)
        {
            rotation = asg::quat(q.x / norm, q.y / norm, q.z / norm, q.w / norm);
        }
    }
    return translate(translation) * rotate(rotation) * scale(scaling);
}

// 透明队列的**排序原点**（v6 `V6.5` 步 2；口径 = `planning/instancing.md` §4.1）：
//   · 非实例化 ⇒ `world` 的平移分量（**与改动前逐位相同** —— `V6.1` 的"非透明项逐位不变"、
//     以及透明段的排序结果都不受本步影响）；
//   · 实例化 ⇒ 逐实例平移 `T_i` 的 **AABB 中心**经 `world` 变换（一个 draw 覆盖 N 个位置 ⇒ 给它
//     **一个**原点；粒度与"平移分量"一致 —— 不含旋转/缩放撑出的实际范围）。
// ⚠️ 为什么不是 VSG 那种"包围球"：VSG 的前提是**使用方显式提供 `dsphere` bound**，asg 没有这套
//    机制（`§8-7` 已明确"不做逐实例包围体展开"）⇒ 退化为"逐实例位置的聚合中心"。退化情形
//    （`translations` 为空 = 全单位平移 / 实例数为 0）取 `world` 的原点 ⇒ 与现状同值。
inline asg::vec3 sort_origin(const DrawGeometry& item)
{
    if (item.instancing == nullptr || item.instancing->translations == nullptr)
    {
        return item.world * asg::vec3{0.0f, 0.0f, 0.0f};
    }
    const InstancingNode& node = *item.instancing;
    const std::uint32_t count = node.instance_count();
    if (count == 0u)
    {
        return item.world * asg::vec3{0.0f, 0.0f, 0.0f};
    }
    asg::vec3 mn = (*node.translations)[0];
    asg::vec3 mx = mn;
    for (std::uint32_t i = 1u; i < count; ++i)
    {
        const asg::vec3 t = (*node.translations)[i];
        mn = asg::vec3{std::min(mn.x, t.x), std::min(mn.y, t.y), std::min(mn.z, t.z)};
        mx = asg::vec3{std::max(mx.x, t.x), std::max(mx.y, t.y), std::max(mx.z, t.z)};
    }
    return item.world * ((mn + mx) * 0.5f);
}

// LOD 选级上下文（相机 eye / 视口高 / 垂直 fov）。传 nullptr ⇒ 收集器不选级（遍历全部子节点，
// 与接入前逐位不变）；非空 ⇒ 按 `LOD::select_child` 只递归选中的子节点。
struct LodContext
{
    asg::dvec3 eye{};
    double screen_height = 0.0;
    double fov_y = 0.0;

    // CPU 视锥剔除（可为 nullptr ⇒ 不剔除，逐位不变）。
    // ⚠️ **只给主 pass 传**。阴影趟复用主 pass 的 `draw_items`（全仓库只有一次 collect），
    //    一旦主 pass 剔除，视野外的投射者就没了 —— 开阴影（`shadow_map_size > 0`）前必须先
    //    为阴影趟做独立采集，否则影子会在视野边界被截断。
    const asg::dfrustum* frustum = nullptr;

    // 诊断计数（`ASG_DUMP_CULL=1` 时由 `record_traversal` 打印）：本帧被视锥剔掉的 LOD 子树数。
    // `mutable` 是因为收集器全程持 `const LodContext*`；每帧上下文是栈上新建 ⇒ 天然归零。
    mutable std::size_t culled_lod = 0;
};

// 局部空间包围球 → 世界空间（球心做点变换，半径乘**最大轴缩放**：均匀缩放是精确值，
// 非均匀缩放取最大值保证保守）。
inline asg::dsphere to_world_sphere(const asg::mat4& world, const asg::dvec3& center, double radius) noexcept
{
    asg::dsphere out;
    out.center = asg::dvec3{
        static_cast<double>(world.value[0][0]) * center.x + static_cast<double>(world.value[1][0]) * center.y +
            static_cast<double>(world.value[2][0]) * center.z + static_cast<double>(world.value[3][0]),
        static_cast<double>(world.value[0][1]) * center.x + static_cast<double>(world.value[1][1]) * center.y +
            static_cast<double>(world.value[2][1]) * center.z + static_cast<double>(world.value[3][1]),
        static_cast<double>(world.value[0][2]) * center.x + static_cast<double>(world.value[1][2]) * center.y +
            static_cast<double>(world.value[2][2]) * center.z + static_cast<double>(world.value[3][2])};

    const double sx = std::sqrt(static_cast<double>(world.value[0][0]) * world.value[0][0] +
                                static_cast<double>(world.value[0][1]) * world.value[0][1] +
                                static_cast<double>(world.value[0][2]) * world.value[0][2]);
    const double sy = std::sqrt(static_cast<double>(world.value[1][0]) * world.value[1][0] +
                                static_cast<double>(world.value[1][1]) * world.value[1][1] +
                                static_cast<double>(world.value[1][2]) * world.value[1][2]);
    const double sz = std::sqrt(static_cast<double>(world.value[2][0]) * world.value[2][0] +
                                static_cast<double>(world.value[2][1]) * world.value[2][1] +
                                static_cast<double>(world.value[2][2]) * world.value[2][2]);
    out.radius = radius * std::max(sx, std::max(sy, sz));
    return out;
}

// 递归访问子树的内部实现（矩阵栈：进入 MT 左乘其局部矩阵，Group 透传）。
// `traversal_mask` = **已收窄**的可见性掩码（沿途累乘 `& child->mask()`，语义与
// `core/inherit.h` 的掩码门同式）。手工递归未经 accept ⇒ 掩码门在此自行施加。
// `expand_instancing`：实例节点的落法（见 `collect_instancing`）。
// v7 `V7.3`：`state` = 从祖先 `Group::set_render_bin` 继承来的分桶状态（默认 `(0, 0)`）。
// 默认参数**只在这里**给（定义处不再重复，否则重载解析会歧义 C2668）。
inline void collect_draw_children(const Group& group, const asg::mat4& parent_world, Mask traversal_mask,
                                  std::vector<DrawGeometry>& out, bool expand_instancing,
                                  RenderBinState state = {}, const LodContext* lod = nullptr);

// 处理单个子节点（按具体类型分派）。LOD 分支会用它递归处理"选中的子节点"。
inline void collect_draw_node(const Node& node, const asg::mat4& parent_world, Mask traversal_mask,
                              std::vector<DrawGeometry>& out, bool expand_instancing,
                              RenderBinState state, const LodContext* lod);

// 实例节点（`InstancingNode`）的两种落法 —— 由**消费者能力**决定，收集层不改语义：
//   · `expand_instancing = false`（现代三端，步 2）：该子树的每个几何收成**一个**绘制项并带上
//     逐实例数据 ⇒ `DrawIndexed(..., NumInstances = N)` **一次提交**；
//   · `expand_instancing = true`（GL，步 3 之前）：**展开**成 N 个绘制项（世界矩阵里折进逐实例
//     `T·R·S`）⇒ 画面正确、GL 侧**零改动**，但没有绘制收益。⚠️ 这是**过渡桥**：步 3 给 GL 补上
//     实例化旁路后，本档随之删除（`planning/instancing.md` §14.4 `d`）。
// 子树的语义 = "这棵子树里**每个**几何都画 N 遍"（与 glTF "一个 mesh 多 primitive 全享同一份
// 逐实例数据"一致）；嵌套 `InstancingNode` **不组合**（内层覆盖外层，同 VSG 的禁嵌套）。
inline void collect_instancing(const InstancingNode& node, const asg::mat4& parent_world, Mask traversal_mask,
                               std::vector<DrawGeometry>& out, bool expand_instancing,
                               RenderBinState state = {}, const LodContext* lod = nullptr)
{
    const std::uint32_t count = node.instance_count();
    if (count == 0u)
    {
        return; // 无逐实例数据 ⇒ 不知道画几份 ⇒ 不画（口径见 `instancing_node.h` 头注释）
    }

    if (!expand_instancing)
    {
        const std::size_t begin = out.size();
        collect_draw_children(node, parent_world, traversal_mask, out, false, state, lod);
        for (std::size_t i = begin; i < out.size(); ++i)
        {
            out[i].instancing = &node;
            // fail-closed：逐实例 TRS 无法表达进关节世界矩阵 ⇒ 蒙皮与实例化**互斥**。
            out[i].skeleton = nullptr;
        }
        return;
    }

    // 展开档：先按"父级世界矩阵"收一份，再按逐实例 TRS 复制 N 份（实例在**内层** ⇒ 右乘）。
    std::vector<DrawGeometry> inner;
    collect_draw_children(node, parent_world, traversal_mask, inner, true, state, lod);
    for (std::uint32_t instance = 0; instance < count; ++instance)
    {
        const asg::mat4 local = instance_matrix(node, instance);
        for (const DrawGeometry& item : inner)
        {
            DrawGeometry expanded = item;
            expanded.world = item.world * local;
            expanded.skeleton = nullptr; // fail-closed（同上：实例 TRS 不进关节世界矩阵）
            out.push_back(expanded);
        }
    }
}

inline void collect_draw_children(const Group& group, const asg::mat4& parent_world, Mask traversal_mask,
                                  std::vector<DrawGeometry>& out, bool expand_instancing,
                                  RenderBinState state, const LodContext* lod)
{
    // v7 `V7.3`：本 Group 若声明了 bin ⇒ **整棵子树整体覆盖**（内层覆盖外层，同 VSG `Layer`）。
    // 按值传递 ⇒ 不需要显式栈；`InstancingNode` 两次进入本函数也不会漏弹。
    if (group.has_render_bin())
    {
        state.bin = group.render_bin();
        state.value = group.render_bin_value();
    }
    if (group.has_skeleton())
    {
        // v7 `V7.5`：蒙皮同样是**子树继承、内层覆盖外层**（glTF 的 `skin` 是节点级）。
        state.skeleton = group.skeleton();
    }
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
        collect_draw_node(*child, parent_world, traversal_mask & child->mask(), out, expand_instancing, state, lod);
    }
}

// 单个子节点的类型分派（for 循环与 LOD 选中分支共用）。
inline void collect_draw_node(const Node& node, const asg::mat4& parent_world, Mask traversal_mask,
                              std::vector<DrawGeometry>& out, bool expand_instancing,
                              RenderBinState state, const LodContext* lod)
{
    if (const auto* mt = node.cast<const MatrixTransform>())
    {
        const asg::mat4 child_world = parent_world * mt->matrix;
        collect_draw_children(*mt, child_world, traversal_mask, out, expand_instancing, state, lod);
    }
    else if (const auto* instancing = node.cast<const InstancingNode>())
    {
        // ⚠️ 顺序在 `Group` **之前**：`InstancingNode` 也是 `Group` 派生
        //（与 `MatrixTransform` 同为"先具体、后基类"的判定次序）。
        // ⚠️ 必须转发 `state`：否则 `InstancingNode` 子树里的几何拿不到 `skin`（评审抓到的真 bug）。
        collect_instancing(*instancing, parent_world, traversal_mask, out, expand_instancing, state, lod);
    }
    else if (const auto* lod_node = node.cast<const LOD>())
    {
        // v8 B.3：LOD 收集期选级。有相机上下文 ⇒ 只递归选中的子节点；否则退化遍历全部
        //（与接入前逐位不变）。
        if (lod != nullptr)
        {
            // ① 视锥剔除（**先于 select_child**：省一次 `std::tan`，也省掉整棵子树的递归）。
            //    `Bound` 是**局部空间** ⇒ 必须用 `parent_world` 变换后再测（否则带
            //    `MatrixTransform` 的瓦片会被整块误剔）。`frustum == nullptr` ⇒ 不剔除。
            if (lod->frustum != nullptr && lod_node->bound != nullptr && lod_node->bound->valid())
            {
                if (!lod->frustum->intersects(
                        to_world_sphere(parent_world, lod_node->bound->center, lod_node->bound->radius)))
                {
                    ++lod->culled_lod;
                    return; // 整个 LOD 子树在视野外
                }
            }

            const int selected = lod_node->select_child(lod->eye, lod->screen_height, lod->fov_y);
            const auto& lod_children = lod_node->children();
            if (selected >= 0 && static_cast<std::size_t>(selected) < lod_children.size() && lod_children[selected])
            {
                collect_draw_node(*lod_children[selected], parent_world, traversal_mask, out, expand_instancing, state,
                                  lod);
            }
            else
            {
                // 选中级为空（异步加载中）或无选中级 ⇒ 兜底，避免黑屏。
                // ⚠️ 必须优先取「**本地几何级**」（`filenames[i]` 为空）而不是「第一个非空 child」：
                //    PagedLOD 拆级后 index 0 是「外部细瓦片」（可能尚未加载），index 1 才是本地粗模。
                //    取第一个非空会在「该退回粗模时仍画细模」，并让细模因被绘制而迟迟不卸载。
                const auto* paged = lod_node->cast<const PagedLOD>();
                std::size_t fallback = lod_children.size();
                if (paged != nullptr)
                {
                    for (std::size_t i = 0; i < lod_children.size(); ++i)
                    {
                        if (lod_children[i] && (i >= paged->filenames.size() || paged->filenames[i].empty()))
                        {
                            fallback = i; // 本地几何级（无外部文件）优先
                        }
                    }
                }
                if (fallback >= lod_children.size())
                {
                    for (std::size_t i = 0; i < lod_children.size(); ++i)
                    {
                        if (lod_children[i])
                        {
                            fallback = i; // 退而求其次：任意一个非空级
                            break;
                        }
                    }
                }
                if (fallback < lod_children.size())
                {
                    collect_draw_node(*lod_children[fallback], parent_world, traversal_mask, out, expand_instancing,
                                      state, lod);
                }
            }
        }
        else
        {
            collect_draw_children(*lod_node, parent_world, traversal_mask, out, expand_instancing, state, lod);
        }
    }
    else if (const auto* inner_group = node.cast<const Group>())
    {
        collect_draw_children(*inner_group, parent_world, traversal_mask, out, expand_instancing, state, lod);
    }
    else if (const auto* mesh = node.cast<const Mesh>())
    {
        // Mesh（v8 拆分）：遍历 primitives，每个 primitive（Geometry）各收一个绘制项。
        // primitive 无独立变换，共享 Mesh 的父级世界矩阵。
        for (const auto& primitive : mesh->primitives())
        {
            if (primitive)
            {
                collect_draw_node(*primitive, parent_world, traversal_mask, out, expand_instancing, state, lod);
            }
        }
    }
    else if (const auto* geometry = node.cast<const Geometry>())
    {
        if (geometry->vertex_array && geometry->vertex_array->data_available())
        {
            out.push_back({const_cast<Geometry*>(geometry), parent_world, nullptr, nullptr, state.bin, state.value,
                           state.skeleton});
        }
    }
    // 其他节点类型（如 Camera/Event 等按需扩展）：当前忽略。
}

// 收集全部可绘制项（Geometry + 世界矩阵）。View 本身是 Group 派生，identity 起步。
// `traversal_mask` 默认全 1（既有调用方行为不变）；多视图/多趟（主视图 / 阴影视图 /
// 拾取视图各一位）由调用方给不同位。View 自身掩码参与判定（等价于 VSG 中
// `View::accept` 的那一次判定）。
// `expand_instancing`：**消费者能力**（不支持实例化的路径 ⇒ 由调用方按
// `RenderPath::supports_instancing()` 传；步 3 起四端均支持 ⇒ 展开档只剩"对拍基线"用途）；
// 默认 `false` = 支持实例化（不收窄既有调用方语义）。
inline void collect_draw_items(View& view, std::vector<DrawGeometry>& out, Mask traversal_mask = mask_all,
                               bool expand_instancing = false, const LodContext* lod = nullptr)
{
    out.clear();
    collect_draw_children(view, asg::mat4{}, traversal_mask & view.mask(), out, expand_instancing, {}, lod);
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
// v7 `V7.5`：收集**变换节点的世界矩阵**（蒙皮要按关节取）。
//
// 为什么是**独立一趟**，而不是塞进 `collect_draw_children`（评审结论）：
//   ① 递归里会按掩码剪枝 —— "不可见但仍是关节"的节点会被整棵跳过；
//   ② 实例化展开档把逐实例 TRS 折进了 `world`，关节世界矩阵不含实例 TRS（且蒙皮与实例化 fail-closed）。
// 开销 = 每帧一次 O(节点数) 遍历；只在"场景里有蒙皮"时才需要调用。
inline void collect_transform_worlds(const Node& node, const asg::mat4& parent_world,
                                     std::unordered_map<const MatrixTransform*, asg::mat4>& out,
                                     Mask traversal_mask)
{
    if ((node.mask() & traversal_mask) == 0u)
    {
        return;
    }
    if (const auto* transform = node.cast<const MatrixTransform>())
    {
        const asg::mat4 world = parent_world * transform->matrix;
        out[transform] = world;
        for (const auto& child : transform->children())
        {
            if (child != nullptr)
            {
                collect_transform_worlds(*child, world, out, traversal_mask);
            }
        }
        return;
    }
    if (const auto* group = node.cast<const Group>())
    {
        for (const auto& child : group->children())
        {
            if (child != nullptr)
            {
                collect_transform_worlds(*child, parent_world, out, traversal_mask);
            }
        }
    }
}

inline void collect_transform_worlds(const Group& root,
                                     std::unordered_map<const MatrixTransform*, asg::mat4>& out,
                                     Mask traversal_mask = mask_all)
{
    out.clear();
    collect_transform_worlds(root, asg::mat4{}, out, traversal_mask & root.mask());
}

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
