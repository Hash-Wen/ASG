#include <pls/core/auxiliary.h>

namespace pls
{

Auxiliary::Auxiliary(Object* object) : connected_object_(object) {}

Auxiliary::~Auxiliary() = default;

void Auxiliary::ref() const
{
    ++ref_count_;
}

void Auxiliary::unref() const
{
    if (ref_count_.fetch_sub(1, std::memory_order_acq_rel) == 1)
    {
        delete this;
    }
}

void Auxiliary::unref_nodelete() const noexcept
{
    --ref_count_;
}

int Auxiliary::compare(const Auxiliary& rhs) const
{
    // 逐项比较：key 字典序优先，key 相同退化为指向对象的指针值比较。
    auto lhs_itr = user_objects_.begin();
    auto rhs_itr = rhs.user_objects_.begin();
    for (; lhs_itr != user_objects_.end() && rhs_itr != rhs.user_objects_.end(); ++lhs_itr, ++rhs_itr)
    {
        if (lhs_itr->first != rhs_itr->first)
        {
            return lhs_itr->first < rhs_itr->first ? -1 : 1;
        }
        const auto* lhs_ptr = lhs_itr->second.get();
        const auto* rhs_ptr = rhs_itr->second.get();
        if (lhs_ptr != rhs_ptr)
        {
            return lhs_ptr < rhs_ptr ? -1 : 1;
        }
    }
    // 前缀相同：项数少者在前。
    if (lhs_itr == user_objects_.end() && rhs_itr == rhs.user_objects_.end())
    {
        return 0;
    }
    return lhs_itr == user_objects_.end() ? -1 : 1;
}

void Auxiliary::set_object(const std::string& key, const ref_ptr<Object>& object)
{
    std::scoped_lock<std::mutex> guard(mutex_);
    user_objects_[key] = object;
}

Object* Auxiliary::object(const std::string& key)
{
    return const_cast<Object*>(static_cast<const Auxiliary*>(this)->object(key));
}

const Object* Auxiliary::object(const std::string& key) const
{
    std::scoped_lock<std::mutex> guard(mutex_);
    auto itr = user_objects_.find(key);
    return itr == user_objects_.end() ? nullptr : itr->second.get();
}

ref_ptr<Object> Auxiliary::ref_object(const std::string& key)
{
    return ref_ptr<Object>{object(key)};
}

ref_ptr<const Object> Auxiliary::ref_object(const std::string& key) const
{
    return ref_ptr<const Object>{object(key)};
}

void Auxiliary::remove_object(const std::string& key)
{
    std::scoped_lock<std::mutex> guard(mutex_);
    user_objects_.erase(key);
}

void Auxiliary::clear() noexcept
{
    std::scoped_lock<std::mutex> guard(mutex_);
    user_objects_.clear();
}

bool Auxiliary::signal_connected_object_to_be_deleted()
{
    // 协商：宿主引用计数已归零（无其他持有着）时允许删除并断链；
    // 若竞态下被重新拉起（> 0）则放弃删除保安全（与 VSG 原版一致）。
    std::scoped_lock<std::mutex> guard(mutex_);
    if (connected_object_ != nullptr && connected_object_->reference_count() > 0)
    {
        return false;
    }
    connected_object_ = nullptr;
    return true;
}

void Auxiliary::reset_connected_object()
{
    std::scoped_lock<std::mutex> guard(mutex_);
    connected_object_ = nullptr;
}

} // namespace pls
