#pragma once

#include <pls/app/camera.h>
#include <pls/core/copy_op.h>
#include <pls/nodes/group.h>

namespace pls
{

// ---------------------------------------------------------------------------
// View
//
// 视图：配对相机与场景子图。参考 vsg::View 设计（Inherit<Group, View>）：
// 作为 Group 持有场景子图（children），并通过 camera 成员指定渲染用的相机。
//
// VSG 原版还含 viewID/features/mask/bins/viewDependentState 等渲染功能，
// PLS 最小化仅保留 camera（M4/M5 渲染功能按需补回）。
// ---------------------------------------------------------------------------
class PLS_API View : public Inherit<Group, View>
{
public:
    // 构造：配对相机 + 可选场景子图（作为子节点加入）。
    explicit View(ref_ptr<Camera> camera = {}, ref_ptr<Node> scene_graph = {});

    // 拷贝构造（配合 CopyOp 克隆体系）：camera 经 copyop 克隆（共享映射表），
    // 子节点由基类 Group 深拷贝。
    View(const View& rhs, const CopyOp& copyop = {});

    // 克隆自身（必须覆写，否则 Group::clone 会把 View 切片成 Group）。
    ref_ptr<Object> clone(const CopyOp& copyop) const override;

    // 相机（getter / setter）。
    const ref_ptr<Camera>& camera() const noexcept { return camera_; }
    void set_camera(ref_ptr<Camera> camera) { camera_ = std::move(camera); }

    const char* class_name() const noexcept override;

protected:
    ~View() override;

private:
    ref_ptr<Camera> camera_;
};

} // namespace pls
