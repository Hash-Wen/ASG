#pragma once

#include <asg/core/mask.h>

#include <asg/export.h>

namespace asg
{

// 前向声明所有可遍历类型，理由同 visitor.h。
class Object;
class Data;
class External;
class Objects;
class Asset;
class Node;
class Group;
class Geometry;
class Mesh;
class Camera;
class View;
class Window;
class Viewer;
class ViewMatrix;
class LookAt;

// ---------------------------------------------------------------------------
// ConstVisitor
//
// 常量访问者基类，参考 vsg::ConstVisitor 设计。与 Visitor 一一对应，区别在于
// apply 重载接受 const 引用，供只读遍历（包围体计算、统计、序列化等）使用。
// 遍历入口为 Object::accept(ConstVisitor&) const。
//
// apply 默认行为与 Visitor 同为「逐级降级转调」（P1-V，2026-09-04 对齐 VSG）：
//   仅 apply(const Object&) 为空实现（链终点）；其余 apply 向上转调其继承层级
//   直接基类，定义并入 src/core/visitor.cpp。ConstVisitor 仅覆盖 core 节点/
//   数据/视图类型（无 ui 事件集——const 访问者不处理事件，VSG 同）。
// ---------------------------------------------------------------------------
class ASG_API ConstVisitor
{
public:
    virtual ~ConstVisitor() = default;

    // 可见性掩码：语义与 `Visitor::traversal_mask` / `override_mask` **逐字相同**
    // （判定与收窄同在 `Inherit::accept`，见 visitor.h 处的完整说明）。
    Mask traversal_mask = mask_all;
    Mask override_mask = mask_off;

    virtual void apply(const Object&);
    virtual void apply(const Data&);
    virtual void apply(const External&);
    virtual void apply(const Objects&);
    // 资产对象层（D93）：同 Visitor::apply(Asset&)。
    virtual void apply(const Asset&);
    virtual void apply(const Node&);
    virtual void apply(const Group&);
    virtual void apply(const Geometry&);
    virtual void apply(const Mesh&);
    virtual void apply(const Camera&);
    virtual void apply(const View&);
    virtual void apply(const Window&);
    virtual void apply(const Viewer&);
    virtual void apply(const ViewMatrix&);
    virtual void apply(const LookAt&);
};

} // namespace asg
