#include <asg/core/observer_hook.h>

namespace asg
{

ObserverHook::ObserverHook(Object* object) : connected_object_(object) {}

ObserverHook::~ObserverHook() = default;

void ObserverHook::ref() const
{
    ++ref_count_;
}

void ObserverHook::unref() const
{
    if (ref_count_.fetch_sub(1, std::memory_order_acq_rel) == 1)
    {
        delete this;
    }
}

void ObserverHook::unref_nodelete() const noexcept
{
    --ref_count_;
}

bool ObserverHook::signal_connected_object_to_be_deleted()
{
    // 协商：宿主引用计数已归零（无其他持有着）时允许删除并断链；
    // 若竞态下被重新拉起（> 0）则放弃删除保安全（与 VSG 原版一致）。
    // ⚠️ 本逻辑与 VSG 一致且有既存测试（observer_ptr_test 竞态用例）—— M1~M5 全程不得改动。
    std::scoped_lock<std::mutex> guard(mutex_);
    if (connected_object_ != nullptr && connected_object_->reference_count() > 0)
    {
        return false;
    }
    connected_object_ = nullptr;
    return true;
}

void ObserverHook::reset_connected_object()
{
    std::scoped_lock<std::mutex> guard(mutex_);
    connected_object_ = nullptr;
}

} // namespace asg
