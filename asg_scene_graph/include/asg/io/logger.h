#pragma once

#include <asg/core/inherit.h>
#include <asg/core/object.h>
#include <asg/core/ref_ptr.h>
#include <asg/export.h>
#include <asg/io/format.h>

#include <cstdio>
#include <format>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

namespace asg
{

// ---------------------------------------------------------------------------
// Logger —— 线程安全的日志抽象基类（参考 vsg::Logger）
//
// 使用方式：
//     Logger::instance()->info("loaded {} objects", count);
//     info("loaded {} objects", count);          // 全局便捷函数，等价上式
//
// 接口是标准 std::format 格式串形态：`std::format_string` 在编译期校验格式串
// 与参数匹配，不匹配直接编译失败。与 VSG 原版「无格式串变参拼接」的差异是
// 有意为之——PLS 用 std::format 取代 ostringstream（后者需构造流对象并加载
// locale facet，在 debug 级别刷屏时开销明显），接口形态随之现代化。
//
// 与 VSG 原版差异（有意裁剪，详见 08_io_mapping.md）：
//   - 只提供 StdLogger：砍掉 ThreadLogger（单线程无用）与 NullLogger（无消费者）；
//   - 砍掉 LogOutput（缩进打印辅助）与 redirect_std()（替换 streambuf，无需求）；
//   - 砍掉 *_stream() 系列：调用方直接拼好字符串传入即可，
//     不再需要「线程安全地借用内部流」这种接口；
//   - **调用形态改为 std::format 格式串**：VSG 是 `info("a ", 1, " b")` 变参拼接
//     （受限于 C++17 无 std::format）；PLS 直接 `info("a {} b", 1)`，
//     std::format_string 编译期校验格式串与参数，不匹配在编译期暴露；
//   - **fatal 不终止进程**：VSG 的 fatal_implementation 会 throw vsg::Exception。
//     PLS 禁用异常，且作为 SHARED 库不得擅自终止宿主进程，故 fatal 仅做输出，
//     处置权交还调用方（与 backend 全用 return false 告知失败的风格一致）。
// ---------------------------------------------------------------------------
class ASG_API Logger : public Inherit<Object, Logger>
{
public:
    // 日志级别。
    //
    // 采用无作用域枚举而非 enum class：级别之间需要**区间比较**（如
    // `level > Debug` 做过滤），enum class 不支持隐式整型比较；枚举值置于
    // Logger 类作用域内，不会污染外层命名空间（VSG 原版为全局 LOGGER_DEBUG
    // 风格，PLS 按规范改为 PascalCase 并收进类内）。
    enum Level
    {
        All = 0,   // 不做过滤，全部输出
        Debug = 1, // 调试信息
        Info = 2,  // 常规信息（默认级别）
        Warn = 3,  // 警告：可继续但需注意
        Error = 4, // 错误：操作失败
        Fatal = 5, // 致命：库认为事态严重（仅提示，不终止进程）
        Off = 6    // 关闭全部输出
    };

    Logger();
    Logger(const Logger& rhs);

    // 当前过滤级别：高于此级别的日志直接丢弃（零成本返回）。
    Level level = Info;

    // Logger 单例，默认使用 StdLogger。返回引用以便整体替换：
    //     Logger::instance() = StdLogger::create();
    static ref_ptr<Logger>& instance();

    // 刷新底层输出缓冲（StdLogger 会 fflush 对应流）。
    virtual void flush() {}

    // --- debug ---------------------------------------------------------------

    template<typename... Args>
    void debug(std::format_string<Args...> fmt, Args&&... args)
    {
        if (level > Debug) return;

        const std::string message = std::format(fmt, std::forward<Args>(args)...);
        std::scoped_lock<std::mutex> lock(mutex_);
        debug_implementation(message);
    }

    // --- info ----------------------------------------------------------------

    template<typename... Args>
    void info(std::format_string<Args...> fmt, Args&&... args)
    {
        if (level > Info) return;

        const std::string message = std::format(fmt, std::forward<Args>(args)...);
        std::scoped_lock<std::mutex> lock(mutex_);
        info_implementation(message);
    }

    // --- warn ----------------------------------------------------------------

    template<typename... Args>
    void warn(std::format_string<Args...> fmt, Args&&... args)
    {
        if (level > Warn) return;

        const std::string message = std::format(fmt, std::forward<Args>(args)...);
        std::scoped_lock<std::mutex> lock(mutex_);
        warn_implementation(message);
    }

