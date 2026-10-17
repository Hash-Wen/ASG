#pragma once

// ---------------------------------------------------------------------------
// InstancingNode（v6 `V6.5` 步 2「路线 A：逐实例属性」；对齐 vsg::InstanceNode 的
// Group 派生纯数据切片）
//
// 语义：**一个节点画 N 遍同一份几何**。逐实例变换是三个**可选**数组（缺省 = 单位变换）：
//     world_i = node_world · T_i · R_i · S_i        （规范「Transformation Order」）
// `node_world` = 父链累乘 × 本节点自身（本节点自身无变换 ⇒ 就是父链），故
// `DrawItemData.world` 仍然写"该实例组的父级世界矩阵"，着色器里再乘逐实例 `T·R·S`
// （口径见 `docs/planning/instancing.md` §14.4 `c`）。
//
// 与 `MatrixTransform` 的分工（这是新增类型而非给 `Geometry` 加字段的理由）：
//   · `MatrixTransform` = "每节点一个矩阵" ⇒ N 个实例 = N 个节点 = N 份缓冲 + N 次提交；
//   · `InstancingNode`  = "一个节点 N 个矩阵" ⇒ 逐实例数据走**实例率顶点槽**（
//     `InstanceDataStepRate = 1`），**一次提交**画 N 个实例。
// "1 份还是 N 份"必须是**节点类型的语义**，不能是 `Geometry` 上的运行时状态（否则
// 与"库给机制不给策略"相悖）；这是 `I2` 的定论（§9/§3 末）。
//
// 契约面（`I3`）：逐实例属性**只喂内置 VS**（`resources/shaders/record*.hlsl` 的实例化
// 版本）⇒ T1 用户 shader / ABI 面**零改动**。
//
// 子节点：**只认一个几何子树**（多几何 = 语义不明；收集时取第一个含几何的子树，
// 其余忽略并提示）。⚠️ 不抄 VSG 的"专用叶子"（`InstanceDraw*`）—— asg 的绘制是
// **数据式收集**（`backend/scene_collect.h` 产出 `(Geometry*, world)`），只要让收集
// 阶段认得本节点即可（§3 末）。
//
// 不引入新的 Visitor 重载：派生自 `Group` ⇒ 自动走 `apply(Group&)` 降级派发
// （同 `matrix_transform.h` 的说明；`visitor.h` 的核心不因新增节点类型扩张）。
//
// 实例数口径：`instance_count()` = 三个数组中**非空者的最小** `value_count()`
// （规范要求三者相等；不等时取最小 ⇒ 绝不越界，与读侧 `gltf_read.cpp:read_instance_matrices`
// 同一口径）。全空 ⇒ 0（**不画**：没有实例数据就不知道画几个）。
// ---------------------------------------------------------------------------

#include <asg/core/array.h>
#include <asg/core/copy_op.h>
#include <asg/export.h>
#include <asg/nodes/group.h>

#include <cstdint>

namespace asg
{

class ASG_API InstancingNode : public Inherit<Group, InstancingNode>
{
public:
    // 逐实例 TRS（三者均可为空：空 = 该分量取单位值）。
    ref_ptr<Vec3Array> translations; // T（空 = 全部 (0,0,0)）
    ref_ptr<Vec4Array> rotations;    // R（单位四元数；空 = 全部 (0,0,0,1)）
    ref_ptr<Vec3Array> scales;       // S（空 = 全部 (1,1,1)）
    ref_ptr<Vec3Array> colors;       // 逐实例颜色（空 = 全部 (1,1,1)，即退化为逐顶点色）
    // ⚠️ 着色器里 `color = 顶点色 × 逐实例色 × 材质主色` ⇒ 空数组时乘 1 逐位不变（对拍回归不破）。
    // ⚠️ 仅**现代三端**（VK/D3D11/D3D12）生效 —— GL 端实例缓冲是 4×3 矩阵整槽、已顶格 16 属性
    //   （`record_vs_gl_instanced.hlsl` 无 `inst_color` 槽）⇒ GL 忽略本数组（静默降级为逐顶点色）。

    InstancingNode() = default;

    // 拷贝构造（配合 `CopyOp` 克隆体系）：四个数组按**引用共享**（`Data` 是引用计数对象，
    // 与 `Geometry` 的四数组同款语义）；子节点按 `CopyOp` 语义处理 —— ⚠️ asg 的 `CopyOp`
    // **默认即浅拷贝**（无 `Duplicate` 表 ⇒ `operator()` 原样返回子对象），要深拷贝必须显式
    // 建表并**预登记**（`core/copy_op.h`；不是 VSG 那种 `DeepCopy` 枚举）。
    InstancingNode(const InstancingNode& rhs, const CopyOp& copyop = {});

    // 实例数（见文件头口径）。
    [[nodiscard]] std::uint32_t instance_count() const noexcept;

    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~InstancingNode() override;
};

} // namespace asg
