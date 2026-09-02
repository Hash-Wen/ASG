#pragma once

// ---------------------------------------------------------------------------
// Status / ErrorCategory —— 错误状态值类型体系（core 域，零外部依赖）
//
// 定位：PLS 的「错误处理基础类型」，与 Object/ref_ptr 侵入式引用计数体系**平行**，
// 按值传递（不继承 Object）。对齐 C++ 业界成熟范式：
//   - ErrorCategory（继承点）  ~ std::error_category（C++11 标准库）
//   - Status（值类型）          ~ std::error_code / 简化的 absl::Status
//   - Result<T>（见 result.h）  ~ absl::StatusOr / std::expected（C++23）
//
// 扩展性：Status 持「int code + const ErrorCategory*」，核心域用 StatusCode 枚举
// （类型安全），扩展工程（如未来地球引擎）继承 ErrorCategory 定义自己的错误域，
// 用任意 int 作为码（如 HTTP 状态码）。这正是「不用纯 enum class」的深层原因——
// 枚举封闭无法跨工程扩展，error_category 范式专为跨库复用设计。
//
// 约定：
//   - code == 0 恒表示成功（对齐 std::error_code 的 value==0 约定）；
//   - Success 时 category 为 nullptr（无错误域）；
//   - ErrorCategory 必须是**静态存储期单例**（Status 只持裸指针，禁止栈上临时
//     category 被持有导致悬垂）；
//   - 状态码序列化为英文（码名/数值，稳定标识），中文内容靠 message 输出，
//     显示与数据层解耦。
// ---------------------------------------------------------------------------

#include <pls/export.h>

#include <string>

namespace pls
{

// ---------------------------------------------------------------------------
// StatusCode —— 核心域通用错误码（语义对齐 absl::StatusCode / gRPC，裁剪 PLS 不需要
// 的认证/并发事务码，补充领域特化的 NotSupported/FileError/ParseError）。
//
// 枚举底层为 int：值一旦发布即为稳定标识（序列化/跨进程），只增不改不删；
// 扩展工程不要往这里加码（枚举封闭），应继承 ErrorCategory 定义自己的域。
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

// ---------------------------------------------------------------------------
// ErrorCategory —— 错误域抽象基类（扩展点）
//
// 扩展工程（如地球引擎）继承本类定义自己的错误域（如 GeoErrorCategory，码为 HTTP
// 状态码），并作为静态存储期单例供 Status 引用。核心域见 error_category()。
// ---------------------------------------------------------------------------
class PLS_API ErrorCategory
{
public:
    virtual ~ErrorCategory() = default;

    // 域名标识（如 "pls"、"geo_engine"），用于 to_string/序列化。
    [[nodiscard]] virtual const char* name() const noexcept = 0;

    // 码 → 可读消息（码名或描述，由实现决定；核心域返回码名如 "FileError"）。
    virtual std::string message(int code) const = 0;

    // 跨域等价判断（默认同码即等价；需跨域等价时由子类覆写，对齐 std::error_category）。
    virtual bool equivalent(int lhs, int rhs) const noexcept { return lhs == rhs; }

    // 按地址比较（category 恒为静态单例，地址即身份）。
    bool operator==(const ErrorCategory& rhs) const noexcept { return this == &rhs; }
    bool operator!=(const ErrorCategory& rhs) const noexcept { return this != &rhs; }
};

// 核心域错误域单例（静态存储期，Status 持其指针）。
PLS_API const ErrorCategory& error_category() noexcept;

// ---------------------------------------------------------------------------
// Status —— 错误状态值类型
//
// 默认构造 = Success（无错误）；失败时持 code + category + 附加消息。可跨函数/
// 跨库按值传递，开销为「int + 指针 + string」（成功路径 string 走 SSO 无堆分配）。
// ---------------------------------------------------------------------------
class PLS_API Status
{
public:
    // 默认构造：Success（无错误域，code=0）。
    Status() noexcept = default;

    // 核心域错误（Success 时 category 为 nullptr，其余为核心域单例）。
    Status(StatusCode code);
    Status(StatusCode code, std::string message);

    // 自定义错误域（扩展工程用，如 Status(geo_category, 404, "not found")）。
    Status(const ErrorCategory& category, int code, std::string message = {});

    // code == 0 即成功（对齐 std::error_code 约定，与 category 无关）。
    bool is_ok() const noexcept { return code_ == 0; }
    bool is_error() const noexcept { return code_ != 0; }

    int code() const noexcept { return code_; }
    const ErrorCategory* category() const noexcept { return category_; }

    // 附加消息（调用方填写的具体原因；可能为空）。
    const std::string& message() const noexcept { return message_; }

    // 完整格式化输出（供日志/诊断）："[域名] 码名: 附加消息"，Success 为 "ok"。
    std::string to_string() const;

    // 同域同码即相等（Success 的 category 恒为 nullptr，默认 Status 间相等）。
    bool operator==(const Status& rhs) const noexcept { return code_ == rhs.code_ && category_ == rhs.category_; }
    bool operator!=(const Status& rhs) const noexcept { return !(*this == rhs); }

private:
    const ErrorCategory* category_ = nullptr; // 成功态为 nullptr；失败态指向静态单例
    int code_ = 0;                            // 0 = 成功；否则为域内错误码
    std::string message_;                     // 附加详情（成功态为空）
};

} // namespace pls
