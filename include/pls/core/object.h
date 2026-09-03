#pragma once

#include <atomic>
#include <cstddef>
#include <string>
#include <typeinfo>

#include <pls/export.h>

namespace pls
{

// 前向声明访问者类型：accept 的实现在 object.cpp 中完成，头文件无需完整定义，
// 从而避免与 visitor.h / const_visitor.h 形成循环包含。
class Visitor;
class ConstVisitor;
class Auxiliary;
class CopyOp;

// 前向声明 ref_ptr 模板：仅作参数/返回值声明用，实现在调用点实例化。
// 不能 include ref_ptr.h（其依赖本头文件，会形成循环包含）。
template<typename T>
class ref_ptr;

// ---------------------------------------------------------------------------
// Object
//
// 侵入式引用计数基类，参考 vsg::Object 设计。所有堆上分配的场景图类型都
// 继承自 Object，并由 ref_ptr<T> 而非裸指针管理生命周期。
// ---------------------------------------------------------------------------
class Input;   // io 域前向声明：read/write 序列化虚函数签名需要（core 公共头零依赖）
class Output;  // 同 Input
class PLS_API Object
{
public:
    Object() = default;

    // 工厂：侵入式引用计数的受控构造点（裸 new 仅允许出现在此处，
    // 与 Inherit::create 同理）。实现见 object.cpp（需 ref_ptr 完整定义）。
    static ref_ptr<Object> create();
    static ref_ptr<Object> create_if(bool flag);

    // 拷贝构造（浅拷贝）：复制元数据，不登记克隆关系（完整克隆见 clone()）。
    // 委托双参数重载（CopyOp{}），实现见 object.cpp。
    Object(const Object& rhs);

    // 拷贝构造（配合 CopyOp 克隆体系）：登记克隆映射并复制元数据，
    // 由派生类的克隆覆写内部调用。
    Object(const Object& rhs, const CopyOp& copyop);

    // 拷贝赋值：仅复制元数据（附加数据），不登记克隆映射。
    Object& operator=(const Object& rhs);

    // --- 侵入式引用计数 ---------------------------------------------------
    void ref() const noexcept { ++ref_count_; }

    // 计数归零后经 _attempt_delete 协商再删除：若存在观察者（Auxiliary）且
    // 竞态下引用被重新拉起，则放弃删除保安全（见 auxiliary.cpp 断链协商）。
    void unref() const noexcept
    {
        if (ref_count_.fetch_sub(1, std::memory_order_acq_rel) == 1)
        {
            _attempt_delete();
        }
    }

    // 仅递减计数、不释放对象，供对象池等复用场景使用。
    void unref_nodelete() const noexcept { --ref_count_; }

    std::size_t reference_count() const noexcept { return ref_count_.load(std::memory_order_relaxed); }

    // --- 遍历支持（双重派发） ----------------------------------------------
    // 将自身分发给 visitor 的 apply 对应重载。具体节点类型通过 Inherit 自动
    // 覆写为 apply(Derived&)；Object 的默认实现仅分发为 apply(Object&)。
    virtual void accept(Visitor& visitor);
    virtual void accept(ConstVisitor& visitor) const;

    // 遍历子节点：Object 为叶子节点，空实现；组合节点（Group 等）覆写以
    // 递归遍历子节点（与 VSG 原版一致，traverse 与 accept 成对提供）。
    virtual void traverse(Visitor&) {}
    virtual void traverse(ConstVisitor&) const {}

    // 类名（RTTI），用于调试输出与类型识别。
    virtual const char* class_name() const noexcept;

    // --- RTTI（对齐 VSG）----------------------------------------------------
    // 对象实际占用字节数（派生类覆写返回 sizeof(Derived)，供分配器/序列化用）。
    virtual std::size_t sizeof_object() const noexcept { return sizeof(Object); }
    // 对象的 std::type_info 引用，用于类型识别与兼容性判断。
    virtual const std::type_info& type_info() const noexcept { return typeid(Object); }
    // 判断是否与给定 type_info 兼容（相等即同类型）。
    virtual bool is_compatible(const std::type_info& type) const noexcept { return typeid(Object) == type; }

    // 安全向下转型（dynamic_cast 封装，失败返回 nullptr），对齐 VSG 成员 cast。
    template<typename T>
    T* cast() noexcept { return dynamic_cast<T*>(this); }
    template<typename T>
    const T* cast() const noexcept { return dynamic_cast<const T*>(this); }

    // 克隆自身（配合 CopyOp）：提供映射表时登记/查找克隆结果，无映射表时
    // 返回自身强引用（浅拷贝，见 CopyOp 说明）。
    virtual ref_ptr<Object> clone(const CopyOp& copyop) const;

