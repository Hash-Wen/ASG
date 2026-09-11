#pragma once

// ---------------------------------------------------------------------------
// MatrixTransform（Scene Transform 里程碑 ST0，对齐 vsg::MatrixTransform 的
// Group 派生纯数据切片）
//
//   vsg::MatrixTransform : public Inherit<Group, Transform>   （Transform 持矩阵）
//   PLS:  MatrixTransform : public Inherit<Group, MatrixTransform>
//
// 为什么继承 Group 而非 Node：遍历器（GeometryCollector 等）只对 Group 递归
// 子节点，MatrixTransform 作为 Group 派生会自动走 apply(Group&) 降级派发，
// 无需为新增节点类型改动核心 Visitor（visitor.h/visitor.cpp）。
//
// 语义：matrix 是该子树相对父系的**局部变换**（列主序 mat4，顶点列向量 p' = matrix * p）。
// backend 遍历时把局部矩阵沿树累乘为世界矩阵，再于 geometry_cache 打包阶段把位置/
// 法线烘焙进顶点（attribute 路线，per-draw uniform 在 DG GL 不可用，见
// docs/troubleshooting/gl_backend.md §8.5）。
// ---------------------------------------------------------------------------

#include <pls/core/copy_op.h>
#include <pls/export.h>
#include <pls/maths/mat4.h>
#include <pls/nodes/group.h>

namespace pls
{

class PLS_API MatrixTransform : public Inherit<Group, MatrixTransform>
{
public:
    // 局部变换矩阵（列主序，默认单位）。rotation/translation/scale 均可表达。
    mat4 matrix{};

    MatrixTransform() = default;

    // 便捷：直接给局部矩阵构造。
    explicit MatrixTransform(mat4 m) noexcept : matrix(m) {}

    // 拷贝构造（配合 CopyOp 克隆体系）：子节点经基类 Group 深拷贝，矩阵按值复制。
    MatrixTransform(const MatrixTransform& rhs, const CopyOp& copyop = {});

    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~MatrixTransform() override;
};

} // namespace pls
