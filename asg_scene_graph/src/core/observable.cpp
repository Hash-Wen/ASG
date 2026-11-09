#include <asg/core/observable.h>

#include <asg/core/observer_hook.h>
#include <asg/core/ref_ptr.h>

namespace asg
{

ObservableObject::ObservableObject(const ObservableObject& rhs, const CopyOp& copyop)
    : Inherit<Object, ObservableObject>(rhs, copyop),
      // ⚠️ **绝不复制 hook_**：复制裸指针会导致 clone 出的对象与源共享同一 ObserverHook，
      // 双方析构各 unref 一次 ⇒ 双释放。与 `Asset` 的 Metadata 拷贝是同一类教训。
      observer_hook_{nullptr}
{
}

ObservableObject::~ObservableObject()
{
    if (observer_hook_)
    {
        observer_hook_->unref();
    }
}

ref_ptr<Object> ObservableObject::clone(const CopyOp& copyop) const
{
    return ObservableObject::create(*this, copyop);
}

const char* ObservableObject::class_name() const noexcept
{
    return "asg::ObservableObject";
}

void ObservableObject::_attempt_delete() const noexcept
{
    // 协商：观察者若在竞态下重新拉起宿主引用，则放弃删除（逻辑与改造前逐行一致）。
    if (observer_hook_ == nullptr || observer_hook_->signal_connected_object_to_be_deleted())
    {
        Object::_attempt_delete();
    }
}

ObserverHook* ObservableObject::get_or_create_observer_hook()
{
    // 裸 new 属于侵入式引用计数的受控构造点（紧跟 ref() 由宿主持有）。
    if (observer_hook_ == nullptr)
    {
        observer_hook_ = new ObserverHook(this);
        observer_hook_->ref();
    }
    return observer_hook_;
}

} // namespace asg
