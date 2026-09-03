// ---------------------------------------------------------------------------
// 测 include/pls/core/memory_slots.h（内存块内子分配空闲槽位管理）。
// 当前覆盖：对齐切分与前/后空隙、相邻槽双向合并、全部归还后恢复整块、
// 空间不足失败、非法偏移归还 false、size 不符按记录归还、CheckActions 自检。
// ---------------------------------------------------------------------------

#include <pls/core/memory_slots.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("core/memory_slots.h reserve/release 槽位合并与不变量", "[core][memory_slots]")
{
    pls::MemorySlots slots(1000);
    REQUIRE(slots.total_memory_size() == 1000);
    REQUIRE(slots.empty());
    REQUIRE_FALSE(slots.full());

    // 对齐切分：100@8 落在 0，300@64 对齐到 128，留下前后空隙。
    auto [ok1, o1] = slots.reserve(100, 8);
    REQUIRE(ok1);
    REQUIRE(o1 == 0);
    auto [ok2, o2] = slots.reserve(300, 64);
    REQUIRE(ok2);
    REQUIRE(o2 == 128);
    REQUIRE(slots.total_reserved_size() == 400);
    REQUIRE(slots.total_available_size() == 600); // [100,128) 28 + [428,1000) 572
    REQUIRE(slots.maximum_available_space() == 572);
    REQUIRE(slots.check());

    // 归还 300 块：前向合并 [100,128) 空隙。
    REQUIRE(slots.release(o2, 300));
    REQUIRE(slots.total_available_size() == 900);
    // 归还 100 块：双向合并，恢复整块空闲。
    REQUIRE(slots.release(o1, 100));
    REQUIRE(slots.empty());
    REQUIRE(slots.maximum_available_space() == 1000);

    // 空间不足失败；非法偏移归还返回 false；size 不符按记录值归还。
    auto [ok_f, of] = slots.reserve(1001, 1);
    REQUIRE_FALSE(ok_f);
    REQUIRE(of == 0);
    auto [ok_g, og] = slots.reserve(1, 1);
    REQUIRE(ok_g);
    REQUIRE(og == 0);
    REQUIRE_FALSE(slots.release(9999, 1));
    REQUIRE(slots.release(og, 42));
    REQUIRE(slots.empty());
    REQUIRE(slots.check());

    // CheckActions 路径（每次 reserve/release 后自动自检）。
    pls::MemorySlots tracked(2048, pls::CheckActions);
    auto [ok_a, oa] = tracked.reserve(100, 256);
    auto [ok_b, ob] = tracked.reserve(300, 256);
    auto [ok_c, oc] = tracked.reserve(128, 1);
    REQUIRE((ok_a && ok_b && ok_c)); // Catch2 断言内须用括号包裹组合表达式
    REQUIRE(oa == 0);
    REQUIRE(ob == 256); // 100 对齐 256
    REQUIRE(oc == 100); // 用上前空隙 [100,256)
    REQUIRE(tracked.release(oc, 128));
    REQUIRE(tracked.release(ob, 300));
    REQUIRE(tracked.release(oa, 100));
    REQUIRE(tracked.empty());
}
