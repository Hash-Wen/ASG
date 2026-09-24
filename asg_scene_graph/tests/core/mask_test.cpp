// ---------------------------------------------------------------------------
// 测 include/pls/core/mask.h（族 6 工具族补测，2026-09-04）。
// 覆盖：Mask 底层宽度、mask_off/mask_all 常量与位运算不变量。
// ---------------------------------------------------------------------------

#include <pls/core/mask.h>

#include <catch2/catch_test_macros.hpp>

#include <type_traits>

TEST_CASE("core/mask.h 常量与位运算不变量", "[core][mask]")
{
    static_assert(std::is_same_v<pls::Mask, std::uint64_t>);

    REQUIRE(pls::mask_off == 0ull);
    REQUIRE(pls::mask_all == ~0ull);

    // 互补与吸收律。
    REQUIRE((pls::mask_off & pls::mask_all) == pls::mask_off);
    REQUIRE((pls::mask_off | pls::mask_all) == pls::mask_all);
    REQUIRE((pls::mask_all & ~pls::mask_all) == pls::mask_off);

    // 常规位标志用法：置位/清位/判定。
    const pls::Mask flag = 1ull << 3;
    const pls::Mask with = pls::mask_off | flag;
    REQUIRE((with & flag) != 0);
    REQUIRE((with & ~flag) == pls::mask_off);
}