    // 便捷重载：浅拷贝（无克隆映射表），等价于 clone(CopyOp{})。
    ref_ptr<Object> clone() const;

    // 是否与 rhs 指向同一对象（指针相等比较）。
    bool is_same_object(const Object& rhs) const noexcept { return this == &rhs; }

    // 三态比较（对齐 VSG Object::compare）：先按动态类型 type_index 字典序比较，
    // 类型相同再比较附加数据（Auxiliary::compare）。返回 -1 / 0 / 1。
    virtual int compare(const Object& rhs) const;

    // --- 序列化（io 阶段 6 回补）--------------------------------------------
    // 对象自述读写：Input/Output 创建/写出对象后回调此虚函数填充/提取内容。
    // 默认空实现（Object 自身无序列化状态）；Data/Options 等在各自 cpp 覆写
    // （头文件仅前向声明 io 类型，core 公共头保持零依赖）。
    virtual void read(Input& input) { (void)input; }
    virtual void write(Output& output) const { (void)output; }

    // --- 附加数据（Auxiliary）与元数据 ------------------------------------
    // 获取或创建附加对象（首次调用创建并持有一份引用）。
    Auxiliary* or_create_auxiliary();
    // 获取已有附加对象，未创建时为 nullptr。
    Auxiliary* auxiliary() noexcept { return auxiliary_; }
    const Auxiliary* auxiliary() const noexcept { return auxiliary_; }

    // 元数据容器转发（key -> ref_ptr<Object>），首次 set 时自动创建 auxiliary。
    void set_object(const std::string& key, const ref_ptr<Object>& object);
    Object* object(const std::string& key);
    const Object* object(const std::string& key) const;
    ref_ptr<Object> ref_object(const std::string& key);
    ref_ptr<const Object> ref_object(const std::string& key) const;
    void remove_object(const std::string& key) const;

    // --- 类型化元数据（单值 Value<T> 承载） ---------------------------------
    // 以 Value<T> Data 对象存储标量/字符串/vec 等元数据。模板 set_value<T>/
    // get_value<T> 声明在 object.h、定义在 value.h（需 Value<T> 完整定义）；
    // const char* 便捷重载定义在 object.cpp（Object 类级 PLS_API 下头内
    // inline 无法在 DLL emit，见 value.h 注释）。使用 set_value/get_value 的
    // TU 需同时包含 <pls/core/value.h>（与 VSG Object.h 声明 / Value.h 定义
    // 同构）。
    template<typename T>
    void set_value(const std::string& key, const T& value);
    // const char* 便捷重载：按 std::string 存入（Value<std::string>）。
    void set_value(const std::string& key, const char* value);
    // 读回单值：键不存在或动态类型非 Value<T> 时返回 false 且不改动 value。
    template<typename T>
    bool get_value(const std::string& key, T& value) const;

    // 键对应对象的安全向下转型（dynamic_cast 封装，失败返回 nullptr），
    // 等价于 object(key)->cast<T>()。dynamic_cast 不依赖 Value，故内联于此。
    template<typename T>
    T* object(const std::string& key) { return dynamic_cast<T*>(object(key)); }
    template<typename T>
    const T* object(const std::string& key) const { return dynamic_cast<const T*>(object(key)); }
    template<typename T>
    ref_ptr<T> ref_object(const std::string& key) { return ref_ptr<T>(dynamic_cast<T*>(object(key))); }
    template<typename T>
    ref_ptr<const T> ref_object(const std::string& key) const { return ref_ptr<const T>(dynamic_cast<const T*>(object(key))); }

protected:
    // 析构函数设为 protected（与 VSG 一致）：禁止栈上声明对象与裸 delete，
    // 生命周期只能经 ref_ptr 引用计数归零后的 _attempt_delete 协商删除，
    // 从编译期封死误用（此前 public 析构导致的 _CrtIsValidHeapPointer 事故根因）。
    virtual ~Object();

    // 引用计数归零后的删除协商钩子（见 unref）：默认直接删除；观察者机制
    // （Auxiliary）可经 signal_connected_object_to_be_deleted 拦截此路径。
    virtual void _attempt_delete() const noexcept;
    // 替换附加对象（供内部使用）。
    void set_auxiliary(Auxiliary* auxiliary);

private:
    mutable std::atomic<std::size_t> ref_count_{0};
    Auxiliary* auxiliary_{nullptr};
};

// 辅助函数：将 Object 裸指针安全向下转型（对齐 VSG 类外 cast，R 由参数自动推导）。
template<typename T, typename R>
T* cast(R* object) noexcept
{
    return object ? object->template cast<T>() : nullptr;
}

} // namespace pls
