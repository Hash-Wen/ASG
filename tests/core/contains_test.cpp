// ---------------------------------------------------------------------------
// 测 include/pls/core/contains.h（族 6 工具族补测，2026-09-04）。
// 覆盖：set / vector / 参数包三种重载的命中与未命中。
// ---------------------------------------------------------------------------

#include <pls/core/contains.h>

#include <catch2/catch_test_macros.hpp>

#include <set>
#include <vector>

TEST_CASE("core/contains.h set/vector/参数包三重载", "[core][contains]")
{
    // set：命中/未命中（count != 0）。
    const std::set<int> s{1, 2, 3};
    REQUIRE(pls::contains(2, s));
    REQUIRE_FALSE(pls::contains(9, s));

    // vector：顺序查找。
    const std::vector<int> v{1, 2, 3};
    REQUIRE(pls::contains(3, v));
    REQUIRE_FALSE(pls::contains(0, v));

    // 参数包折叠：与任一参数相等即命中。
    REQUIRE(pls::contains(3, 1, 2, 3));
    REQUIRE(pls::contains(5, 5));
    REQUIRE_FALSE(pls::contains(4, 1, 2, 3));

    // 字符串参数包。
    REQUIRE(pls::contains(std::string{"png"}, "png", "jpg", "ktx"));
    REQUIRE_FALSE(pls::contains(std::string{"bmp"}, "png", "jpg"));
}
