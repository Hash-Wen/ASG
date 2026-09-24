// ---------------------------------------------------------------------------
// 测 include/asg/core/compare.h（族 6 工具族补测，2026-09-04）。
// 覆盖：compare_value 标量（浮点容差/整数精确）与 vector 逐元素、
//       compare_pointer 裸指针/ref_ptr、compare_objects Object。
// ---------------------------------------------------------------------------

#include <asg/core/compare.h>

#include <catch2/catch_test_macros.hpp>

#include <vector>

TEST_CASE("core/compare.h compare_value 标量与容器", "[core][compare]")
{
    // 浮点：默认用类型机器 epsilon（float≈1.19e-7）做绝对差比较。
    REQUIRE(asg::compare_value(1.0, 1.0));
    REQUIRE(asg::compare_value(1.0f, 1.0f + 1e-8f));   // 差 < float epsilon → 等
    REQUIRE_FALSE(asg::compare_value(1.0f, 1.0f + 1e-5f)); // 差 > float epsilon → 不等
    REQUIRE_FALSE(asg::compare_value(1.0, 2.0));
    // 自定义容差。
    REQUIRE(asg::compare_value(1.0, 1.1, 0.2));
    REQUIRE_FALSE(asg::compare_value(1.0, 1.1, 0.05));

    // 整数：epsilon 退化为 0 → 精确比较。
    REQUIRE(asg::compare_value(3, 3));
    REQUIRE_FALSE(asg::compare_value(3, 4));

    // vector 逐元素：等长逐元素相等；长度不同/元素不同均不等。
    const std::vector<int> a{1, 2, 3};
    const std::vector<int> b{1, 2, 3};
    const std::vector<int> c{1, 2, 4};
    const std::vector<int> d{1, 2};
    REQUIRE(asg::compare_value(a, b));
    REQUIRE_FALSE(asg::compare_value(a, c));
    REQUIRE_FALSE(asg::compare_value(a, d));
}

TEST_CASE("core/compare.h compare_pointer / compare_objects", "[core][compare]")
{
    // 裸指针：同址相等；空指针规则（双空相等、空非空不等）；异址比较指向值。
    int x = 1;
    int y = 1;
    int z = 2;
    REQUIRE(asg::compare_pointer(&x, &x));
    REQUIRE(asg::compare_pointer(static_cast<int*>(nullptr), static_cast<int*>(nullptr)));
    REQUIRE_FALSE(asg::compare_pointer(&x, static_cast<int*>(nullptr)));
    REQUIRE(asg::compare_pointer(&x, &y)); // 异址但值相等
    REQUIRE_FALSE(asg::compare_pointer(&x, &z));

    // compare_pointer 的 ref_ptr 转发适用于「指向值可 ==」的类型；Object 无
    // operator==，对象内容比较走 compare_objects（含 ref_ptr 版转发）。
    auto same = asg::Object::create();
    auto other = asg::Object::create();
    asg::ref_ptr<asg::Object> lhs = same;
    asg::ref_ptr<asg::Object> rhs = same;
    REQUIRE(asg::compare_objects(lhs, rhs));
    REQUIRE_FALSE(asg::compare_objects(lhs, other));

    // compare_objects：同址相等、双空相等、空非空不等、异对象不等。
    REQUIRE(asg::compare_objects(same.get(), same.get()));
    REQUIRE(asg::compare_objects(static_cast<asg::Object*>(nullptr), static_cast<asg::Object*>(nullptr)));
    REQUIRE_FALSE(asg::compare_objects(same.get(), static_cast<asg::Object*>(nullptr)));
    REQUIRE_FALSE(asg::compare_objects(same.get(), other.get()));
}