    // --- error ---------------------------------------------------------------

    template<typename... Args>
    void error(std::format_string<Args...> fmt, Args&&... args)
    {
        if (level > Error) return;

        const std::string message = std::format(fmt, std::forward<Args>(args)...);
        std::scoped_lock<std::mutex> lock(mutex_);
        error_implementation(message);
    }

    // --- fatal ---------------------------------------------------------------

    // 仅以最高级别输出，**不抛异常、不终止进程**（见类注释）。
    // 调用方收到此级别日志后自行决定处置（优雅退出 / 切换后端 / 保存数据）。
    template<typename... Args>
    void fatal(std::format_string<Args...> fmt, Args&&... args)
    {
        if (level > Fatal) return;

        const std::string message = std::format(fmt, std::forward<Args>(args)...);
        std::scoped_lock<std::mutex> lock(mutex_);
        fatal_implementation(message);
    }

    // --- log：按给定级别分派 ---------------------------------------------------

    template<typename... Args>
    void log(Level msg_level, std::format_string<Args...> fmt, Args&&... args)
    {
        if (level > msg_level) return;

        const std::string message = std::format(fmt, std::forward<Args>(args)...);
        std::scoped_lock<std::mutex> lock(mutex_);
        switch (msg_level)
        {
        case Debug: debug_implementation(message); break;
        case Info: info_implementation(message); break;
        case Warn: warn_implementation(message); break;
        case Error: error_implementation(message); break;
        case Fatal: fatal_implementation(message); break;
        default: break; // All / Off 不是具体输出级别
        }
    }

    const char* class_name() const noexcept override;

protected:
    ~Logger() override;

    // 保护输出互斥：Logger 可能被多线程调用（渲染线程 / 加载线程），加锁保证
    // 单次输出内容不被交错。单线程下 scoped_lock 开销可忽略。
    std::mutex mutex_;

    virtual void debug_implementation(const std::string_view& message) = 0;
    virtual void info_implementation(const std::string_view& message) = 0;
    virtual void warn_implementation(const std::string_view& message) = 0;
    virtual void error_implementation(const std::string_view& message) = 0;
    virtual void fatal_implementation(const std::string_view& message) = 0;
};

// ---------------------------------------------------------------------------
// StdLogger —— 默认 Logger：debug/info 送 stdout，warn/error/fatal 送 stderr
//
// 各级别前缀为公共数据成员，可按需要修改（与 VSG 生态一致）。
// ---------------------------------------------------------------------------
class ASG_API StdLogger : public Inherit<Logger, StdLogger>
{
public:
    StdLogger();

    std::string debug_prefix = "debug: ";
    std::string info_prefix = "info: ";
    std::string warn_prefix = "Warning: ";
    std::string error_prefix = "ERROR: ";
    std::string fatal_prefix = "FATAL: ";

    void flush() override;

    const char* class_name() const noexcept override;

protected:
    ~StdLogger() override;

    void debug_implementation(const std::string_view& message) override;
    void info_implementation(const std::string_view& message) override;
    void warn_implementation(const std::string_view& message) override;
    void error_implementation(const std::string_view& message) override;
    void fatal_implementation(const std::string_view& message) override;
};

// ---------------------------------------------------------------------------
// 全局便捷函数：转发到 Logger::instance()
// ---------------------------------------------------------------------------

template<typename... Args>
void debug(std::format_string<Args...> fmt, Args&&... args)
{
    Logger::instance()->debug(fmt, std::forward<Args>(args)...);
}

template<typename... Args>
void info(std::format_string<Args...> fmt, Args&&... args)
{
    Logger::instance()->info(fmt, std::forward<Args>(args)...);
}

template<typename... Args>
void warn(std::format_string<Args...> fmt, Args&&... args)
{
    Logger::instance()->warn(fmt, std::forward<Args>(args)...);
}

template<typename... Args>
void error(std::format_string<Args...> fmt, Args&&... args)
{
    Logger::instance()->error(fmt, std::forward<Args>(args)...);
}

template<typename... Args>
void fatal(std::format_string<Args...> fmt, Args&&... args)
{
    Logger::instance()->fatal(fmt, std::forward<Args>(args)...);
}

template<typename... Args>
void log(Logger::Level msg_level, std::format_string<Args...> fmt, Args&&... args)
{
    Logger::instance()->log(msg_level, fmt, std::forward<Args>(args)...);
}

} // namespace asg
