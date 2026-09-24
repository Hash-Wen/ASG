#pragma once

#include <mutex>

#include <asg/core/observer_hook.h>
#include <asg/core/object.h>
#include <asg/core/ref_ptr.h>

namespace asg
{

// ---------------------------------------------------------------------------
// observer_ptr
//
// 弱引用智能指针（参考 vsg::observer_ptr 设计），与 ref_ptr<Object>/ObserverHook
// 协同提供接近 std::weak_ptr 的能力：不持有宿主的强引用，但能感知宿主是否
// 仍存活（场景图父子互指、回调持有等防循环引用的惯用手段）。
//
// 机制：
//   1. 构造/赋值时经 ptr->get_or_create_observer_hook() 取宿主的附加对象并持有一份
//      引用（observer_hook_）；宿主引用计数归零时（object.cpp _attempt_delete）
//      ObserverHook 断链（connected_object_ 置空），valid() 据此变 false。
//   2. 需要安全访问时经 operator asg::ref_ptr<T>() 转出强引用：锁 observer_hook_
//      的互斥锁检查断链状态后再临时 ref，杜绝"检查与使用之间宿主被销毁"。
//
// 注意：模板类在实例化时由调用方生成，不参与 DLL 导出，无需导出宏。
// 类名与 ref_ptr 同为 VSG 生态特殊个例（snake_case），沿用原命名。
// 类内声明了成员函数 ref_ptr() 后，非限定标识符 ref_ptr 会被解析为成员
// 函数名而非类模板，因此本类内所有 ref_ptr 类型一律用 asg:: 限定。
// ---------------------------------------------------------------------------
template<typename T>
class observer_ptr
{
public:
    using element_type = T;

    constexpr observer_ptr() noexcept : ptr_(nullptr) {}

    observer_ptr(const observer_ptr& rhs) noexcept : ptr_(rhs.ptr_), observer_hook_(rhs.observer_hook_) {}

    // 从裸指针观察（R 为实际派生类型，允许向上转型）。
    template<typename R>
    explicit observer_ptr(R* ptr) : ptr_(ptr), observer_hook_(ptr ? ptr->get_or_create_observer_hook() : nullptr)
    {
    }

    template<typename R>
    explicit observer_ptr(const observer_ptr<R>& ptr) noexcept : ptr_(ptr.ptr_), observer_hook_(ptr.observer_hook_)
    {
    }

    // 从强引用观察（ref_ptr 的 or_create 路径与裸指针一致）。
    template<typename R>
    explicit observer_ptr(const asg::ref_ptr<R>& ptr) : ptr_(ptr.get()),
                                                        observer_hook_(ptr ? ptr->get_or_create_observer_hook() : nullptr)
    {
    }

    // --- 修改器 ------------------------------------------------------------
    void reset() noexcept
    {
        ptr_ = nullptr;
        observer_hook_.reset();
    }

    template<typename R>
    observer_ptr& operator=(R* ptr)
    {
        ptr_ = ptr;
        // 注意：PLS ref_ptr::reset 为所有权转移语义（不 ref 新指针），不能直接
        // reset(get_or_create_observer_hook()) 接管宿主的引用；先构造临时 ref_ptr 使
        // 引用计数 +1（独立持有一份），再 move 赋值。
        observer_hook_ = asg::ref_ptr<ObserverHook>{ptr ? ptr->get_or_create_observer_hook() : nullptr};
        return *this;
    }

    observer_ptr& operator=(const observer_ptr& rhs) noexcept
    {
        ptr_ = rhs.ptr_;
        observer_hook_ = rhs.observer_hook_;
        return *this;
    }

    template<typename R>
    observer_ptr& operator=(const observer_ptr<R>& rhs) noexcept
    {
        ptr_ = rhs.ptr_;
        observer_hook_ = rhs.observer_hook_;
        return *this;
    }

