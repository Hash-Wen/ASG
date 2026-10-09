#pragma once

// ---------------------------------------------------------------------------
// ComputeBounds —— 遍历场景图，算出包住全部几何的**世界空间**包围盒
//
// 对齐 VSG `utils/ComputeBounds`（原版 MIT License，Copyright © 2018 Robert
// Osfield），按 asg 形态裁剪。差异与决策记录（逐条有据）：
//
//   1. **域归属**：VSG 在 `utils` 域；**asg 无 utils 域**（既定口径，见
//      `reference/vsg_migration/08_io_mapping.md`）⇒ 同 `create_box` 的先例
//      （VSG `utils/Builder` → asg `nodes/geometry_builder`）落 **nodes 域**。
//   2. **不是 Inherit 派生**：VSG 版为 `Inherit<ConstVisitor, ComputeBounds>`
//      （其 ConstVisitor 派生 Object）；**asg 的 ConstVisitor 不派生 Object**
//      （无引用计数，见 const_visitor.h）⇒ 本类是**普通栈对象**，用法：
//          auto result = asg::visit<asg::ComputeBounds>(scene).bounds;
//   3. **无 ArrayState / Command 体系**：VSG 版靠 `ArrayState` 解析顶点数组、
//      靠 `VertexDraw`/`DrawIndexed`/`BindVertexBuffers` 驱动取数；asg 砍掉整套
//      Command/BufferInfo 体系、`Geometry` 是自持四数组的**纯数据叶子** ⇒ 直接读
//      `vertex_array` / `indices`（VSG 对应逻辑在其 `applyDraw*`）。
//   4. **裁掉的项**（等消费者出现再补——本仓口径"无消费者不补"，见
//      `audit/core/core_todo_list.md`）：`useNodeBounds` 开关与 `add(const dbox&)`
//      （VSG 用它以 CullGroup/LOD/PagedLOD 的既有 `bound` 代替子树遍历；asg 尚无
//      这些节点类型）、`add(const dsphere&)`、实例化路径（`InstanceNode` /
//      `InstanceDraw*`）、`Transform`（非矩阵变换节点）、`Text` 系列。
//
// 矩阵语义（**与渲染路径逐位同源，这是包围盒可用的前提**）：
//   沿祖先链左乘累乘 `world = parent_world * matrix_transform.matrix`，顶点
//   `p_world = world * p`（列主序、列向量、含平移）—— 与 `backend/scene_collect.h`
//   的 `collect_draw_children` 及 `backend/geometry_cache.cpp` 的顶点烘焙**同一算法**，
//   故包围盒包住的正是**画面上那批世界坐标**。
//   累乘与逐点变换都在 `mat4`（float）内完成（源头即 float，用 dmat4 不增精度）；
//   结果盒用 `dbox`（double）累加，避免逐点 add 时丢精度（与 VSG 的 `dbox` 同）。
//
// 顶点读取口径（与 `geometry_cache` 打包顶点同一写法）：
//   按"元素步长 `value_size()`"逐元素 memcpy 12 字节（vec3）。**有 `indices` 时只
//   计被索引到的顶点** —— 与 `DrawIndexed` 实际画出的集合一致，孤立顶点不得撑大盒；
//   索引宽度判定同渲染路径（`uint16` → 16 位，其余按 32 位）。
//
// 坐标系语义（**消费方必须知道，glTF 写出器按它落 `boundingVolume`**）：
//   `visit<ComputeBounds>(N)` 会压入 **N 自己的矩阵** ⇒ 结果是 **N 的子树在 N 的父系**
//   中的盒（N 无变换时即 N 自身坐标系）。故：
//       M_N * visit<ComputeBounds>(C).bounds  ⊆  visit<ComputeBounds>(N).bounds
//   （C 为 N 的直接子节点，两侧同在 **N 的父系**；对更深的后代按同样论证逐级成立。）
//   这就是 glTF 2.1 `boundingVolume` 的硬要求"父包住后代"——**经子节点矩阵抬升后**成立，
//   本 visitor 天然满足，无需额外机制：对任意子树单独调用即得该子树的盒。
//
// 消费方：LOD / 延迟加载 / 可见性剔除三者的公共前置，以及 glTF 写出器的
//   `boundingVolume`（2.1 的标准落点）。
//
// 依赖：core（ConstVisitor / Data）、maths（box / mat4）、nodes（Node /
// MatrixTransform / Geometry）。不依赖任何图形 API。
// ---------------------------------------------------------------------------

#include <asg/core/const_visitor.h>
#include <asg/export.h>
#include <asg/maths/box.h>
#include <asg/maths/mat4.h>

#include <vector>

namespace asg
{

class ASG_API ComputeBounds : public ConstVisitor
{
public:
    // 构造函数：`override_mask = mask_all` ⇒ **无视节点可见性掩码**（与 VSG
    // `CompileTraversal` / `CollectResourceRequirements` 在构造里置 `overrideMask`
    // 同款用法）。理由：包围盒是**空间属性** —— 隐藏一个组不该让父盒缩水，否则
    // 相机取景与 glTF `boundingVolume` 会随显隐抖动。掩码语义见 `core/inherit.h`。
    ComputeBounds() { override_mask = mask_all; }

    // 结果：世界空间包围盒。遍历后仍为**空盒**（`bounds.valid() == false`）
    // 表示子树里没有任何带位置数据的几何（而非"包围盒在原点"）。
    dbox bounds;

    // 节点遍历。asg 的 Visitor 是"逐级降级转调"（const_visitor.h）：MatrixTransform
    // 没有专属 apply 重载（核心 Visitor 不为新增节点类型扩张），故在此用 cast 识别——
    // 这正是 matrix_transform.h 记录的"Group 派生自动降级派发"用法。
    // 其余节点交 `traverse` 递归（Group / View 深入子节点；叶子为空实现）。
    void apply(const Node& node) override;

    // 几何：把（被索引到的）顶点变换到世界空间并入 bounds。
    void apply(const Geometry& geometry) override;

private:
    // 世界矩阵栈（进入 MatrixTransform 压入、离开弹出）；空栈 = 顶点已是世界量。
    std::vector<mat4> matrix_stack_;
};

} // namespace asg
