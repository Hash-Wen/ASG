#pragma once

// ---------------------------------------------------------------------------
// Result<T> —— 结果值类型（core 域，header-only 模板，零外部依赖）
//
// 对齐 absl::StatusOr<T> / std::expected<T, E>（E 固定为 Status）。要么持成功值 T，
// 要么持错误 Status。**以 value_（std::optional<T>）作为唯一状态源**——有值即成功、
// 无值即失败，`status_` 仅在失败态携带错误（成功态为默认 Success）。
//
// 与「status_.is_ok() 作状态源」相比的优势：
//   - `Status::OK` 误传（`return Status::OK`）不会造成「假成功」——optional 无值，
//     is_ok() 恒为 false；配合失败构造的 assert(!status.is_ok())，debug 下直接拦截；
//   - T 不再需要默认构造（optional 支持不可默认构造 / move-only 类型）。
//
// 语义约定：
//   - 成功：value_ 有值，is_ok()==true；value()/operator*/operator-> 可取用；
//   - 失败：value_ 无值（nullopt），status_ 携带错误；取值（value() 等）为误用
//     （debug 构建以 assert 拦截）。
// ---------------------------------------------------------------------------

#include <pls/core/status.h>

#include <cassert>
#include <optional>
#include <string>
#include <utility>

namespace pls
{

template<typename T>
class Result
{
public:
    using value_type = T;

    // --- 静态工厂（对称性增强，等价于对应构造） ---
    static Result ok(const T& value) { return Result(value); }
    static Result ok(T&& value) { return Result(std::move(value)); }
    static Result error(const Status& status) { return Result(status); }
    static Result error(StatusCode code, std::string message = {}) { return Result(code, std::move(message)); }

    // --- 成功构造（非 explicit：允许 return value 隐式转换） ---
    Result(const T& value) : value_(value) {}
    Result(T&& value) : value_(std::move(value)) {}

    // --- 失败构造（非 explicit：允许 return Status(...) 隐式转换） ---
    // value_ 置 nullopt（无值），assert 兜底防「成功态 Status 误传」造成假成功。
    Result(const Status& status) : value_(std::nullopt), status_(status) { assert(!status.is_ok()); }
    Result(Status&& status) : value_(std::nullopt), status_(std::move(status)) { assert(!status_.is_ok()); }
    Result(StatusCode code) : value_(std::nullopt), status_(code) { assert(code != StatusCode::Success); }
    Result(StatusCode code, std::string message) : value_(std::nullopt), status_(code, std::move(message))
    {
        assert(code != StatusCode::Success);
    }

    // --- 状态查询（唯一状态源：value_.has_value()） ---
    bool is_ok() const noexcept { return value_.has_value(); }
    bool is_error() const noexcept { return !value_.has_value(); }

    // --- 取值（仅在 is_ok() 时调用） ---
    T& value() noexcept
    {
        assert(value_);
        return *value_;
    }
    const T& value() const noexcept
    {
        assert(value_);
        return *value_;
    }

    // 有值返回值，否则返回默认值（拷贝语义：ref_ptr 为引用计数 +1）。
    T value_or(T default_value) const { return value_.value_or(std::move(default_value)); }

    // 解引用/成员访问（仅在 is_ok() 时调用）。
    T& operator*() noexcept
    {
        assert(value_);
        return *value_;
    }
    const T& operator*() const noexcept
    {
        assert(value_);
        return *value_;
    }
    T* operator->() noexcept
    {
        assert(value_);
        return &*value_;
    }
    const T* operator->() const noexcept
    {
        assert(value_);
        return &*value_;
    }

    // --- 错误状态 ---
    const Status& status() const noexcept { return status_; }

private:
    std::optional<T> value_; // 唯一状态源：有值=成功，无值=失败
    Status status_;          // 失败态的错误信息（成功态为默认 Success，无意义）
};

// ---------------------------------------------------------------------------
// Result<void> 特化：不持值，仅表示成功/失败（失败可附带错误）。
// 无值可看，故仍以 status_.is_ok() 判断，失败构造 assert 兜底防成功态误传。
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

    Result(const Status& status) : status_(status) { assert(!status.is_ok()); }
    Result(Status&& status) : status_(std::move(status)) { assert(!status_.is_ok()); }
    Result(StatusCode code) : status_(code) { assert(code != StatusCode::Success); }
    Result(StatusCode code, std::string message) : status_(code, std::move(message))
    {
        assert(code != StatusCode::Success);
    }

    bool is_ok() const noexcept { return status_.is_ok(); }
    bool is_error() const noexcept { return status_.is_error(); }

    const Status& status() const noexcept { return status_; }

private:
    Status status_;
};

} // namespace pls
