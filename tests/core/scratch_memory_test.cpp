// ---------------------------------------------------------------------------
// 测 include/pls/core/scratch_memory.h（族 4 内存族补测，2026-09-04）。
// 覆盖：num==0 返回 nullptr、基本分配与可写、release 后复用同一起始指针、
// 超出当前块大小时链式增长（next 块）、返回指针按 sizeof(void*) 对齐。
// ---------------------------------------------------------------------------

#include <pls/core/scratch_memory.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

TEST_CASE("core/scratch_memory.h arena 分配与 release 复用", "[core][scratch_memory][memory]")
{
    auto sm = pls::ScratchMemory::create(64);

    // num == 0 → nullptr。
    REQUIRE(sm->allocate<int>(0) == nullptr);

    // 基本分配与可写（64 字节容量内）。
    int* a = sm->allocate<int>(8);
    REQUIRE(a != nullptr);
    a[0] = 1;
    a[7] = 8;
    float* f = sm->allocate<float>(2);
    REQUIRE(f != nullptr);
    *f = 2.5f;
    REQUIRE(a[0] == 1);
    REQUIRE(a[7] == 8);

    // release 后分配指针复位到 buffer 起点：再分配返回与最初分配同一地址。
    sm->release();
    int* after = sm->allocate<int>(1);
    REQUIRE(after == a); // a 是首次分配，即 buffer 起点
    sm->release();
    REQUIRE(sm->allocate<char>(1) != nullptr);
}

TEST_CASE("core/scratch_memory.h 链式增长与对齐", "[core][scratch_memory][memory]")
{
    // 块只有 16 字节，分配 256 字节跨块：自动创建 next。
    auto sm = pls::ScratchMemory::create(16);
    std::uint8_t* p = sm->allocate<std::uint8_t>(256);
    REQUIRE(p != nullptr);
    p[0] = 1;
    p[255] = 2;
    REQUIRE(p[0] == 1);
    REQUIRE(p[255] == 2);

    // 对齐：每次分配按 sizeof(void*) 边界。
    REQUIRE(reinterpret_cast<std::uintptr_t>(p) % sizeof(void*) == 0);
    int* i = sm->allocate<int>(1);
    REQUIRE(i != nullptr);
    REQUIRE(reinterpret_cast<std::uintptr_t>(i) % sizeof(void*) == 0);
}
