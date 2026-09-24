// ---------------------------------------------------------------------------
// 测 include/asg/core/allocator.h + intrusive_allocator.h（族 4 内存族补测，
// 2026-09-04）。现有 memory_slots_test 覆盖 MemorySlots 槽位不变量。
//
// 覆盖：
//   1. IntrusiveAllocator：块分配基本路径（分配/可写/归还/复用）、validate、
//      report；超大分配退回对齐 new（超过块内 (2^15-2)*4 上限）；
//   2. Allocator 进程级 instance 与自由函数 allocate/deallocate 转发；
//   3. allocator_affinity_adapter：std::vector 按亲和性分池可用。
//   4. `delete_empty_memory_blocks()` 的**记账语义**（返回释放字节数、块可重建）—— 2026-09-15 补，
//      关闭 `core_todo_list.md` P2 第 7 项；原用例里 `>= 0` 是**恒真空断言**（size_t），已换掉；
//   5. 相邻空槽合并路径（standalone / merge*）+ 亲和性隔离 + `report()` 报出 validate 结果 —— 同日补，
//      关闭 P2 第 6 项（"report() 补 validate()"）。
// ---------------------------------------------------------------------------

#include <asg/core/allocator.h>
#include <asg/core/intrusive_allocator.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

TEST_CASE("core/allocator.h IntrusiveAllocator 块分配基本路径", "[core][allocator][memory]")
{
    asg::IntrusiveAllocator alloc;
    void* p = alloc.allocate(32, asg::AllocatorAffinity::Nodes);
    REQUIRE(p != nullptr);
    auto* bytes = static_cast<std::uint8_t*>(p);
    bytes[0] = 1;
    bytes[31] = 2;
    REQUIRE(bytes[0] == 1);
    REQUIRE(bytes[31] == 2);

    // 归还后可再次分配（复用空闲槽位）。
    REQUIRE(alloc.deallocate(p, 32));
    void* p2 = alloc.allocate(16, asg::AllocatorAffinity::Nodes);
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
    asg::IntrusiveAllocator alloc;
    // 超过块内最大可分配 (2^15-2)*4 字节 → 退回 operator new（**不进块池**）。
    const size_t huge = (std::size_t(1) << 15) * 4u * 2u;
    void* p = alloc.allocate(huge);
    REQUIRE(p != nullptr);

    // 断言"数据走的是兜底路径、**不在块池里**"：块的**已保留**字节数为 0（若真落在块内，这里 ≥ huge）。
    // ⚠️ 实测：超限请求会**先建出一个空块**再退还兜底路径 ⇒ 不能断言"池里没有块"（本用例曾如此断言，已修）。
    //（原用例在此写 `delete_empty_memory_blocks() >= 0`，对 size_t 恒真 ⇒ 什么都没测，2026-09-15 换掉。）
    REQUIRE(alloc.total_reserved_size() == 0);

    REQUIRE(alloc.deallocate(p, huge));
    // 全部归还后：池里只剩那个空块 ⇒ 删空块能清掉（返回释放字节数 > 0），清后总占用归零、结构自洽。
    REQUIRE(alloc.delete_empty_memory_blocks() > 0);
    REQUIRE(alloc.total_memory_size() == 0);
    REQUIRE(alloc.validate());
}

