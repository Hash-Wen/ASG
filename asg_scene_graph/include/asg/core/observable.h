#pragma once

// ---------------------------------------------------------------------------
// ObservableObject —— "可被观察的对象"基类（D93"挂载点下移"的第二例，第一例是 `Asset`）。
//
// 把 `ObserverHook` 从 `Object` 移到本类：只有**需要被 `observer_ptr` 观察**的类型
// （当前仅 `Window`）继承它 ⇒ 其余 ~40 个 `Object` 派生类型**不付**那 8B 指针，
// 且 `observer_ptr<非 ObservableObject>` 会在**编译期**失败（能力变成类型契约）。
//
// 为什么不用 CRTP mixin（`Observable<Derived>`）：mixin 不在 `Object` 链上，覆写
// `_attempt_delete()`（删除协商）要在 `Inherit` 里加 `if constexpr` 转调；中间基类
// 是普通 `override`、与 `Asset` 完全对称。代价：失去"精确到单个类型"（只能整族），
// 现阶段为零（只有 `Window` 需要）。
//
// ⚠️ **拷贝构造绝不复制 `observer_hook_`**（否则 clone 后双 unref、双释放）。
// ---------------------------------------------------------------------------

#include <asg/core/copy_op.h>
#include <asg/core/inherit.h>
#include <asg/core/object.h>
#include <asg/export.h>

namespace asg
{

class ObserverHook;

class ASG_API ObservableObject : public Inherit<Object, ObservableObject>
{
public:
    ObservableObject() = default;

    // 拷贝构造：登记克隆映射（走 `Object` 的 CopyOp 构造），但 **`observer_hook_` 置空**。
    ObservableObject(const ObservableObject& rhs, const CopyOp& copyop = {});

    ref_ptr<Object> clone(const CopyOp& copyop) const override;
    const char* class_name() const noexcept override;

    // --- 观察者钩子（从 `Object` 原样搬来，逻辑不变）--------------------------
    // 获取或创建附加对象（首次调用创建并持有一份引用）。
    ObserverHook* get_or_create_observer_hook();
    // 获取已有附加对象，未创建时为 nullptr。
    ObserverHook* observer_hook() noexcept { return observer_hook_; }
    const ObserverHook* observer_hook() const noexcept { return observer_hook_; }

protected:
    // 释放宿主对钩子的持有引用；若引用计数随之归零，ObserverHook 自删。
    ~ObservableObject() override;

    // 引用计数归零后的删除协商：先让观察者断链，再交给 `Object::_attempt_delete()`。
    // ⚠️ 断链必须发生在 `delete this` **之前**（不能交给 `~ObservableObject` 兜）。
    void _attempt_delete() const noexcept override;

private:
    ObserverHook* observer_hook_{nullptr};
};

} // namespace asg
