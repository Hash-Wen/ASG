// ---------------------------------------------------------------------------
// 测 include/asg/core/mask.h（族 6 工具族补测，2026-09-04）。
// 覆盖：Mask 底层宽度、mask_off/mask_all 常量与位运算不变量。
// ---------------------------------------------------------------------------

#include <asg/core/mask.h>

#include <catch2/catch_test_macros.hpp>

#include <type_traits>

TEST_CASE("core/mask.h 常量与位运算不变量", "[core][mask]")
{
    static_assert(std::is_same_v<asg::Mask, std::uint64_t>);

    REQUIRE(asg::mask_off == 0ull);
    REQUIRE(asg::mask_all == ~0ull);

    // 互补与吸收律。
    REQUIRE((asg::mask_off & asg::mask_all) == asg::mask_off);
    REQUIRE((asg::mask_off | asg::mask_all) == asg::mask_all);
    REQUIRE((asg::mask_all & ~asg::mask_all) == asg::mask_off);

    // 常规位标志用法：置位/清位/判定。
    const asg::Mask flag = 1ull << 3;
    const asg::Mask with = asg::mask_off | flag;
    REQUIRE((with & flag) != 0);
    REQUIRE((with & ~flag) == asg::mask_off);
}
