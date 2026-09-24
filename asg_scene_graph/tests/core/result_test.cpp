// ---------------------------------------------------------------------------
// 测 include/asg/core/result.h（族 7 容器错误族补测，2026-09-04；
// Status/Result 旧用例曾随 test_main 删除丢失，本文件回补 Result）。
//
// 当前覆盖：
//   1. Result<T>：成功/失败状态机（状态源为 optional 有无值）、
//      ok/error 工厂、value()/operator*/operator->、value_or、
//      不可默认构造与 move-only 类型的支持（optional 语义）；
//   2. Result<void>：成功/失败与错误携带。
// 注：失败态调 value()/解引用是 debug assert 误用（会崩），本文件不测该路径。
// ---------------------------------------------------------------------------

#include <asg/core/result.h>

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>

TEST_CASE("core/result.h Result<T> 成功/失败状态机", "[core][result]")
{
    // 成功：ok 工厂。
    const asg::Result<int> ok = asg::Result<int>::ok(42);
    REQUIRE(ok.is_ok());
    REQUIRE_FALSE(ok.is_error());
    REQUIRE(ok.value() == 42);
    REQUIRE(*ok == 42);

    // 类类型：operator-> 成员访问。
    const asg::Result<std::string> str = asg::Result<std::string>::ok("hello");
    REQUIRE(str->size() == 5);
    REQUIRE(*str == "hello");

    // 失败：错误 Status 完整保留（码 + 消息）；is_error 由「无值」判定。
    const asg::Result<int> err = asg::Result<int>::error(asg::StatusCode::FileError, "boom");
    REQUIRE_FALSE(err.is_ok());
    REQUIRE(err.is_error());
    REQUIRE(err.status().code() == static_cast<int>(asg::StatusCode::FileError));
    REQUIRE(err.status().message() == "boom");

    // error(Status) 重载直接吃 Status。
    const asg::Result<int> err2 = asg::Result<int>::error(asg::Status::parse_error());
    REQUIRE(err2.is_error());
    REQUIRE(err2.status().code() == static_cast<int>(asg::StatusCode::ParseError));

    // value_or：成功取原值、失败回退默认。
    REQUIRE(ok.value_or(0) == 42);
    REQUIRE(err.value_or(7) == 7);

    // 不可默认构造类型可用（optional 语义，无需 T 默认构造）。
    struct NoDefault
    {
        NoDefault() = delete;
        explicit NoDefault(int v) : value(v) {}
        int value;
    };
    const asg::Result<NoDefault> nd(NoDefault(3));
    REQUIRE(nd.is_ok());
    REQUIRE(nd->value == 3);

    // move-only 类型可用（optional 语义）。
    const asg::Result<std::unique_ptr<int>> mu =
        asg::Result<std::unique_ptr<int>>::ok(std::make_unique<int>(9));
    REQUIRE(mu.is_ok());
    REQUIRE(**mu == 9);
}

TEST_CASE("core/result.h Result<void> 成功/失败", "[core][result]")
{
    const asg::Result<void> ok = asg::Result<void>::ok();
    REQUIRE(ok.is_ok());
    REQUIRE_FALSE(ok.is_error());

    const asg::Result<void> err = asg::Result<void>::error(asg::StatusCode::Unavailable, "busy");
    REQUIRE_FALSE(err.is_ok());
    REQUIRE(err.is_error());
    REQUIRE(err.status().code() == static_cast<int>(asg::StatusCode::Unavailable));
    REQUIRE(err.status().message() == "busy");
}
