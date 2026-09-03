// Object 实现：遍历派发入口、RTTI 与附加数据（Auxiliary）生命周期。
//
// accept 的实现在 cpp 中完成（而非头文件内联），使 object.h 只需前向声明
// Visitor/ConstVisitor，彻底规避头文件循环包含（VSG 原版在头内联，
// 依赖 Include 顺序才可编译，这里显式解耦）。

#include <pls/core/object.h>

#include <typeindex>

#include <pls/core/auxiliary.h>
#include <pls/core/const_visitor.h>
#include <pls/core/copy_op.h>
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
    // 释放宿主对附加对象的持有引用；若引用计数随之归零，Auxiliary 自删。
    if (auxiliary_)
    {
        auxiliary_->unref();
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

    // 复制元数据：仅当 rhs 的附加对象为其独有（connected_object 指向 rhs）时
    // 才整表复制，避免误拷贝共享的第三方附加对象。
    if (rhs.auxiliary_ && rhs.auxiliary_->connected_object() == &rhs)
    {
        auto& user_objects = or_create_auxiliary()->user_objects_;
        user_objects = rhs.auxiliary_->user_objects_;
        // 提供映射表时，元数据引用的对象也一并克隆（保持图内共享）。
        if (copyop.duplicate_)
        {
            for (auto& itr : user_objects)
            {
                itr.second = copyop(itr.second);
            }
        }
    }
}

Object& Object::operator=(const Object& rhs)
{
    if (this != &rhs)
    {
        // 拷贝赋值仅同步元数据（附加数据），不登记克隆映射。
        if (rhs.auxiliary_)
        {
            or_create_auxiliary()->user_objects_ = rhs.auxiliary_->user_objects_;
        }
    }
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
    // 类型相同：比较附加数据（无附加数据的一方视为较小）。
    if (auxiliary_ == rhs.auxiliary_)
    {
        return 0;
    }
    return auxiliary_ ? (rhs.auxiliary_ ? auxiliary_->compare(*rhs.auxiliary_) : 1)
                      : (rhs.auxiliary_ ? -1 : 0);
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
    // 引用，则放弃删除保安全（见 Auxiliary::signal_connected_object_to_be_deleted）。
    if (auxiliary_ == nullptr || auxiliary_->signal_connected_object_to_be_deleted())
    {
        delete this;
    }
}

Auxiliary* Object::or_create_auxiliary()
{
    // 裸 new 属于侵入式引用计数的受控构造点（紧跟 ref() 由宿主持有），
    // 非业务裸 new 禁区（与 Inherit::create 同理）。
    if (auxiliary_ == nullptr)
    {
        auxiliary_ = new Auxiliary(this);
        auxiliary_->ref();
    }
    return auxiliary_;
}

void Object::set_auxiliary(Auxiliary* auxiliary)
{
    if (auxiliary_ == auxiliary)
    {
        return;
    }
    if (auxiliary_)
    {
        auxiliary_->unref();
    }
    auxiliary_ = auxiliary;
    if (auxiliary_)
    {
        auxiliary_->ref();
    }
}

void Object::set_object(const std::string& key, const ref_ptr<Object>& object)
{
    or_create_auxiliary()->set_object(key, object);
}

void Object::set_value(const std::string& key, const char* value)
{
    // const char* 便捷重载：按 Value<std::string> 存储（模板 set_value 的 T
    // 推导为 const char[N]/const char* 不匹配 string 语义，故需专门重载）。
    // 定义于此而非 value.h 头内 inline：Object 类级 PLS_API（dllexport/dllimport）
    // 下头内定义无 DLL emit，使用方链接会 LNK2019（详见 value.h 注释）。
    set_object(key, StringValue::create(value));
}

Object* Object::object(const std::string& key)
{
    return auxiliary_ ? auxiliary_->object(key) : nullptr;
}

const Object* Object::object(const std::string& key) const
{
    return auxiliary_ ? auxiliary_->object(key) : nullptr;
}

ref_ptr<Object> Object::ref_object(const std::string& key)
{
    // 显式 if 而非三元：ref_object 的 const/非 const 重载仅以限定符区分且
    // 返回类型不同，三元运算会在 MSVC 上触发歧义重载决议。
    if (auxiliary_)
    {
        return auxiliary_->ref_object(key);
    }
    return ref_ptr<Object>{};
}

ref_ptr<const Object> Object::ref_object(const std::string& key) const
{
    if (auxiliary_)
    {
        return auxiliary_->ref_object(key);
    }
    return ref_ptr<const Object>{};
}

void Object::remove_object(const std::string& key) const {
    if (auxiliary_)
    {
        auxiliary_->remove_object(key);
    }
}

} // namespace pls
