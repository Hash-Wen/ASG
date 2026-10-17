#pragma once

#include <cstddef>
#include <utility>

#include <asg/core/object.h>

namespace asg
{

// 引用计数接口约束（C++20 concept，duck-typing）：
// ref_ptr 的侵入式引用计数要求 T 提供 ref()/unref()。注意 T **不必**继承
// Object——ObserverHook 即独立实现该接口的非 Object 类型（observer_ptr 持
// ref_ptr<ObserverHook>，见 observer_hook.h「独立侵入式引用计数」）。
//
// 该概念不挂在类/成员声明上（requires-clause 会在「转换/候选探测」阶段对
// 不完整 T 求值而失败，破坏 ref_ptr<IncompleteT> 成员声明模式，如
// external.h 的 ref_ptr<IoOptions> / io_options.h 的 ref_ptr<ReaderWriter>）；
// 改为在需要 T 完整的操作（构造/赋值/析构/reset 的函数体）static_assert，
// 于实例化处（T 已完整）给出清晰诊断。
template<typename T>
concept ReferenceCounted = requires(T& t)
{
    t.ref();
    t.unref();
};

// ---------------------------------------------------------------------------
// ref_ptr
//
// 侵入式引用计数智能指针，参考 vsg::ref_ptr<T> 设计。支持显式所有权转移
// （move）以及 ref_ptr 类型之间的隐式向上转型。T 须满足 ReferenceCounted
// （通常为 Object 派生，或独立实现 ref()/unref() 的类型如 ObserverHook）。
//
// 注意：模板类在实例化时由调用方生成，不参与 DLL 导出，因此无需导出宏。
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// `ref_ptr` 类型判别（供**重载约束**用，D93）。
//
// 用途：`Metadata` 同时提供 `add_entry(key, const ref_ptr<Data>&)` 与裸值便利模板
// `add_entry<T>(key, const T&)`。若不加约束，传 `ref_ptr<Value<int>>` 时**模板会以
// `T = ref_ptr<Value<int>>` 精确匹配**、盖过需要派生→基类转换的非模板重载 ⇒ 模板体
// 内又构造 `ref_ptr<Value<ref_ptr<...>>>` 调回自己 ⇒ **无限实例化**（实测报
// C1202「递归类型或函数依赖项上下文太复杂」，不是运行期死循环而是编译期爆栈）。
// 故裸值模板一律约束 `!is_ref_ptr_v<T>`。
// ---------------------------------------------------------------------------
template<typename T>
struct is_ref_ptr : std::false_type
{
};
template<typename T>
struct is_ref_ptr<ref_ptr<T>> : std::true_type
{
};
template<typename T>
inline constexpr bool is_ref_ptr_v = is_ref_ptr<T>::value;

template<typename T>
class ref_ptr
{
public:
    using element_type = T;

    constexpr ref_ptr() noexcept = default;
    constexpr ref_ptr(std::nullptr_t) noexcept {}

    explicit ref_ptr(T* ptr) noexcept : ptr_(ptr)
    {
        static_assert(ReferenceCounted<T>,
                      "ref_ptr<T> requires T to provide ref()/unref() "
                      "(intrusive reference counting, e.g. an Object-derived type)");
        if (ptr_)
        {
            ptr_->ref();
        }
    }

    ref_ptr(const ref_ptr& rhs) noexcept : ptr_(rhs.ptr_)
    {
        static_assert(ReferenceCounted<T>, "ref_ptr<T> requires T : ref()/unref()");
        if (ptr_)
        {
            ptr_->ref();
        }
    }

    template<typename U>
    ref_ptr(const ref_ptr<U>& rhs) noexcept : ptr_(rhs.get())
    {
        static_assert(ReferenceCounted<T>, "ref_ptr<T> requires T : ref()/unref()");
        if (ptr_)
        {
            ptr_->ref();
        }
    }

    // 纯指针搬移（不触碰对象），不要求完整类型。
    ref_ptr(ref_ptr&& rhs) noexcept : ptr_(rhs.ptr_) { rhs.ptr_ = nullptr; }

    template<typename U>
    ref_ptr(ref_ptr<U>&& rhs) noexcept : ptr_(rhs.release())
    {
    }

    ~ref_ptr()
    {
        static_assert(ReferenceCounted<T>,
                      "ref_ptr<T> requires T to provide ref()/unref() "
                      "(intrusive reference counting, e.g. an Object-derived type)");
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
        static_assert(ReferenceCounted<T>, "ref_ptr<T> requires T : ref()/unref()");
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
        static_assert(ReferenceCounted<T>, "ref_ptr<T> requires T : ref()/unref()");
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
        static_assert(ReferenceCounted<T>, "ref_ptr<T> requires T : ref()/unref()");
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
        static_assert(ReferenceCounted<T>, "ref_ptr<T> requires T : ref()/unref()");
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
        static_assert(ReferenceCounted<T>, "ref_ptr<T> requires T : ref()/unref()");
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
        static_assert(ReferenceCounted<T>, "ref_ptr<T> requires T : ref()/unref()");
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

} // namespace asg