    template<typename R>
    observer_ptr& operator=(const asg::ref_ptr<R>& rhs)
    {
        ptr_ = rhs.get();
        observer_hook_ = asg::ref_ptr<ObserverHook>{rhs ? rhs->get_or_create_observer_hook() : nullptr};
        return *this;
    }

    // --- 比较（与 observer_ptr / 裸指针 / ref_ptr 互比）--------------------
    template<typename R>
    bool operator<(const observer_ptr<R>& rhs) const noexcept
    {
        return (rhs.ptr_ < ptr_) || (rhs.ptr_ == ptr_ && rhs.observer_hook_ < observer_hook_);
    }

    template<typename R>
    bool operator==(const observer_ptr<R>& rhs) const noexcept
    {
        return rhs.observer_hook_ == observer_hook_;
    }

    template<typename R>
    bool operator!=(const observer_ptr<R>& rhs) const noexcept
    {
        return rhs.observer_hook_ != observer_hook_;
    }

    template<typename R>
    bool operator<(const R* rhs) const noexcept
    {
        if (rhs < ptr_)
        {
            return true;
        }
        if (ptr_ == nullptr)
        {
            return false;
        }
        return rhs->observer_hook() < observer_hook_.get();
    }

    template<typename R>
    bool operator==(const R* rhs) const noexcept
    {
        if (rhs != ptr_)
        {
            return false;
        }
        if (rhs == nullptr)
        {
            return true;
        }
        return rhs->observer_hook() == observer_hook_.get();
    }

    template<typename R>
    bool operator!=(const R* rhs) const noexcept
    {
        if (rhs != ptr_)
        {
            return true;
        }
        if (rhs == nullptr)
        {
            return false;
        }
        return rhs->observer_hook() != observer_hook_.get();
    }

    template<typename R>
    bool operator<(const asg::ref_ptr<R>& rhs) const noexcept
    {
        if (rhs.get() < ptr_)
        {
            return true;
        }
        if (ptr_ == nullptr)
        {
            return false;
        }
        return rhs->observer_hook() < observer_hook_.get();
    }

    template<typename R>
    bool operator==(const asg::ref_ptr<R>& rhs) const noexcept
    {
        if (rhs.get() != ptr_)
        {
            return false;
        }
        if (rhs == nullptr)
        {
            return true;
        }
        return rhs->observer_hook() == observer_hook_.get();
    }

    template<typename R>
    bool operator!=(const asg::ref_ptr<R>& rhs) const noexcept
    {
        if (rhs.get() != ptr_)
        {
            return true;
        }
        if (rhs == nullptr)
        {
            return false;
        }
        return rhs->observer_hook() != observer_hook_.get();
    }

    // 宿主是否仍存活（bool 谓词；沿用 ref_ptr::valid 生态命名）。
    bool valid() const noexcept { return observer_hook_ != nullptr && observer_hook_->connected_object() != nullptr; }

    explicit operator bool() const noexcept { return valid(); }

    // 转出强引用以便安全访问；宿主已销毁时返回空 ref_ptr。
    asg::ref_ptr<T> ref_ptr() const { return asg::ref_ptr<T>(*this); }

    template<typename R>
    operator asg::ref_ptr<R>() const
    {
        if (!observer_hook_)
        {
            return asg::ref_ptr<R>();
        }
        // 锁互斥后再检查断链状态并转强引用，避免"检查与使用之间宿主被销毁"。
        std::scoped_lock<std::mutex> guard(observer_hook_->mutex());
        if (observer_hook_->connected_object() != nullptr)
        {
            return asg::ref_ptr<R>(ptr_);
        }
        return asg::ref_ptr<R>();
    }

    // 仅当确认对象在裸指针使用期间不会销毁时才用 get()（VSG 生态惯例命名）。
    T* get() const noexcept { return ptr_; }

protected:
    template<typename R>
    friend class observer_ptr;

    T* ptr_;
    asg::ref_ptr<ObserverHook> observer_hook_;
};

} // namespace asg
