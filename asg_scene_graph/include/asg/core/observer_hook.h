#pragma once

#include <atomic>
#include <cstddef>
#include <mutex>

#include <asg/core/object.h>
#include <asg/export.h>

namespace asg
{

class ObservableObject; // friend 声明用：观察者能力已从 Object 下移到 ObservableObject

// ---------------------------------------------------------------------------
// ObserverHook（原名 `Auxiliary`；2026-09-18，M3 改名）
//
// 宿主 Object 的**观察者断链钩子** —— 参考 vsg::Auxiliary 的职责 ②。
//
// 职责（**只剩这一件**）：
//   宿主引用计数归零时（见 `object.cpp` 的 `_attempt_delete`）先经
//   `signal_connected_object_to_be_deleted()` 协商：观察者（`observer_ptr` 依赖此
//   机制获知宿主销毁）据此清理失效引用。
//
// 为什么改名（`decisions.md` D92 / `planning/auxiliary_split.md` §2）：
//   原 `Auxiliary` 一个名字混指两件事（元数据容器 + 断链钩子）。元数据容器已拆出到
//   `Metadata`（`core/metadata.h`）—— 因为元数据要**落盘**（glTF `extras`）、断链钩子
//   **不可落盘**，两职责的"是否可序列化"需求相反 ⇒ 名字也必须分开。
//   ⚠️ 因此本类与 VSG 的 `vsg::Auxiliary` **不再同构**：VSG 那一个类型同时兼任元数据
//      容器（`userObjects`，且被 `Object::read/write` 序列化）；asg 侧的对应物是
//      `Metadata`（容器）+ `ObserverHook`（钩子）**两个**类型（见 `core_different.md` 族 2）。
//
// 自身使用独立的侵入式引用计数（ref/unref），由宿主 Object 持有初始引用；
// 与 Object 同样允许 `delete this`（引用计数归零时）。
//
// ⚠️ 宿主**仅在首次需要观察者时**才创建本对象（惰性，见 `Object::get_or_create_observer_hook`）；
//    断链协商的**竞态逻辑不得改动** —— 与 VSG 一致且有既存测试（`observer_ptr_test`）。
// ---------------------------------------------------------------------------
class ASG_API ObserverHook
{
public:
    // 观察者协商互斥锁（`observer_ptr::operator ref_ptr` 锁它完成"转强引用"，
    // 避免"检查与断开之间宿主被销毁"）。
    std::mutex& mutex() const { return mutex_; }

    // 关联的宿主对象。宿主销毁协商通过后置为 nullptr（观察者可凭此失效）。
    Object* connected_object() { return connected_object_; }
    const Object* connected_object() const { return connected_object_; }

    // 对象占用字节数（内存统计用）。
    virtual std::size_t size_of() const { return sizeof(ObserverHook); }

    // --- 侵入式引用计数（同 Object 风格：relaxed 递增 / acq_rel 递减）---
    void ref() const;
    void unref() const;
    void unref_nodelete() const noexcept;
    std::size_t reference_count() const noexcept { return ref_count_.load(std::memory_order_relaxed); }

protected:
    // 仅允许宿主 Object 创建（friend class Object）。
    explicit ObserverHook(Object* object);
    virtual ~ObserverHook();

    // 宿主引用计数归零时由 Object::_attempt_delete 调用：若竞态下宿主引用
    // 被重新拉起（reference_count() > 0）则返回 false 放弃删除，否则断开
    // 宿主关联并返回 true 允许删除。
    bool signal_connected_object_to_be_deleted();
    // 断开宿主关联（供观察者清除失效引用）。
    void reset_connected_object();

    friend class ObservableObject;

private:
    mutable std::atomic<std::size_t> ref_count_{0};
    mutable std::mutex mutex_;
    Object* connected_object_;
    // 注：原 `user_objects_` 元数据容器已于 D92/M3 迁出到 `Metadata`（本类不再持有）。
};

} // namespace asg
