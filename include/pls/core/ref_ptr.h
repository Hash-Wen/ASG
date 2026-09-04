#pragma once

#include <cstddef>
#include <type_traits>
#include <utility>

#include <pls/core/object.h>

namespace pls
{

// ---------------------------------------------------------------------------
// ref_ptr
//
// Object 派生类型的侵入式智能指针，参考 vsg::ref_ptr<T> 设计。支持显式
// 所有权转移（move）以及 ref_ptr 类型之间的隐式向上转型。
//
// 注意：模板类在实例化时由调用方生成，不参与 DLL 导出，因此无需导出宏。
// ---------------------------------------------------------------------------
template<typename T>
class ref_ptr
{
public:
    using element_type = T;

    constexpr ref_ptr() noexcept = default;
    constexpr ref_ptr(std::nullptr_t) noexcept {}

    explicit ref_ptr(T* ptr) noexcept : ptr_(ptr)
    {
        if (ptr_)
        {
            ptr_->ref();
        }
    }

    ref_ptr(const ref_ptr& rhs) noexcept : ptr_(rhs.ptr_)
    {
        if (ptr_)
        {
            ptr_->ref();
        }
    }

    template<typename U>
    ref_ptr(const ref_ptr<U>& rhs) noexcept : ptr_(rhs.get())
    {
        if (ptr_)
        {
            ptr_->ref();
        }
    }

    ref_ptr(ref_ptr&& rhs) noexcept : ptr_(rhs.ptr_) { rhs.ptr_ = nullptr; }

    template<typename U>
    ref_ptr(ref_ptr<U>&& rhs) noexcept : ptr_(rhs.release())
    {
    }

    ~ref_ptr()
    {
        if (ptr_)
        {
            ptr_->unref();
        }
    }

    // --- 赋值 --------------------------------------------------------------
    // 语义对齐 VSG（本地基线 .github_codes/VulkanSceneGraph ref_ptr.h）：
    // 「新增持有」一律 ref 新指针后、再 unref 旧指针——先 ref 后 unref 的顺序
    // 防止「旧指针对象持有新指针对象的唯一引用」时先 unref 旧导致新对象被
    // 提前析构（VSG 原注释同述）。注意本类**不提供带参 reset(T*)**：那种
    // "不 ref 直接换手"的语义本质是所有权转移（move），取名 reset 会与
    // std::shared_ptr 语义冲突而误导调用者；转移统一走 move / release()。
    ref_ptr& operator=(T* ptr) noexcept
    {
        if (ptr == ptr_)
        {
            return *this;
        }
        T* old = ptr_;
        ptr_ = ptr;
        if (ptr_)
        {
            ptr_->ref();
        }
        if (old)
        {
            old->unref();
        }
        return *this;
    }

    ref_ptr& operator=(const ref_ptr& rhs) noexcept
    {
        if (rhs.ptr_ == ptr_)
        {
            return *this;
        }
        T* old = ptr_;
        ptr_ = rhs.ptr_;
        if (ptr_)
        {
            ptr_->ref();
        }
        if (old)
        {
            old->unref();
        }
        return *this;
    }

    ref_ptr& operator=(ref_ptr&& rhs) noexcept
    {
        if (this != &rhs)
        {
            if (ptr_)
            {
                ptr_->unref();
            }
            ptr_ = rhs.ptr_;
            rhs.ptr_ = nullptr;
        }
        return *this;
    }

    template<typename U>
    ref_ptr& operator=(const ref_ptr<U>& rhs) noexcept
    {
        if (rhs.get() == ptr_)
        {
            return *this;
        }
        T* old = ptr_;
        ptr_ = rhs.get();
        if (ptr_)
        {
            ptr_->ref();
        }
        if (old)
        {
            old->unref();
        }
        return *this;
    }

    template<typename U>
    ref_ptr& operator=(ref_ptr<U>&& rhs) noexcept
    {
        if (ptr_)
        {
            ptr_->unref();
        }
        ptr_ = rhs.release();
        return *this;
    }

    // --- 修改器 ------------------------------------------------------------
    // 仅无参清空（释放当前持有的引用并置空），语义与 std::shared_ptr::reset()
    // 一致；无带参版本（见上方赋值区注释）。
    void reset() noexcept
    {
        if (ptr_)
        {
            ptr_->unref();
            ptr_ = nullptr;
        }
    }

    T* release() noexcept
    {
        T* tmp = ptr_;
        ptr_ = nullptr;
        return tmp;
    }

    void swap(ref_ptr& rhs) noexcept { std::swap(ptr_, rhs.ptr_); }

    // --- 观察器 ------------------------------------------------------------
    T* get() const noexcept { return ptr_; }

    T& operator*() const noexcept { return *ptr_; }
    T* operator->() const noexcept { return ptr_; }

    explicit operator bool() const noexcept { return ptr_ != nullptr; }

    template<typename U>
    ref_ptr<U> cast() const noexcept
    {
        return ref_ptr<U>(dynamic_cast<U*>(ptr_));
    }

    template<typename U>
    ref_ptr<U> static_pointer_cast() const noexcept
    {
        return ref_ptr<U>(static_cast<U*>(ptr_));
    }

private:
    T* ptr_ = nullptr;
};

template<typename T, typename U>
bool operator==(const ref_ptr<T>& lhs, const ref_ptr<U>& rhs) noexcept
{
    return lhs.get() == rhs.get();
}

template<typename T, typename U>
bool operator!=(const ref_ptr<T>& lhs, const ref_ptr<U>& rhs) noexcept
{
    return lhs.get() != rhs.get();
}

template<typename T, typename U>
bool operator<(const ref_ptr<T>& lhs, const ref_ptr<U>& rhs) noexcept
{
    return lhs.get() < rhs.get();
}

template<typename T>
bool operator==(const ref_ptr<T>& lhs, std::nullptr_t) noexcept
{
    return lhs.get() == nullptr;
}

template<typename T>
bool operator!=(const ref_ptr<T>& lhs, std::nullptr_t) noexcept
{
    return lhs.get() != nullptr;
}

// 辅助函数：将 ref_ptr 持有的 Object 安全向下转型（对齐 VSG 类外 cast，返回裸指针；
// 依赖 ref_ptr 完整定义，故置于 ref_ptr.h 而非 object.h，规避头文件循环依赖）。
template<typename T, typename R>
T* cast(const ref_ptr<R>& object) noexcept
{
    return object ? object->template cast<T>() : nullptr;
}

} // namespace pls
