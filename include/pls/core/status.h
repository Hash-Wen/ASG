#pragma once

// ---------------------------------------------------------------------------
// Status / StatusCategory —— 错误状态值类型体系（core 域，零外部依赖）
//
// 定位：PLS 的「错误处理基础类型」，与 Object/ref_ptr 侵入式引用计数体系**平行**，
// 按值传递（不继承 Object）。对齐 C++ 业界成熟范式：
//   - StatusCategory（继承点）  ~ std::error_category（C++11 标准库）
//   - Status（值类型）           ~ std::error_code / 简化的 absl::Status
//   - Result<T>（见 result.h）   ~ absl::StatusOr / std::expected（C++23）
//
// 命名：整条链自洽为 Status + StatusCode + StatusCategory（不混搭 std 的 error 前缀，
// 对齐 absl 的 Status 风格）。
//
// 扩展性：Status 持「int code + const StatusCategory*」，核心域用 StatusCode 枚举
// （类型安全 + 18 个静态工厂方法），扩展工程（如未来地球引擎）继承 StatusCategory
// 定义自己的错误域，用任意 int 作为码（如 HTTP 状态码），并可用
// `category.status(code, msg)` 工厂生成 Status。这正是「不用纯 enum class」的深层
// 原因——枚举封闭无法跨工程扩展，error_category 范式专为跨库复用设计。
//
// 约定：
//   - code == 0 恒表示成功（对齐 std::error_code 的 value==0 约定）；
//   - Success 时 category 为 nullptr（无错误域）；
//   - StatusCategory 必须是**静态存储期单例**（Status 只持裸指针，禁止栈上临时
//     category 被持有导致悬垂）；
//   - 状态码序列化为英文（码名/数值，稳定标识），中文内容靠 message 输出，
//     显示与数据层解耦。
// ---------------------------------------------------------------------------

#include <pls/export.h>

#include <string>
#include <utility>

namespace pls
{

// ---------------------------------------------------------------------------
// StatusCode —— 核心域通用错误码（语义对齐 absl::StatusCode / gRPC，裁剪 PLS 不需要
// 的认证/并发事务码，补充领域特化的 NotSupported/FileError/ParseError）。
//
// 枚举底层为 int：值一旦发布即为稳定标识（序列化/跨进程），只增不改不删；
// 扩展工程不要往这里加码（枚举封闭），应继承 StatusCategory 定义自己的域。
// ---------------------------------------------------------------------------
enum class StatusCode : int
{
    Success = 0,       // 成功

    Unknown = 1,       // 未知错误（兜底，无法归类时用）
    Cancelled,         // 操作被取消（用户/上层主动中止）
    InvalidArgument,   // 参数无效或不合法
    NotFound,          // 目标资源不存在（查找失败）
    AlreadyExists,     // 目标资源已存在（重复创建/注册冲突）
    PermissionDenied,  // 权限不足
    ResourceExhausted, // 资源耗尽（内存/显存/句柄/纹理槽位）
    FailedPrecondition,// 前置条件不满足（调用顺序/状态机错误）
    OutOfRange,        // 数值或索引越界
    Unimplemented,     // 功能尚未实现
    Internal,          // 内部错误（不变量被破坏，本不该发生）
    Unavailable,       // 资源暂时不可用（可重试，如网络连接失败/服务忙）
    DeadlineExceeded,  // 超时（超过期限）
    DataLoss,          // 数据损坏/丢失/不完整（下载中断、校验失败）

    NotSupported,      // 格式/操作不支持（read 分发专用：插件不处理该格式）
    FileError,         // 文件 I/O 错误（打开/读/写失败）
    ParseError,        // 解析/反序列化失败（模型/格式/数据损坏）
};

// 前向声明 Status：StatusCategory::status() 的返回类型（按值）需要，但 Status 定义
// 在本类之后（避免头文件内循环依赖），故此处仅前向声明，函数体在 Status 之后 inline。
class Status;

// ---------------------------------------------------------------------------
// StatusCategory —— 状态码域抽象基类（扩展点）
//
// 扩展工程（如地球引擎）继承本类定义自己的错误域（如 GeoStatusCategory，码为 HTTP
// 状态码），并作为静态存储期单例供 Status 引用。核心域见 status_category()。
// ---------------------------------------------------------------------------
class PLS_API StatusCategory
{
public:
    virtual ~StatusCategory() = default;

    // 域名标识（如 "pls"、"geo_engine"），用于 to_string/序列化。
    virtual const char* name() const noexcept = 0;

    // 码 → 可读消息（码名或描述，由实现决定；核心域返回码名如 "FileError"）。
    virtual std::string message(int code) const = 0;

    // 跨域等价判断（默认同码即等价；需跨域等价时由子类覆写，对齐 std::error_category）。
    virtual bool equivalent(int lhs, int rhs) const noexcept { return lhs == rhs; }

