#pragma once

#include <asg/core/mask.h>
#include <asg/core/object.h>

#include <asg/export.h>

namespace asg
{

// 前向声明所有可遍历类型。apply() 的参数为引用，声明阶段无需完整定义，
// 因此 visitor.h 不依赖任何具体节点头，从根上规避头文件循环包含。
// 各 apply 的降级转调定义集中在 src/core/visitor.cpp（该 TU 是派发枢纽，
// 横跨 nodes/app/ui 各域头，见 core_todo_list.md P1-V）。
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

// app 域视图矩阵（B2，对齐 VSG vsg/app/ViewMatrix）：Camera 持有的视图策略
// 抽象及其 LookAt 具体实现，同样经 Visitor 双重派发（供遍历/调试访问）。
class ViewMatrix;
class LookAt;

// ui 域事件类（B1 事件体系，对齐 VSG vsg/ui）：应用层事件同样经 Visitor 双重
// 派发，事件处理器（如 Trackball / CloseHandler）通过覆写 apply 重载接收事件。
class UIEvent;
class WindowEvent;
class CloseWindowEvent;
class FocusInEvent;
class FocusOutEvent;
class PointerEvent;
class ButtonPressEvent;
class ButtonReleaseEvent;
class MoveEvent;
class KeyEvent;
class KeyPressEvent;
class KeyReleaseEvent;
class ScrollWheelEvent;
class FrameEvent;

// ---------------------------------------------------------------------------
// Visitor
//
// 场景图遍历的访问者基类，参考 vsg::Visitor 设计（vsg::Visitor 直接
// : public Object——VSG 1.1.16 Visitor.h L182 实测；asg 旧注释曾误记为
// Inherit<Object, Visitor>，2026-09 勘误）。访问者也是 Object，可被引用计数管理。
// 与 Object::accept(Visitor&) 成对构成双重派发：调用 obj.accept(visitor) 时，
// obj 的静态类型在编译期被锁定为具体节点类型（由 Inherit 生成的 accept 覆写
// 保证），accept 再将 *this 提升为该类型并调用 Visitor::apply 的对应重载。
//
// apply 默认行为为 VSG 式「逐级降级转调」（P1-V，2026-09-04 对齐）：
//   仅 apply(Object&) 是空实现（链终点）；其余 apply 均实现为向上转调其继承
//   层级直接基类，如 apply(View&) { apply(static_cast<Group&>(view)); }。
//   定义见 src/core/visitor.cpp。因此访问者只需覆写自己关心的类型或其祖先：
//   未覆写的叶子会沿链上抛——例如只覆写 apply(Node&) 的访问者也能收到
//   Group/Geometry/Camera 等 Node 派生子类；事件处理器覆写 apply(WindowEvent&)
//   即可收到全部 12 个事件叶。覆写精确类型仍优先命中且不会重复触发。
//
// 注意：每新增一个可遍历类型（节点/命令/数据），必须在此同步补充对应的
// apply() 重载声明，并在 visitor.cpp 补其降级转调，否则该类型无法被派发
// （编译期重载决议失败）。
// ---------------------------------------------------------------------------
class ASG_API Visitor : public Object
{
public:
    virtual ~Visitor() = default;

    // --- 可见性掩码（对齐 vsg::Visitor 的 traversalMask / overrideMask）------
    // 剪枝判定与"沿树收窄"都发生在 `Inherit::accept`（单点，见 inherit.h 的
    // mask_gate）：
    //   - `traversal_mask`：本访问者**想看**的位。节点与它相交才被访问；进入
    //     节点后**收窄**为 `traversal_mask & (override_mask | node.mask())`，
    //     该节点访问完**恢复** ⇒ 掩码是**遍历路径上的状态**、不写在节点上。
    //     ⚠️ 这正是共享子节点（DAG）正确的原因：同一节点经不同父路径可达时，
    //     准入与否**按路径独立判定**，节点上不存在"有效可见性"这种值。
    //   - `override_mask`：**强制通过**的位（`| node.mask()` 同时参与判定与收窄）。
    //     用于"无视可见性"的遍历 —— 典型即**包围盒计算**（空间属性不随显隐变化，
    //     见 nodes/compute_bounds.h 构造函数）。
    // 默认值 `mask_all` / `mask_off` ⇒ 既有访问者行为**逐字不变**（全 1 掩码与
    // 任何节点掩码都相交，且收窄为恒等）。
    Mask traversal_mask = mask_all;
    Mask override_mask = mask_off;

    virtual void apply(Object&);
    virtual void apply(Data&);
    virtual void apply(External&);
    virtual void apply(Objects&);
    // 资产对象层（D93）：`Node` 系与 `Material` / `Image` / `Sampler` 的共同基类。
    // 增删可遍历类型时必须同步此处 + const_visitor.h + visitor.cpp（见类注释末段）。
    virtual void apply(Asset&);
    virtual void apply(Node&);
    virtual void apply(Group&);
    virtual void apply(Geometry&);
    virtual void apply(Mesh&);
    virtual void apply(Camera&);
    virtual void apply(View&);
    virtual void apply(Window&);
    virtual void apply(Viewer&);
    virtual void apply(ViewMatrix&);
    virtual void apply(LookAt&);

    // app 域事件类：事件处理器的分发入口（B1）。事件对象经各自 Inherit 生成的
    // accept 派发到对应 apply 重载，处理器覆写关心的重载即可；未覆写的事件沿
    // 降级链上抛至 apply(Object&)（空实现，静默丢弃）。
    virtual void apply(UIEvent&);
    virtual void apply(WindowEvent&);
    virtual void apply(CloseWindowEvent&);
    virtual void apply(FocusInEvent&);
    virtual void apply(FocusOutEvent&);
    virtual void apply(PointerEvent&);
    virtual void apply(ButtonPressEvent&);
    virtual void apply(ButtonReleaseEvent&);
    virtual void apply(MoveEvent&);
    virtual void apply(KeyEvent&);
    virtual void apply(KeyPressEvent&);
    virtual void apply(KeyReleaseEvent&);
    virtual void apply(ScrollWheelEvent&);
    // 每帧事件（Viewer 每帧生成）：供需要"按帧推进"的处理器使用（Trackball 的
    // 惯性 throw / 视点缓动）。降级链：FrameEvent → UIEvent（它**不是**窗口事件）。
    virtual void apply(FrameEvent&);
};

} // namespace asg
