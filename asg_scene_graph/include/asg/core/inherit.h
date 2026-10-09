#pragma once

#include <asg/core/const_visitor.h>
#include <asg/core/mask.h>
#include <asg/core/ref_ptr.h>
#include <asg/core/visitor.h>

#include <utility>

namespace asg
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
//     docs/audit/core/core_different.md「全局发现 G-1」）。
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

    // --- 可见性掩码门（递归前剪枝，单点实现）---------------------------------
    // 返回 false ⇒ 本节点**及其整棵子树**都不访问（**不改动 visitor 任何状态**）。
    // 返回 true ⇒ `cached` 得到**进入本节点前**的掩码（供调用方访问完恢复），并把
    // `traversal_mask` 收窄为 `& (override_mask | node.mask())` 供子树使用。
    // ⚠️ 顺序要紧（VSG `vsg/app/View.h::t_accept` 同款）：**先缓存、后收窄** ——
    // 若把缓存写在收窄之后，等于把"收窄后的值"当作"进入前的值"恢复，于是**兄弟
    // 节点会看到被本节点收窄过的掩码**（路径隔离被破坏；2026-10-08 实测踩过一次，
    // 由 `tests/nodes/node_mask_test.cpp` 的 DAG「两位都要」用例钉住）。
    // 非节点对象（`Object::is_scene_graph_node == false`）恒通过 ⇒ 语义与开销透明。
    template<typename V>
    static bool mask_enter(const Derived& node, V& visitor, Mask& cached)
    {
        if constexpr (Derived::is_scene_graph_node)
        {
            // ⚠️ 相对 VSG 原式的一处细化：VSG 收窄只用 `& node.mask`，于是
            // `override_mask` 只能让**该节点自己**通过、其后代仍会被剪掉；这里把
            // `override_mask` 的位一并保留 ⇒ "强制通过"对整棵子树有效（包围盒等
            // "无视可见性"的遍历需要）。`override_mask == mask_off`（默认）时两式
            // 逐个位相同。
            const Mask allow = visitor.override_mask | node.mask();
            if (!mask_intersects(visitor.traversal_mask, allow))
            {
                return false;
            }
            cached = visitor.traversal_mask;
            visitor.traversal_mask &= allow;
            return true;
        }
        else
        {
            return true;
        }
    }

    // 双重派发 + 掩码门。门放在 accept（而非 `Group::traverse`）⇒ **每个节点**
    // （含 Geometry / Light 等叶子）都被判一次，`View` 作根时同样受判。
    // ⚠️ DAG：同一节点可被多个 Group 引用（asg 无"单父"约束）⇒ 该节点**没有**唯一的
    // "是否可见"答案，只有"经某条路径是否可见"。掩码是**遍历路径上的状态**（下面
    // 的收窄 + 恢复），故共享节点按路径独立判定，且**不在节点上留任何痕迹**。
    void accept(Visitor& visitor) override
    {
        if constexpr (Derived::is_scene_graph_node)
        {
            Mask cached_mask = mask_all;
            if (!mask_enter(static_cast<const Derived&>(*this), visitor, cached_mask))
            {
                return;
            }
            visitor.apply(static_cast<Derived&>(*this));
            visitor.traversal_mask = cached_mask;
        }
        else
        {
            visitor.apply(static_cast<Derived&>(*this));
        }
    }

    void accept(ConstVisitor& visitor) const override
    {
        if constexpr (Derived::is_scene_graph_node)
        {
            Mask cached_mask = mask_all;
            if (!mask_enter(static_cast<const Derived&>(*this), visitor, cached_mask))
            {
                return;
            }
            visitor.apply(static_cast<const Derived&>(*this));
            visitor.traversal_mask = cached_mask;
        }
        else
        {
            visitor.apply(static_cast<const Derived&>(*this));
        }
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

} // namespace asg
