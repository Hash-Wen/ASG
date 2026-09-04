// ---------------------------------------------------------------------------
// 测 include/pls/core/allocator.h + intrusive_allocator.h（族 4 内存族补测，
// 2026-09-04）。现有 memory_slots_test 覆盖 MemorySlots 槽位不变量。
//
// 覆盖：
//   1. IntrusiveAllocator：块分配基本路径（分配/可写/归还/复用）、validate、
//      report；超大分配退回对齐 new（超过块内 (2^15-2)*4 上限）；
//   2. Allocator 进程级 instance 与自由函数 allocate/deallocate 转发；
//   3. allocator_affinity_adapter：std::vector 按亲和性分池可用。
// ---------------------------------------------------------------------------

#include <pls/core/allocator.h>
#include <pls/core/intrusive_allocator.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <sstream>
#include <vector>

TEST_CASE("core/allocator.h IntrusiveAllocator 块分配基本路径", "[core][allocator][memory]")
{
    pls::IntrusiveAllocator alloc;
    void* p = alloc.allocate(32, pls::AllocatorAffinity::Nodes);
    REQUIRE(p != nullptr);
    auto* bytes = static_cast<std::uint8_t*>(p);
    bytes[0] = 1;
    bytes[31] = 2;
    REQUIRE(bytes[0] == 1);
    REQUIRE(bytes[31] == 2);

    // 归还后可再次分配（复用空闲槽位）。
    REQUIRE(alloc.deallocate(p, 32));
    void* p2 = alloc.allocate(16, pls::AllocatorAffinity::Nodes);
    REQUIRE(p2 != nullptr);
    REQUIRE(alloc.deallocate(p2, 16));

    // Debug 结构一致性校验与报表输出。
    REQUIRE(alloc.validate());
    std::ostringstream oss;
    alloc.report(oss);
    REQUIRE_FALSE(oss.str().empty());
}

TEST_CASE("core/allocator.h 超大分配退回对齐 new", "[core][allocator][memory]")
{
    pls::IntrusiveAllocator alloc;
    // 超过块内最大可分配 (2^15-2)*4 字节 → 退回 operator new。
    const size_t huge = (std::size_t(1) << 15) * 4u * 2u;
    void* p = alloc.allocate(huge);
    REQUIRE(p != nullptr);
    REQUIRE(alloc.deallocate(p, huge));
    REQUIRE(alloc.delete_empty_memory_blocks() >= 0);
}

TEST_CASE("core/allocator.h 单例与自由函数 / affinity 适配器", "[core][allocator][memory]")
{
    // 进程级单例存在，自由 allocate/deallocate 转发到它。
    void* p = pls::allocate(64, pls::AllocatorAffinity::Objects);
    REQUIRE(p != nullptr);
    pls::deallocate(p, 64);

    auto& inst = pls::Allocator::instance();
    REQUIRE(inst != nullptr);
    void* q = inst->allocate(16);
    REQUIRE(q != nullptr);
    REQUIRE(inst->deallocate(q, 16));

    // affinity 适配器：std::vector 按 Nodes 亲和性分池分配。
    std::vector<std::int32_t, pls::allocator_affinity_nodes<std::int32_t>> v;
    v.push_back(1);
    v.push_back(2);
    v.push_back(3);
    REQUIRE(v.size() == 3);
    std::int32_t sum = 0;
    for (const auto& value : v)
    {
        sum += value;
    }
    REQUIRE(sum == 6);
}
