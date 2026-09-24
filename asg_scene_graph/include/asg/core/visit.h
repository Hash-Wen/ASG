#pragma once

#include <asg/core/ref_ptr.h>

namespace asg
{

// ---------------------------------------------------------------------------
// 类型派发访问工具（参考 vsg::visit 设计）：构造（或复用）一个 Visitor，对
// 区间 / 单个对象 / 容器中的元素逐个调用 accept()，并把 visitor 返回给调用方
// 查询结果。省去手写循环与 accept 样板。
//
// 两族重载：
//   - visit<V>(...)            : 默认构造新 visitor，按值返回，可查询结果；
//   - visit(visitor, ...)      : 复用已有 visitor，返回其引用。
// 用法示例：
//   auto count = visit<CountVisitor>(nodes).count;
// ---------------------------------------------------------------------------

// --- 构造新 visitor -------------------------------------------------------

// 迭代器区间 [begin, end)。
template<typename V, typename I>
V visit(I begin, I end)
{
    V visitor;
    for (I itr = begin; itr != end; ++itr)
    {
        (*itr)->accept(visitor);
    }
    return visitor;
}

// 单个对象（ref_ptr 形式）。
template<typename V, typename P>
V visit(ref_ptr<P> ptr)
{
    V visitor;
    if (ptr) ptr->accept(visitor);
    return visitor;
}

// 单个对象（裸指针形式）。
template<typename V, typename P>
V visit(P* ptr)
{
    V visitor;
    if (ptr) ptr->accept(visitor);
    return visitor;
}

// 常量容器：遍历全部元素。
template<typename V, typename C>
V visit(const C& container)
{
    V visitor;
    for (const auto& object : container)
    {
        object->accept(visitor);
    }
    return visitor;
}

// 非常量容器。
template<typename V, typename C>
V visit(C& container)
{
    V visitor;
    for (auto& object : container)
    {
        object->accept(visitor);
    }
    return visitor;
}

// --- 复用已有 visitor -----------------------------------------------------

// 迭代器区间 [begin, end)。
template<typename V, typename I>
V& visit(V& visitor, I begin, I end)
{
    for (I itr = begin; itr != end; ++itr)
    {
        (*itr)->accept(visitor);
    }
    return visitor;
}

// 单个对象（ref_ptr 形式）。
template<typename V, typename P>
V& visit(V& visitor, ref_ptr<P> ptr)
{
    if (ptr) ptr->accept(visitor);
    return visitor;
}

// 单个对象（裸指针形式）。
template<typename V, typename P>
V& visit(V& visitor, P* ptr)
{
    if (ptr) ptr->accept(visitor);
    return visitor;
}

// 常量容器。
template<typename V, typename C>
V& visit(V& visitor, const C& container)
{
    for (const auto& object : container)
    {
        object->accept(visitor);
    }
    return visitor;
}

// 非常量容器。
template<typename V, typename C>
V& visit(V& visitor, C& container)
{
    for (auto& object : container)
    {
        object->accept(visitor);
    }
    return visitor;
}

} // namespace asg
