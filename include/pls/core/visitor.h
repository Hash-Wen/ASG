#pragma once

#include <pls/core/object.h>

#include <pls/export.h>

namespace pls
{

// 前向声明所有可遍历类型。apply() 的参数为引用，声明阶段无需完整定义，
// 因此 visitor.h 不依赖任何具体节点头，从根上规避头文件循环包含。
class Object;
class Data;
class External;
class Objects;
class Node;
class Group;
class Geometry;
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

// ---------------------------------------------------------------------------
// Visitor
//
// 场景图遍历的访问者基类，参考 vsg::Visitor 设计（vsg::Visitor 直接
// : public Object——VSG 1.1.16 Visitor.h L182 实测；PLS 旧注释曾误记为
// Inherit<Object, Visitor>，2026-09 勘误）。访问者也是 Object，可被引用计数管理。
// 与 Object::accept(Visitor&) 成对构成双重派发：调用 obj.accept(visitor) 时，
// obj 的静态类型在编译期被锁定为具体节点类型（由 Inherit 生成的 accept 覆写
// 保证），accept 再将 *this 提升为该类型并调用 Visitor::apply 的对应重载。
//
// 访问者只需覆写自己关心的 apply 重载，未覆写的类型走基类空实现（静默跳过），
// 因此"只关心部分节点"的访问者无需实现所有重载。
//
// 与 VSG 一致直接继承 Object（不额外经 Inherit）：访问者自身不需要被遍历，
// Object::accept 默认行为（apply(Object&)）已足够，避免 visitor.h 与 inherit.h
// 的循环包含（inherit.h 依赖 visitor.h 完整定义）。
//
// 注意：每新增一个可遍历类型（节点/命令/数据），必须在此同步补充对应的
// apply() 重载声明，否则该类型无法被派发（编译期重载决议失败）。
// ---------------------------------------------------------------------------
class PLS_API Visitor : public Object
{
public:
    virtual ~Visitor() = default;

    virtual void apply(Object&) {}
    virtual void apply(Data&) {}
    virtual void apply(External&) {}
    virtual void apply(Objects&) {}
    virtual void apply(Node&) {}
    virtual void apply(Group&) {}
    virtual void apply(Geometry&) {}
    virtual void apply(Camera&) {}
    virtual void apply(View&) {}
    virtual void apply(Window&) {}
    virtual void apply(Viewer&) {}
    virtual void apply(ViewMatrix&) {}
    virtual void apply(LookAt&) {}

    // app 域事件类：事件处理器的分发入口（B1）。事件对象经各自 Inherit 生成的
    // accept 派发到对应 apply 重载，处理器覆写关心的重载即可，未覆写的走空实现。
    virtual void apply(UIEvent&) {}
    virtual void apply(WindowEvent&) {}
    virtual void apply(CloseWindowEvent&) {}
    virtual void apply(FocusInEvent&) {}
    virtual void apply(FocusOutEvent&) {}
    virtual void apply(PointerEvent&) {}
    virtual void apply(ButtonPressEvent&) {}
    virtual void apply(ButtonReleaseEvent&) {}
    virtual void apply(MoveEvent&) {}
    virtual void apply(KeyEvent&) {}
    virtual void apply(KeyPressEvent&) {}
    virtual void apply(KeyReleaseEvent&) {}
    virtual void apply(ScrollWheelEvent&) {}
};

} // namespace pls
