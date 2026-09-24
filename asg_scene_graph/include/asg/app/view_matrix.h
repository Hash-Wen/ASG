#pragma once

#include <asg/core/copy_op.h>
#include <asg/core/inherit.h>
#include <asg/maths/transform.h>

namespace asg
{

// ---------------------------------------------------------------------------
// ViewMatrix
//
// 视图矩阵抽象基类（对齐 VSG vsg::ViewMatrix）。Camera 持有 ref_ptr<ViewMatrix>，
// 通过 transform() 获取视图矩阵（world → view），从而把「相机位置/朝向」抽象为
// 可插拔策略——LookAt 是最常用的一种，后续可扩展其他策略（如追踪相机）。
//
// 与 VSG 的差异（有意裁剪）：
//   - 无 io 序列化，裁剪 read()/write()/VSG_type_name()；
//   - 用 float（mat4/vec3），未引入 VSG 的 double 精度 + origin 大坐标平移机制
//     （无天文尺度场景需求）；
//   - 因此 ViewMatrix/LookAt 均为 header-only（虚函数全部 inline，vtable 靠
//     COMDAT 折叠），不加 ASG_API，与 ui 域事件类同一约定。
// ---------------------------------------------------------------------------
class ViewMatrix : public Inherit<Object, ViewMatrix>
{
public:
    ViewMatrix() = default;

    // 拷贝构造（配合 CopyOp 克隆体系）。
    explicit ViewMatrix(const ViewMatrix& view_matrix, const CopyOp& copyop = {}) : Inherit(view_matrix, copyop) {}

    // 计算视图矩阵（world → view），纯虚，由具体策略实现。
    virtual mat4 transform() const = 0;

    const char* class_name() const noexcept override { return "asg::ViewMatrix"; }
};

// ---------------------------------------------------------------------------
// LookAt
//
// 由 eye/center/up 三点定义的视图矩阵（对齐 VSG vsg::LookAt）。构造时把 up
// 正交化到与视线方向垂直（对齐 VSG 原版），transform() 复用 maths::lookAt 得到
// 列主序视图矩阵（右手系，视线方向映射到 NDC 的 -Z，与 Diligent/Vulkan 反深度
// 一致）。eye/center/up 公开暴露，供 Trackball 等交互逻辑直接读写。
// ---------------------------------------------------------------------------
class LookAt : public Inherit<ViewMatrix, LookAt>
{
public:
    // 默认：相机位于原点、看向 -Z、Y 朝上（transform() 即单位矩阵）。
    LookAt() : eye(0.0f, 0.0f, 0.0f), center(0.0f, 0.0f, -1.0f), up(0.0f, 1.0f, 0.0f) {}

    // 拷贝构造（配合 CopyOp 克隆体系）。
    LookAt(const LookAt& look_at, const CopyOp& copyop = {}) :
        Inherit(look_at, copyop), eye(look_at.eye), center(look_at.center), up(look_at.up) {}

    // 由 eye/center/up 构造：内部把 up 正交化到与视线方向垂直（对齐 VSG 原版）。
    LookAt(const vec3& in_eye, const vec3& in_center, const vec3& in_up) :
        eye(in_eye), center(in_center), up(in_up)
    {
        vec3 forward = normalize(center - eye);
        vec3 side = normalize(cross(forward, up));
        up = normalize(cross(side, forward));
    }

    // 无默认参数：与项目其他 override 保持一致（避免 clang-tidy virtual-default-arguments），
    // 无参克隆走 Object::clone() 便捷重载。
    ref_ptr<Object> clone(const CopyOp& copyop) const override { return LookAt::create(*this, copyop); }

    mat4 transform() const override { return lookAt(eye, center, up); }

    const char* class_name() const noexcept override { return "asg::LookAt"; }

    // 视线三要素（公开，供 Trackball 等直接读写）。
    vec3 eye;
    vec3 center;
    vec3 up;
};

} // namespace asg