TEST_CASE("core/allocator.h 单例与自由函数 / affinity 适配器", "[core][allocator][memory]")
{
    // 进程级单例存在，自由 allocate/deallocate 转发到它。
    void* p = asg::allocate(64, asg::AllocatorAffinity::Objects);
    REQUIRE(p != nullptr);
    asg::deallocate(p, 64);

    auto& inst = asg::Allocator::instance();
    REQUIRE(inst != nullptr);
    void* q = inst->allocate(16);
    REQUIRE(q != nullptr);
    REQUIRE(inst->deallocate(q, 16));

    // affinity 适配器：std::vector 按 Nodes 亲和性分池分配。
    std::vector<std::int32_t, asg::allocator_affinity_nodes<std::int32_t>> v;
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

TEST_CASE("core/allocator.h delete_empty_memory_blocks 记账语义", "[core][allocator][memory][accounting]")
{
    asg::IntrusiveAllocator alloc;

    // 小分配走块池 ⇒ 建出至少一个块（默认块大小 512KB）。
    void* p = alloc.allocate(64, asg::AllocatorAffinity::Data);
    REQUIRE(p != nullptr);
    const size_t memory_before = alloc.total_memory_size();
    REQUIRE(memory_before > 0);

    // 仍有活分配 ⇒ 块非空 ⇒ **不删**（返回 0）。
    REQUIRE(alloc.delete_empty_memory_blocks() == 0);
    REQUIRE(alloc.total_memory_size() == memory_before);

    REQUIRE(alloc.deallocate(p, 64));

    // 已空 ⇒ 删除，返回值 = **释放掉的内存总字节数**（不是"块数量"）。
    // ⚠️ **不能**断言 `freed == memory_before`：`total_memory_size()` 的实义是"各槽位的**用户空间**之和"
    //（实现按 `next_ - 1` 累加 ⇒ **不含每槽 4 字节槽头**）；而释放触发相邻空槽**合并** ⇒ 槽数减少、
    // 被"回收"的槽头计入用户空间 ⇒ 该值会比释放前**更大**（实测 262124 → 262128，+4 = 恰好一个 Element）。
    // 这正是 `core_todo_list.md` P2 第 7 项（记账语义核对）要回答的；结论见 `audit/core/core_different.md` 族 4。
    const size_t freed = alloc.delete_empty_memory_blocks();
    REQUIRE(freed >= memory_before);
    REQUIRE(freed - memory_before < 16); // 量级 = 合并掉的槽头数 × 4（此处只合并一次）
    REQUIRE(alloc.total_memory_size() == 0);
    REQUIRE(alloc.total_available_size() == 0);

    // 删空块后池可重建（删的是闲置内存，不是把分配器废掉）。
    void* q = alloc.allocate(64, asg::AllocatorAffinity::Data);
    REQUIRE(q != nullptr);
    REQUIRE(alloc.validate());
    REQUIRE(alloc.deallocate(q, 64));
}

TEST_CASE("core/allocator.h 空槽合并路径与亲和性隔离 / report 带校验", "[core][allocator][memory][validate]")
{
    asg::IntrusiveAllocator alloc;

    // 同池连续三块 → **乱序释放**，覆盖 standalone / 合并各分支，每步都要求结构自洽。
    void* a = alloc.allocate(64, asg::AllocatorAffinity::Nodes);
    void* b = alloc.allocate(128, asg::AllocatorAffinity::Nodes);
    void* c = alloc.allocate(64, asg::AllocatorAffinity::Nodes);
    REQUIRE(a != nullptr);
    REQUIRE(b != nullptr);
    REQUIRE(c != nullptr);
    REQUIRE(alloc.validate());

    REQUIRE(alloc.deallocate(b, 128)); // 中间先释放
    REQUIRE(alloc.validate());
    REQUIRE(alloc.deallocate(a, 64)); // 与前一个空槽相邻
    REQUIRE(alloc.validate());
    REQUIRE(alloc.deallocate(c, 64)); // 三块全空
    REQUIRE(alloc.validate());

    // 亲和性隔离：不同池各自建块，地址互不重叠。
    void* data_ptr = alloc.allocate(64, asg::AllocatorAffinity::Data);
    void* physics_ptr = alloc.allocate(64, asg::AllocatorAffinity::Physics);
    REQUIRE(data_ptr != nullptr);
    REQUIRE(physics_ptr != nullptr);
    REQUIRE(data_ptr != physics_ptr);
    REQUIRE(alloc.total_memory_size() > 0);
    REQUIRE(alloc.validate());

    // report() 顺带报出结构校验结果（P2 第 6 项：调试完备）。
    std::ostringstream oss;
    alloc.report(oss);
    REQUIRE(oss.str().find("validate() = OK") != std::string::npos);

    // 三口径的**结构恒等式**（2026-09-15 明确语义时一并钉住，见 `allocator.h` 的 total_*_size 注释）：
    // 三者同为用户空间口径 ⇒ 载荷 = 可用 + 已保留；此刻两种亲和性各有一块活分配 ⇒ 三项都非平凡。
    REQUIRE(alloc.total_memory_size() ==
            alloc.total_available_size() + alloc.total_reserved_size());

    REQUIRE(alloc.deallocate(data_ptr, 64));
    REQUIRE(alloc.deallocate(physics_ptr, 64));
    REQUIRE(alloc.validate());
}
