// ---------------------------------------------------------------------------
// 测 include/pls/core/inherit.h（族 5 派发族补测，2026-09-04）。
// 用自定义 Inherit 派生验证：
//   1. create() 变参透传给派生构造（默认/带参），ref_ptr 受控构造；
//   2. RTTI 三件套以 Derived 层为准、沿 Base 链向上兼容（G-1 修复语义）；
//   3. accept(Visitor&) / accept(ConstVisitor&) 双重派发入口可达。
// （精确派发到 apply(Derived&) 需库内注册类型，已由 visitor_test 的
//   Node 域链覆盖；此处验证未注册自定义类型的祖先兜底路径。）
// ---------------------------------------------------------------------------

#include <pls/core/inherit.h>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <utility>

namespace
{

// 测试用自定义 Inherit 派生：带参构造验证 create 透传。
class TestInherit : public pls::Inherit<pls::Object, TestInherit>
{
public:
    TestInherit() = default;

    TestInherit(int value, std::string name) : value_(value), name_(std::move(name)) {}

    int value() const noexcept { return value_; }
    const std::string& name() const noexcept { return name_; }

    const char* class_name() const noexcept override { return "TestInherit"; }

protected:
    ~TestInherit() override = default;

private:
    int value_ = 0;
    std::string name_;
};

} // namespace

TEST_CASE("core/inherit.h create 构造透传与 RTTI", "[core][inherit]")
{
    // 变参透传：默认构造与带参构造。
    auto plain = TestInherit::create();
    REQUIRE(plain != nullptr);
    REQUIRE(plain->value() == 0);

    auto named = TestInherit::create(42, "hello");
    REQUIRE(named->value() == 42);
    REQUIRE(named->name() == "hello");

    // RTTI 三件套：以 Derived 层为准，且沿 Base 链向上兼容。
    REQUIRE(named->type_info() == typeid(TestInherit));
    REQUIRE(named->is_compatible(typeid(TestInherit)));
    REQUIRE(named->is_compatible(typeid(pls::Object))); // 基类兼容
    REQUIRE_FALSE(named->is_compatible(typeid(int)));
    REQUIRE(named->sizeof_object() == sizeof(TestInherit));
    REQUIRE(std::string(named->class_name()) == "TestInherit");
}

TEST_CASE("core/inherit.h accept 双重派发入口", "[core][inherit]")
{
    auto obj = TestInherit::create(7, "x");

    // 非 const：TestInherit 未注册 apply 重载 → 提升为 Derived& 后沿链落到
    // apply(Object&)（自定义类型祖先兜底路径）。
    struct CountVisitor : pls::Visitor
    {
        int count = 0;
        void apply(pls::Object&) override { ++count; }
    };
    CountVisitor v;
    obj->accept(v);
    REQUIRE(v.count == 1);

    // const 版对称。
    struct ConstCountVisitor : pls::ConstVisitor
    {
        int count = 0;
        void apply(const pls::Object&) override { ++count; }
    };
    ConstCountVisitor cv;
    obj->accept(cv);
    REQUIRE(cv.count == 1);
}
