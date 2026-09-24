#include <asg/io/logger.h>

#include <cstdio>

namespace asg
{

namespace
{

// 以「前缀 + 消息 + 换行」写文件流，并立即 flush。
//
// 走 fprintf 而非 std::cout/std::cerr：std::cout 是静态对象，其初始化发生在
// main 之前；Logger 单例同样可能被静态初始化期的代码使用（如将来的类型注册），
// 依赖 iostream 会引入静态初始化顺序风险。FILE* 无此问题。
//
// 用 "%.*s" 配合显式长度输出 std::string_view：string_view 不保证以 '\0'
// 结尾，不能直接交给 "%s"。
//
// 写后立即 fflush：stdout/stderr 重定向到文件/管道时为块缓冲（非行缓冲），
// 若进程崩溃或被强杀（排障定位多后端问题时常见），未 flush 的日志会整体丢失。
// 排障日志量小（每帧几次），每次 flush 的开销可忽略；换取「日志即时可见、不丢失」。
void write_line(std::FILE* stream, const std::string& prefix, const std::string_view& message)
{
    std::fprintf(stream, "%s%.*s\n", prefix.c_str(), static_cast<int>(message.length()), message.data());
    std::fflush(stream);
}

} // namespace

// ---------------------------------------------------------------------------
// Logger
// ---------------------------------------------------------------------------

Logger::Logger() = default;

Logger::Logger(const Logger& rhs) :
    Inherit(rhs),
    level(rhs.level)
{
    // mutex_ 不可拷贝（std::mutex 既不可拷贝也不可移动），故不复制。
}

ref_ptr<Logger>& Logger::instance()
{
    // 函数内静态（Meyer's singleton）：首次调用时构造，规避跨编译单元的静态
    // 初始化顺序问题；C++11 起其初始化本身即线程安全。
    static ref_ptr<Logger> s_logger = StdLogger::create();
    return s_logger;
}

const char* Logger::class_name() const noexcept
{
    return "asg::Logger";
}

Logger::~Logger() = default;

// ---------------------------------------------------------------------------
// StdLogger
// ---------------------------------------------------------------------------

StdLogger::StdLogger() = default;

StdLogger::~StdLogger() = default;

void StdLogger::flush()
{
    std::fflush(stdout);
    std::fflush(stderr);
}

void StdLogger::debug_implementation(const std::string_view& message)
{
    write_line(stdout, debug_prefix, message);
}

void StdLogger::info_implementation(const std::string_view& message)
{
    write_line(stdout, info_prefix, message);
}

void StdLogger::warn_implementation(const std::string_view& message)
{
    write_line(stderr, warn_prefix, message);
}

void StdLogger::error_implementation(const std::string_view& message)
{
    write_line(stderr, error_prefix, message);
}

// 仅输出，不抛异常、不终止进程：PLS 是 SHARED 库，终止宿主进程是使用方而非
// 库的权利。fatal 的语义是「告知事态严重」，处置由调用方决定。
void StdLogger::fatal_implementation(const std::string_view& message)
{
    write_line(stderr, fatal_prefix, message);
}

const char* StdLogger::class_name() const noexcept
{
    return "asg::StdLogger";
}

} // namespace asg
