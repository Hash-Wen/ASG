// ---------------------------------------------------------------------------
// format.cpp
//
// format.h（std::formatter 特化）与 logger.h（变参日志接口）都大量使用模板，
// 不实例化就不会暴露模板体内的错误。本文件不承载实现，仅作为**编译期自检**
// 并入构建：把所有 formatter 特化与 Logger 的各级方法强制实例化一遍。
//
// 与 stream.cpp 同为「模板自检单元」，不导出任何运行时行为。
// ---------------------------------------------------------------------------

#include <asg/io/format.h>
#include <asg/io/logger.h>

#include <asg/maths/transform.h>

namespace asg
{

namespace detail
{

// 覆盖 format.h 的全部 formatter 特化，逐一实例化 std::format 调用。
[[maybe_unused]] void formatter_instantiation_check(std::string& out)
{
    const vec2 v2{};
    const vec3 v3{};
    const vec4 v4{};
    const quat q{};
    const plane pl{};
    const sphere sp{};
    const box bx{};
    const mat2 m2{};
    const mat3 m3{};
    const mat4 m4{};
    const Path p{};

    out += std::format("{}", v2);
    out += std::format("{}", v3);
    out += std::format("{}", v4);
    out += std::format("{}", q);
    out += std::format("{}", pl);
    out += std::format("{}", sp);
    out += std::format("{}", bx);
    out += std::format("{}", m2);
    out += std::format("{}", m3);
    out += std::format("{}", m4);
    out += std::format("{}", p);

    // 基础类型混排，验证变参拼接路径。
    out += std::format("{}{}{}{}{}", 1, 2.5, "str", 'c', true);
}

// 覆盖 Logger 的各级变参接口与全局便捷函数，确保 concat/dispatch 全部实例化。
[[maybe_unused]] void logger_instantiation_check()
{
    const vec3 v3{};
    const mat4 m4{};

    // 成员函数形式。
    Logger::instance()->debug("v=", v3);
    Logger::instance()->info("m=", m4);
    Logger::instance()->warn("count=", 42);
    Logger::instance()->error("path=", Path{});
    Logger::instance()->fatal("failed to load ", "mesh.obj");
    Logger::instance()->log(Logger::Info, "n=", 1, " s=", "x");
    Logger::instance()->flush();

    // 全局便捷函数形式。
    debug("v=", v3);
    info("m=", m4);
    warn("count=", 42);
    error("path=", Path{});
    fatal("failed");
    log(Logger::Debug, "x=", 1.5);

    // 级别替换（验证 level 成员可写）。
    Logger::instance()->level = Logger::Warn;
    (void)Logger::instance()->level;
}

} // namespace detail

} // namespace asg
