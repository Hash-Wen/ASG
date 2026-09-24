// ---------------------------------------------------------------------------
// 测 include/asg/core/status.h（族 7 容器错误族补测，2026-09-04；
// Status/Result 旧用例曾随 test_main 删除丢失，本文件回补 Status）。
//
// 当前覆盖：
//   1. 成功/默认态：is_ok、code=0、category 为 nullptr、OK 常量；
//   2. 18 个静态工厂（ok + 17 错误码）与对应 StatusCode；
//   3. 相等语义：同码同域相等（忽略附加消息）、跨码/跨域不等；
//   4. 核心域 category 单例身份；
//   5. 自定义域（继承 StatusCategory 的扩展点）：status() 工厂、跨域等价、
//      to_string 域名与消息。
// ---------------------------------------------------------------------------

#include <asg/core/status.h>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <utility>

namespace
{

// 测试用自定义错误域：静态存储期单例（Status 只持裸指针，禁止栈上临时）。
struct TestCategory : asg::StatusCategory
{
    const char* name() const noexcept override { return "test_cat"; }
    std::string message(int code) const override { return "code_" + std::to_string(code); }
};

const TestCategory& test_category()
{
    static const TestCategory instance;
    return instance;
}

} // namespace

TEST_CASE("core/status.h 成功态与默认构造", "[core][status]")
{
    const asg::Status s;
    REQUIRE(s.is_ok());
    REQUIRE_FALSE(s.is_error());
    REQUIRE(s.code() == 0);
    REQUIRE(s.category() == nullptr);
    REQUIRE(s.message().empty());
    REQUIRE(s.to_string() == "ok");

    // OK 常量与默认态等价。
    REQUIRE(asg::Status::OK == s);
    REQUIRE(asg::Status::ok() == s);
    // 成功消息不参与相等比较（成功态 message 恒为空，ok("msg") 由 ok 工厂产生时
    // code=0 但 message 保留——相等仍只看码+域）。
    REQUIRE(asg::Status::ok("fine") == s);
}

TEST_CASE("core/status.h 18 个静态工厂与码值", "[core][status]")
{
    // (工厂调用, 期望码)。逐对校验工厂映射正确、均为错误态。
    const std::pair<asg::Status, asg::StatusCode> cases[] = {
        {asg::Status::unknown(), asg::StatusCode::Unknown},
        {asg::Status::cancelled(), asg::StatusCode::Cancelled},
        {asg::Status::invalid_argument(), asg::StatusCode::InvalidArgument},
        {asg::Status::not_found(), asg::StatusCode::NotFound},
        {asg::Status::already_exists(), asg::StatusCode::AlreadyExists},
        {asg::Status::permission_denied(), asg::StatusCode::PermissionDenied},
        {asg::Status::resource_exhausted(), asg::StatusCode::ResourceExhausted},
        {asg::Status::failed_precondition(), asg::StatusCode::FailedPrecondition},
        {asg::Status::out_of_range(), asg::StatusCode::OutOfRange},
        {asg::Status::unimplemented(), asg::StatusCode::Unimplemented},
        {asg::Status::internal(), asg::StatusCode::Internal},
        {asg::Status::unavailable(), asg::StatusCode::Unavailable},
        {asg::Status::deadline_exceeded(), asg::StatusCode::DeadlineExceeded},
        {asg::Status::data_loss(), asg::StatusCode::DataLoss},
        {asg::Status::not_supported(), asg::StatusCode::NotSupported},
        {asg::Status::file_error(), asg::StatusCode::FileError},
        {asg::Status::parse_error(), asg::StatusCode::ParseError},
    };
    for (const auto& [status, expected] : cases)
    {
        REQUIRE(status.is_error());
        REQUIRE(static_cast<int>(status.code()) == static_cast<int>(expected));
        // 核心域错误均指向核心域单例。
        REQUIRE(status.category() == &asg::status_category());
    }

    // 附加消息保留在 message()，to_string 含码名与消息。
    const asg::Status fs = asg::Status::file_error("boom");
    REQUIRE(fs.message() == "boom");
    REQUIRE(fs.to_string().find("FileError") != std::string::npos);
    REQUIRE(fs.to_string().find("boom") != std::string::npos);
}

TEST_CASE("core/status.h 相等语义与自定义域", "[core][status]")
{
    // 同码同域相等——附加消息不参与比较。
    REQUIRE(asg::Status::not_found("a") == asg::Status::not_found("b"));
    // 同码不同域不等（核心域 404 概念 vs 自定义域 404）。
    const asg::Status core_status(asg::StatusCode::NotFound, "core");
    const asg::Status custom_status(test_category(), 4, "custom");
    REQUIRE(core_status.code() == custom_status.code());
    REQUIRE(core_status != custom_status);

    // 自定义域：name/message/status() 工厂。
    REQUIRE(std::string(test_category().name()) == "test_cat");
    REQUIRE(test_category().message(404) == "code_404");
    const asg::Status via_factory = test_category().status(404, "nf");
    REQUIRE(via_factory.code() == 404);
    REQUIRE(via_factory.category() == &test_category());
    REQUIRE(via_factory.is_error());
    REQUIRE(via_factory.to_string().find("test_cat") != std::string::npos);
    REQUIRE(via_factory.to_string().find("nf") != std::string::npos);

    // 同码同域相等（忽略附加消息）。
    REQUIRE(via_factory == test_category().status(404, "other"));

    // 跨域同码不等：NotFound 底层值恰为 4，核心域 4 与自定义域 4 是不同域。
    const asg::Status core_4(asg::StatusCode::NotFound, "c4"); // 码 4
    const asg::Status custom_4(test_category(), 4, "x4");       // 码 4
    REQUIRE(core_4.code() == custom_4.code());
    REQUIRE(core_4 != custom_4);

    // 码不同（404 vs 4）自然不等。
    REQUIRE_FALSE(via_factory == core_4);
}