    // 按地址比较（category 恒为静态单例，地址即身份）。
    bool operator==(const StatusCategory& rhs) const noexcept { return this == &rhs; }
    bool operator!=(const StatusCategory& rhs) const noexcept { return this != &rhs; }

    // 从本域生成 Status（扩展域便捷工厂，与核心域 Status::xxx() 对称）。
    // 因返回 Status 按值（依赖其完整定义），声明于此、实现于 Status 定义之后。
    Status status(int code, std::string message = {}) const;
};

// 核心域状态码域单例（静态存储期，Status 持其指针）。
PLS_API const StatusCategory& status_category() noexcept;

// ---------------------------------------------------------------------------
// Status —— 错误状态值类型
//
// 默认构造 = Success（无错误域）；失败时持 code + category + 附加消息。可跨函数/
// 跨库按值传递，开销为「int + 指针 + string」（成功路径 string 走 SSO 无堆分配）。
// 提供 18 个静态工厂方法（snake_case）+ OK 常量，语义化构造、避免记枚举名。
// ---------------------------------------------------------------------------
class PLS_API Status
{
public:
    // 成功常量（全大写视觉锚点，等价默认构造；定义见 status.cpp）。
    static const Status OK;

    // 默认构造：Success（无错误域，code=0）。
    Status() noexcept = default;

    // 核心域错误（Success 时 category 为 nullptr，其余为核心域单例）。
    Status(StatusCode code);
    Status(StatusCode code, std::string message);

    // 自定义错误域（扩展工程用，如 Status(geo_category, 404, "not found")）。
    Status(const StatusCategory& category, int code, std::string message = {});

    // --- 静态工厂方法（语义化构造，等价 Status(StatusCode::Xxx, message)）---
    static Status ok(std::string message = {}) { return Status(StatusCode::Success, std::move(message)); }
    static Status unknown(std::string message = {}) { return Status(StatusCode::Unknown, std::move(message)); }
    static Status cancelled(std::string message = {}) { return Status(StatusCode::Cancelled, std::move(message)); }
    static Status invalid_argument(std::string message = {}) { return Status(StatusCode::InvalidArgument, std::move(message)); }
    static Status not_found(std::string message = {}) { return Status(StatusCode::NotFound, std::move(message)); }
    static Status already_exists(std::string message = {}) { return Status(StatusCode::AlreadyExists, std::move(message)); }
    static Status permission_denied(std::string message = {}) { return Status(StatusCode::PermissionDenied, std::move(message)); }
    static Status resource_exhausted(std::string message = {}) { return Status(StatusCode::ResourceExhausted, std::move(message)); }
    static Status failed_precondition(std::string message = {}) { return Status(StatusCode::FailedPrecondition, std::move(message)); }
    static Status out_of_range(std::string message = {}) { return Status(StatusCode::OutOfRange, std::move(message)); }
    static Status unimplemented(std::string message = {}) { return Status(StatusCode::Unimplemented, std::move(message)); }
    static Status internal(std::string message = {}) { return Status(StatusCode::Internal, std::move(message)); }
    static Status unavailable(std::string message = {}) { return Status(StatusCode::Unavailable, std::move(message)); }
    static Status deadline_exceeded(std::string message = {}) { return Status(StatusCode::DeadlineExceeded, std::move(message)); }
    static Status data_loss(std::string message = {}) { return Status(StatusCode::DataLoss, std::move(message)); }
    static Status not_supported(std::string message = {}) { return Status(StatusCode::NotSupported, std::move(message)); }
    static Status file_error(std::string message = {}) { return Status(StatusCode::FileError, std::move(message)); }
    static Status parse_error(std::string message = {}) { return Status(StatusCode::ParseError, std::move(message)); }

    // code == 0 即成功（对齐 std::error_code 约定，与 category 无关）。
    bool is_ok() const noexcept { return code_ == 0; }
    bool is_error() const noexcept { return code_ != 0; }

    int code() const noexcept { return code_; }
    const StatusCategory* category() const noexcept { return category_; }

    // 附加消息（调用方填写的具体原因；可能为空）。
    const std::string& message() const noexcept { return message_; }

    // 完整格式化输出（供日志/诊断）："[域名] 码名: 附加消息"，Success 为 "ok"。
    std::string to_string() const;

    // 同域同码即相等（Success 的 category 恒为 nullptr，默认 Status 间相等）。
    bool operator==(const Status& rhs) const noexcept { return code_ == rhs.code_ && category_ == rhs.category_; }
    bool operator!=(const Status& rhs) const noexcept { return !(*this == rhs); }

private:
    const StatusCategory* category_ = nullptr; // 成功态为 nullptr；失败态指向静态单例
    int code_ = 0;                             // 0 = 成功；否则为域内错误码
    std::string message_;                      // 附加详情（成功态为空）
};

// StatusCategory::status 的 inline 实现（依赖 Status 完整定义，故置于 Status 之后）。
inline Status StatusCategory::status(int code, std::string message) const
{
    return Status(*this, code, std::move(message));
}

} // namespace pls
