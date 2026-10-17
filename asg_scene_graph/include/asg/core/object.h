#pragma once

#include <atomic>
#include <cstddef>
#include <string>
#include <typeinfo>

#include <asg/export.h>

namespace asg
{

// 前向声明访问者类型：accept 的实现在 object.cpp 中完成，头文件无需完整定义，
// 从而避免与 visitor.h / const_visitor.h 形成循环包含。
class Visitor;
class ConstVisitor;
class ObserverHook;
class Metadata;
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
class ASG_API Object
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

    // 计数归零后经 _attempt_delete 协商再删除：若存在观察者（ObserverHook）且
    // 竞态下引用被重新拉起，则放弃删除保安全（见 observer_hook.cpp 断链协商）。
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

    // --- 场景图节点标识（编译期）------------------------------------------
    // 是否**场景图节点**（`Node` 家族）：供 `Inherit::accept` 用 `if constexpr`
    // 决定是否施加可见性掩码门（见 `inherit.h` 的 `mask_gate`）⇒ 非节点类型
    // **零开销、零行为变化**（accept 分派与今天逐字相同）。
    //   - `true`：`Node` 及其派生（Group / Geometry / MatrixTransform / Camera /
    //     Light 及 4 派生 / View）⇒ 参与掩码剪枝（数据面见 `nodes/node.h` 的
    //     `mask()` / `set_mask()`）；
    //   - `false`：其余 Object 派生（`Data` 家族 / `Material` / `Image` /
    //     `Sampler` / `Objects` / `External` / `ViewMatrix` / ui 事件 /
    //     `Window` / `Viewer`）⇒ 掩码语义对其透明。
    static constexpr bool is_scene_graph_node = false;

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
    //
    // ⚠️ **所有权：返回**裸指针**且**不增引用计数**（借用语义，与 VSG 一致）⇒ 调用方**不持有**
    //    对象。仅当"另有持有者在更外层保活"（具名 `ref_ptr` / 容器 / 树上的父节点）时才安全。
    //
    // ⚠️ **实测踩过的坑（勿回退）**：`ptr->cast<T>()` 里 `ptr` 若是 `ref_ptr`，`operator->` 先解出
    //    `Object*` ⇒ **调到的是本函数**（裸指针版），而不是 `ref_ptr::cast`（会 `ref()` 的持有版）。
    //    于是 `obj->clone(CopyOp{})->cast<Material>()` 这种**链式**写法：`clone()` 返回的临时
    //    `ref_ptr<Object>` 在**语句末**析构 ⇒ 对象引用计数归零被释放 ⇒ 拿到的裸指针立刻悬垂
    //    （后续读字段 = 读已释放内存，值随堆状态变，**时红时绿**）。正确写法二选一：
    //      const auto owned = obj->clone(CopyOp{});        // ① 具名 ref_ptr 先保活
    //      const auto typed = owned.cast<Material>();      //    再走 ref_ptr::cast（会 ref()）
    //      auto* borrowed = owned->cast<Material>();       // ② 或明确只在 owned 存活期内用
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
    // 类型相同再比较**元数据**（经虚只读 `metadata()`；无容器的一方视为较小）。
    // 返回 -1 / 0 / 1。
    virtual int compare(const Object& rhs) const;

    // --- 序列化（io 阶段 6 回补）--------------------------------------------
    // 对象自述读写：Input/Output 创建/写出对象后回调此虚函数填充/提取内容。
    // 默认空实现（Object 自身无序列化状态）；Data/IoOptions 等在各自 cpp 覆写
    // （头文件仅前向声明 io 类型，core 公共头保持零依赖）。
    virtual void read(Input& input) { (void)input; }
    virtual void write(Output& output) const { (void)output; }

    // --- 附加数据（ObserverHook）与元数据 ------------------------------------
    // 获取或创建附加对象（首次调用创建并持有一份引用）。
    ObserverHook* get_or_create_observer_hook();
    // 获取已有附加对象，未创建时为 nullptr。
    ObserverHook* observer_hook() noexcept { return observer_hook_; }
    const ObserverHook* observer_hook() const noexcept { return observer_hook_; }

    // --- 元数据（extras）只读入口（D93，2026-09-18）---------------------------
    // **对象上是空的；只有 `Asset` 派生类型（= 会被写出到 glTF 的资产对象）覆写它。**
    // 默认返回 nullptr = 本类型不携带 extras。
    //
    // 为什么只有 1 个**虚只读**访问器、且不再有 set_object/object/remove_object 等转发：
    //   ① **显式**（用户拍板"A8 收口"）：元数据操作一律经宿主拿到容器 ——
    //      `asset->metadata()->keys()/entry()/...`、写路径 `asset->get_or_create_metadata()`；
    //   ② **写路径收紧**：通过 `Object*` 只能**读**；要**写**必须拿到 `Asset*`
    //     （写 extras 本来就该知道对象是什么）；
    //   ③ 旧的 `set_object`/`object`/`ref_object`/`remove_object`/`set_value`/`get_value`
    //      转发**全部撤出**（它们既遮蔽容器 API，又让"任何 Object 都能塞元数据"泛滥）；
    //      `object<T>` / `ref_object<T>` 模板更早已删除（MSVC 下不可用 + 零调用点）。
    // 落盘端据 `metadata() != nullptr` 判断"要不要写 extras"。
    virtual const Metadata* metadata() const noexcept { return nullptr; }

protected:
    // 析构函数设为 protected（与 VSG 一致）：禁止栈上声明对象与裸 delete，
    // 生命周期只能经 ref_ptr 引用计数归零后的 _attempt_delete 协商删除，
    // 从编译期封死误用（此前 public 析构导致的 _CrtIsValidHeapPointer 事故根因）。
    virtual ~Object();

    // 引用计数归零后的删除协商钩子（见 unref）：默认直接删除；观察者机制
    // （ObserverHook）可经 signal_connected_object_to_be_deleted 拦截此路径。
    virtual void _attempt_delete() const noexcept;
    // 替换断链钩子（供内部使用）。
    void set_observer_hook(ObserverHook* observer_hook);

private:
    mutable std::atomic<std::size_t> ref_count_{0};
    ObserverHook* observer_hook_{nullptr};
    // 元数据容器**不在本类**（D93）：只有 `Asset` 派生（会被写出到 glTF 的资产对象）
    // 才持有它（`unique_ptr<Metadata>`）⇒ 数据载体（`Value<T>` / `Array<T>` / `Data`）
    // 一个字节都不付。见 `asset.h` 与 `metadata.h`。
};

// 辅助函数：将 Object 裸指针安全向下转型（对齐 VSG 类外 cast，R 由参数自动推导）。
// ⚠️ 与成员版同**借用语义**：返回裸指针、不增引用计数，入参为 nullptr 时返回 nullptr。
//    「持有版」是 `ref_ptr::cast<U>()`——需要把结果存下来时用它（见成员版注释的踩坑说明）。
template<typename T, typename R>
T* cast(R* object) noexcept
{
    return object ? object->template cast<T>() : nullptr;
}

} // namespace asg
