#pragma once

#include <pls/core/const_visitor.h>
#include <pls/core/ref_ptr.h>
#include <pls/core/visitor.h>

#include <utility>

namespace pls
{

// ---------------------------------------------------------------------------
// Inherit<Base, Derived>
//
// CRTP 派生模板，参考 vsg::Inherit 设计。具体节点类型只需声明
// `class Group : public Inherit<Node, Group>`，即可自动获得：
//   - accept(Visitor&) / accept(ConstVisitor&) const：双重派发入口，将 *this
//     静态提升为 Derived& 后分发给 Visitor::apply 的对应重载；
//   - create()：静态工厂，返回 ref_ptr<Derived>（侵入式体系下的受控构造点）；
//   - RTTI 三件套（2026-09 P0-G1 修复）：type_info()/is_compatible()/
//     sizeof_object() 返回 Derived 层信息（对齐 VSG Inherit 自动生成；此前
//     派生类型未覆写导致 type_info() 失真返回 typeid(Object)，见
//     docs/road_mappings/01_core_module/core_different.md「全局发现 G-1」）。
//
// 派生类型只需再声明自己的构造、数据成员与 class_name()，不再手写遍历样板。
// 要求：Derived 必须在 visitor.h / const_visitor.h 中注册了对应 apply 重载。
// 注意：Data/Array/Value 家族不经 Inherit（直接继承并手动覆写 RTTI），不受影响。
// ---------------------------------------------------------------------------
template<typename Base, typename Derived>
class Inherit : public Base
{
public:
    using base_type = Base;
    using derived_type = Derived;

    Inherit() = default;

    // 透传基类构造参数。
    template<typename... Args>
    explicit Inherit(Args&&... args) : Base(std::forward<Args>(args)...) {}

    // 透传构造参数的工厂（与 VSG 原版 Inherit::create 一致）：无参调用保持
    // 兼容，带参调用如 ScratchMemory::create(size) 亦可直接使用。
    template<typename... Args>
    static ref_ptr<Derived> create(Args&&... args)
    {
        return ref_ptr<Derived>{new Derived(std::forward<Args>(args)...)};
    }

    void accept(Visitor& visitor) override
    {
        visitor.apply(static_cast<Derived&>(*this));
    }

    void accept(ConstVisitor& visitor) const override
    {
        visitor.apply(static_cast<const Derived&>(*this));
    }

    // --- RTTI 三件套（G-1 修复）：以 Derived 层为准，沿 Base 链向上兼容 -----
    // 成员函数体在实例化时求值，此刻 Derived 已完整，typeid(Derived)/sizeof
    // 均可用（CRTP 惯用法）。
    size_t sizeof_object() const noexcept override { return sizeof(Derived); }
    const std::type_info& type_info() const noexcept override { return typeid(Derived); }
    bool is_compatible(const std::type_info& type) const noexcept override
    {
        return typeid(Derived) == type || Base::is_compatible(type);
    }
};

} // namespace pls
