#pragma once

// ---------------------------------------------------------------------------
// Result<T> —— 结果值类型（core 域，header-only 模板，零外部依赖）
//
// 对齐 absl::StatusOr<T> / std::expected<T, E>（E 固定为 Status）。要么持成功值 T，
// 要么持错误 Status。**以 status_.is_ok() 作为唯一状态源**（无独立 has_value_，避免
// 「状态说成功但有无值标记说失败」的双源错位）。
//
// 语义约定：
//   - 成功：value_ 有效，status_ 为 Success；
//   - 失败：value_ 为默认构造值（不可访问），status_ 携带错误；
//   - value() / operator* / operator-> 仅在 is_ok() 时调用，失败态调用为误用
//     （debug 构建以 assert 拦截）。
//
// T 约束：需可默认构造（失败态 value_ 以 {} 构造）。PLS 常用 T 为 ref_ptr<T>、
// 基础类型、std::string 等，均满足；不可默认构造的 T 暂不支持（未来可升级为
// optional/union 存储）。
// ---------------------------------------------------------------------------

#include <pls/core/status.h>

#include <cassert>
#include <string>
#include <type_traits>
#include <utility>

namespace pls
{

template<typename T>
class Result
{
    static_assert(std::is_default_constructible_v<T>, "Result<T> 的 T 需可默认构造");

public:
    using value_type = T;

    // --- 静态工厂（对称性增强，等价于对应构造） ---
    static Result ok(const T& value) { return Result(value); }
    static Result ok(T&& value) { return Result(std::move(value)); }
    static Result error(const Status& status) { return Result(status); }
    static Result error(StatusCode code, std::string message = {}) { return Result(code, std::move(message)); }

    // --- 成功构造（非 explicit：允许 return value 隐式转换） ---
    Result(const T& value) : value_(value), status_() {}
    Result(T&& value) : value_(std::move(value)), status_() {}

    // --- 失败构造（非 explicit：允许 return Status(...) 隐式转换） ---
    Result(const Status& status) : value_(), status_(status) {}
    Result(Status&& status) : value_(), status_(std::move(status)) {}
    Result(StatusCode code) : value_(), status_(code) {}
    Result(StatusCode code, std::string message) : value_(), status_(code, std::move(message)) {}

    // --- 状态查询（唯一状态源：status_.is_ok()） ---
    bool is_ok() const noexcept { return status_.is_ok(); }
    bool is_error() const noexcept { return status_.is_error(); }

    // --- 取值（仅在 is_ok() 时调用） ---
    T& value() noexcept
    {
        assert(is_ok());
        return value_;
    }
    const T& value() const noexcept
    {
        assert(is_ok());
        return value_;
    }

    // 有值返回值，否则返回默认值（拷贝语义：ref_ptr 为引用计数 +1）。
    T value_or(T default_value) const { return is_ok() ? value_ : std::move(default_value); }

    // 解引用/成员访问（仅在 is_ok() 时调用）。
    T& operator*() noexcept
    {
        assert(is_ok());
        return value_;
    }
    const T& operator*() const noexcept
    {
        assert(is_ok());
        return value_;
    }
    T* operator->() noexcept
    {
        assert(is_ok());
        return &value_;
    }
    const T* operator->() const noexcept
    {
        assert(is_ok());
        return &value_;
    }

    // --- 错误状态 ---
    const Status& status() const noexcept { return status_; }

private:
    T value_{};     // 成功态有效；失败态为默认构造值（不可访问）
    Status status_; // 唯一状态源
};

// ---------------------------------------------------------------------------
// Result<void> 特化：不持值，仅表示成功/失败（失败可附带错误）。
// ---------------------------------------------------------------------------
template<>
class Result<void>
{
public:
    Result() = default; // 成功

    // --- 静态工厂（对称性增强） ---
    static Result<void> ok() { return Result<void>(); }
    static Result<void> error(const Status& status) { return Result<void>(status); }
    static Result<void> error(StatusCode code, std::string message = {}) { return Result<void>(code, std::move(message)); }

    Result(const Status& status) : status_(status) {}
    Result(Status&& status) : status_(std::move(status)) {}
    Result(StatusCode code) : status_(code) {}
    Result(StatusCode code, std::string message) : status_(code, std::move(message)) {}

    bool is_ok() const noexcept { return status_.is_ok(); }
    bool is_error() const noexcept { return status_.is_error(); }

    const Status& status() const noexcept { return status_; }

private:
    Status status_;
};

} // namespace pls
