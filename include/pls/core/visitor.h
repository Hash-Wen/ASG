#pragma once

#include <pls/export.h>

namespace pls
{

// 前向声明所有可遍历类型。apply() 的参数为引用，声明阶段无需完整定义，
// 因此 visitor.h 不依赖任何具体节点头，从根上规避头文件循环包含。
class Object;
class Node;
class Group;
class Geometry;
class Camera;
class View;
class Window;
class Viewer;

// ---------------------------------------------------------------------------
// Visitor
//
// 场景图遍历的访问者基类，参考 vsg::Visitor 设计。与 Object::accept(Visitor&)
// 成对构成双重派发：调用 obj.accept(visitor) 时，obj 的静态类型在编译期被
// 锁定为具体节点类型（由 Inherit 生成的 accept 覆写保证），accept 再将 *this
// 提升为该类型并调用 Visitor::apply 的对应重载。
//
// 访问者只需覆写自己关心的 apply 重载，未覆写的类型走基类空实现（静默跳过），
// 因此"只关心部分节点"的访问者无需实现所有重载。
//
// 注意：每新增一个可遍历类型（节点/命令/数据），必须在此同步补充对应的
// apply() 重载声明，否则该类型无法被派发（编译期重载决议失败）。
// ---------------------------------------------------------------------------
class PLS_API Visitor
{
public:
    virtual ~Visitor() = default;

    virtual void apply(Object&) {}
    virtual void apply(Node&) {}
    virtual void apply(Group&) {}
    virtual void apply(Geometry&) {}
    virtual void apply(Camera&) {}
    virtual void apply(View&) {}
    virtual void apply(Window&) {}
    virtual void apply(Viewer&) {}
};

} // namespace pls
