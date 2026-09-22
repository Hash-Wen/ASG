// Object 实现：遍历派发入口、RTTI 与附加数据（ObserverHook）生命周期。
//
// accept 的实现在 cpp 中完成（而非头文件内联），使 object.h 只需前向声明
// Visitor/ConstVisitor，彻底规避头文件循环包含（VSG 原版在头内联，
// 依赖 Include 顺序才可编译，这里显式解耦）。

#include <pls/core/object.h>

#include <typeindex>

#include <pls/core/observer_hook.h>
#include <pls/core/const_visitor.h>
#include <pls/core/copy_op.h>
#include <pls/core/metadata.h>
#include <pls/core/ref_ptr.h>
#include <pls/core/value.h>
#include <pls/core/visitor.h>

namespace pls
{

ref_ptr<Object> Object::create()
{
    // 工厂：裸 new 属于侵入式引用计数的受控构造点（紧跟 ref() 由 ref_ptr 持有），
    // 非业务裸 new 禁区（与 Inherit::create 同理）。
    return ref_ptr<Object>{new Object};
}

ref_ptr<Object> Object::create_if(bool flag)
{
    if (flag)
    {
        return ref_ptr<Object>{new Object};
    }
    return ref_ptr<Object>{};
}

Object::~Object()
{
    // 释放宿主对断链钩子的持有引用；若引用计数随之归零，ObserverHook 自删。
    // 元数据容器不在此释放（D93）：它由 `Asset` 用 `unique_ptr` 独占持有，随 Asset
    // 子对象自动析构 —— 不再需要"宿主 unref 一次"这套计数仪式。
    if (observer_hook_)
    {
        observer_hook_->unref();
    }
}

Object::Object(const Object& rhs) : Object(rhs, CopyOp{})
{
}

Object::Object(const Object& rhs, const CopyOp& copyop) : Object()
{
    // 登记克隆映射：若 rhs 已在表中（此前被克隆过），将本对象登记为其克隆，
    // 使后续引用 rhs 的克隆操作复用本对象，保持对象图共享关系。
    if (copyop.duplicate_)
    {
        if (auto itr = copyop.duplicate_->find(&rhs); itr != copyop.duplicate_->end())
        {
            // ref_ptr 无 operator=(T*)，经临时 ref_ptr 构造（+1）再 move 赋值。
            itr->second = ref_ptr<Object>{this};
        }
    }

    // 元数据不在此复制（D93）：只有 `Asset` 派生类型才持有元数据容器，其拷贝构造
    // 负责"深拷贝内容"（见 asset.cpp）。`Object` 自身已无元数据成员。
}

Object& Object::operator=(const Object& rhs)
{
    // `Object` 自身无数据成员 ⇒ 无需拷贝任何东西（D93 后元数据由 `Asset::operator=`
    // 负责；`Object::operator=` 保留以维持 API 与派生类的链式赋值）。
    (void)rhs;
    return *this;
}

void Object::accept(Visitor& visitor)
{
    visitor.apply(*this);
}

void Object::accept(ConstVisitor& visitor) const
{
    visitor.apply(*this);
}

const char* Object::class_name() const noexcept
{
    return "pls::Object";
}

int Object::compare(const Object& rhs) const
{
    // 同对象直接相等。
    if (this == &rhs)
    {
        return 0;
    }
    // 先比较动态类型（type_index 字典序，保证跨类型有稳定全序）。
    const auto this_id = std::type_index(typeid(*this));
    const auto rhs_id = std::type_index(typeid(rhs));
    if (this_id < rhs_id)
    {
        return -1;
    }
    if (this_id > rhs_id)
    {
        return 1;
    }
    // 类型相同：比较元数据（无容器的一方视为较小；空容器视为"有"）。
    // 经**虚只读** `metadata()` 取（D93：只有 `Asset` 派生类型有容器；非 Asset 双方
    // 都是 nullptr ⇒ 相等）。⚠️ 被调的 `Metadata::compare` 是普通成员函数，不会回调
    // `Object::compare`（否则无限递归）。
    const Metadata* lhs_metadata = metadata();
    const Metadata* rhs_metadata = rhs.metadata();
    if (lhs_metadata == rhs_metadata)
    {
        return 0;
    }
    if (lhs_metadata == nullptr)
    {
        return -1;
    }
    return rhs_metadata ? lhs_metadata->compare(*rhs_metadata) : 1;
}

ref_ptr<Object> Object::clone(const CopyOp& copyop) const
{
    // 映射表已登记本对象时返回其克隆（由 CopyOp::operator() / 拷贝构造维护）。
    if (copyop.duplicate_)
    {
        if (auto itr = copyop.duplicate_->find(this); itr != copyop.duplicate_->end())
        {
            return itr->second;
        }
    }
    // 未登记：返回自身强引用（Object 无额外数据，克隆等价于共享）。
    return ref_ptr<Object>{const_cast<Object*>(this)};
}

ref_ptr<Object> Object::clone() const
{
    // 便捷重载：无映射表的浅拷贝（虚调用，派生类覆写仍生效）。
    return clone(CopyOp{});
}

void Object::_attempt_delete() const noexcept
{
    // 附加对象存在时先协商：观察者（observer_ptr 等）若在竞态下重新拉起宿主
    // 引用，则放弃删除保安全（见 ObserverHook::signal_connected_object_to_be_deleted）。
    if (observer_hook_ == nullptr || observer_hook_->signal_connected_object_to_be_deleted())
    {
        delete this;
    }
}

ObserverHook* Object::get_or_create_observer_hook()
{
    // 裸 new 属于侵入式引用计数的受控构造点（紧跟 ref() 由宿主持有），
    // 非业务裸 new 禁区（与 Inherit::create 同理）。
    if (observer_hook_ == nullptr)
    {
        observer_hook_ = new ObserverHook(this);
        observer_hook_->ref();
    }
    return observer_hook_;
}

void Object::set_observer_hook(ObserverHook* observer_hook)
{
    if (observer_hook_ == observer_hook)
    {
        return;
    }
    if (observer_hook_)
    {
        observer_hook_->unref();
    }
    observer_hook_ = observer_hook;
    if (observer_hook_)
    {
        observer_hook_->ref();
    }
}

} // namespace pls
