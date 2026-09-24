// ---------------------------------------------------------------------------
// Status / StatusCategory 实现：核心域状态码域 + Status 构造与格式化输出。
//
// 核心域 status_category() 用函数内 static 单例（静态存储期），Status 只持其指针。
// 码名映射（StatusCode → "FileError" 等）集中在 CoreStatusCategory::message 内，
// 是「状态码序列化为英文」的权威来源。
// ---------------------------------------------------------------------------

#include <asg/core/status.h>

namespace asg
{

namespace
{

// 核心域状态码域：把 StatusCode 映射为可读码名（稳定标识，用于 to_string 与序列化）。
class CoreStatusCategory final : public StatusCategory
{
public:
    const char* name() const noexcept override { return "asg"; }

    std::string message(int code) const override
    {
        switch (static_cast<StatusCode>(code))
        {
        case StatusCode::Success: return "success";
        case StatusCode::Unknown: return "Unknown";
        case StatusCode::Cancelled: return "Cancelled";
        case StatusCode::InvalidArgument: return "InvalidArgument";
        case StatusCode::NotFound: return "NotFound";
        case StatusCode::AlreadyExists: return "AlreadyExists";
        case StatusCode::PermissionDenied: return "PermissionDenied";
        case StatusCode::ResourceExhausted: return "ResourceExhausted";
        case StatusCode::FailedPrecondition: return "FailedPrecondition";
        case StatusCode::OutOfRange: return "OutOfRange";
        case StatusCode::Unimplemented: return "Unimplemented";
        case StatusCode::Internal: return "Internal";
        case StatusCode::Unavailable: return "Unavailable";
        case StatusCode::DeadlineExceeded: return "DeadlineExceeded";
        case StatusCode::DataLoss: return "DataLoss";
        case StatusCode::NotSupported: return "NotSupported";
        case StatusCode::FileError: return "FileError";
        case StatusCode::ParseError: return "ParseError";
        default: return "Unknown"; // 越界/未来新增码的兜底
        }
    }
};

} // namespace

const StatusCategory& status_category() noexcept
{
    static const CoreStatusCategory category;
    return category;
}

// 成功常量（等价默认构造：category=nullptr、code=0）。
const Status Status::OK;

// --- Status 构造 -----------------------------------------------------------

Status::Status(StatusCode code) : Status(code, {}) {}

Status::Status(StatusCode code, std::string message) :
    category_(code == StatusCode::Success ? nullptr : &status_category()),
    code_(static_cast<int>(code)),
    message_(std::move(message))
{}

Status::Status(const StatusCategory& category, int code, std::string message) :
    // code==0 恒为成功（对齐 std::error_code 的 value==0 约定，与 category 无关），
    // 强制归一到 Success（category=nullptr），保证「成功态」表示唯一、== 不因域误判。
    category_(code == 0 ? nullptr : &category),
    code_(code),
    message_(std::move(message))
{}

// --- 格式化输出 -------------------------------------------------------------

std::string Status::to_string() const
{
    // 成功态：无错误域，直接 "ok"。
    if (category_ == nullptr)
    {
        return "ok";
    }

    // 失败态："[域名] 码名: 附加消息"（无附加消息时省略冒号与消息）。
    std::string result = "[";
    result += category_->name();
    result += "] ";
    result += category_->message(code_);
    if (!message_.empty())
    {
        result += ": ";
        result += message_;
    }
    return result;
}

} // namespace asg
