#pragma once

#include <pls/export.h>

namespace pls
{

// 前向声明所有可遍历类型，理由同 visitor.h。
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
class ViewMatrix;
class LookAt;

// ---------------------------------------------------------------------------
// ConstVisitor
//
// 常量访问者基类，参考 vsg::ConstVisitor 设计。与 Visitor 一一对应，区别在于
// apply 重载接受 const 引用，供只读遍历（包围体计算、统计、序列化等）使用。
// 遍历入口为 Object::accept(ConstVisitor&) const。
// ---------------------------------------------------------------------------
class PLS_API ConstVisitor
{
public:
    virtual ~ConstVisitor() = default;

    virtual void apply(const Object&) {}
    virtual void apply(const Data&) {}
    virtual void apply(const External&) {}
    virtual void apply(const Objects&) {}
    virtual void apply(const Node&) {}
    virtual void apply(const Group&) {}
    virtual void apply(const Geometry&) {}
    virtual void apply(const Camera&) {}
    virtual void apply(const View&) {}
    virtual void apply(const Window&) {}
    virtual void apply(const Viewer&) {}
    virtual void apply(const ViewMatrix&) {}
    virtual void apply(const LookAt&) {}
};

} // namespace pls
