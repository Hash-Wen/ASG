#pragma once

#include <pls/export.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <ostream>
#include <utility>

namespace pls
{
// ---------------------------------------------------------------------------
// 分配器类型标识：描述分配/释放策略。
// 对照 vsg::AllocatorType（VSG 为无作用域枚举，PLS 改为 enum class）。
// ---------------------------------------------------------------------------
enum class AllocatorType : uint8_t
{
    NoDelete = 0, // 不释放内存（用于静态/全局对象，避免删除）
    NewDelete,    // 使用 new/delete
    MallocFree,   // 使用 malloc/free
    VsgAllocator, // 使用 VSG 式块分配器（MemoryBlock 池，默认）
};

// ---------------------------------------------------------------------------
// 分配亲和性：按用途划分内存池，使同类型对象（节点、数据等）聚集在相邻
// 内存，提升场景图遍历的缓存命中率。对照 vsg::AllocatorAffinity。
// ---------------------------------------------------------------------------
enum class AllocatorAffinity : uint32_t
{
    Objects, // 普通对象
    Data,    // 大数据（顶点/索引缓冲等）
    Nodes,   // 场景图节点
    Physics, // 物理相关数据
    Last = Physics + 1, // 哨兵值：用于池数量/数组大小
};

// ---------------------------------------------------------------------------
// 可扩展分配器：负责场景图 CPU 内存的分配与释放。
// 抽象基类，具体策略由子类实现（块分配、诊断、转发等）。
// 对照 vsg::Allocator。
// ---------------------------------------------------------------------------
class PLS_API Allocator
{
public:
    // 以默认对齐字节数构造（默认 8 字节）。
    explicit Allocator(size_t default_alignment = 8) noexcept :
        default_alignment_(default_alignment) {}

    // 嵌套构造：转发给旧分配器管理其已分配的内存（替换分配器时使用）。
    explicit Allocator(std::unique_ptr<Allocator> nested_allocator, size_t default_alignment = 8) noexcept :
        default_alignment_(default_alignment), nested_allocator_(std::move(nested_allocator)) {}

    virtual ~Allocator() = default;

    // 进程级分配器单例：返回可替换的全局分配器。
    static std::unique_ptr<Allocator>& instance();

    // 从内存块池分配 size 字节；池空间不足时新建内存块。
    [[nodiscard]] virtual void* allocate(std::size_t size, AllocatorAffinity allocator_affinity = AllocatorAffinity::Objects) = 0;

    // 释放 ptr 指向的内存（size 供池记账），归还到池中。成功返回 true。
    virtual bool deallocate(void* ptr, std::size_t size) = 0;

    // 删除所有已空的内存块（释放闲置内存）。**返回释放掉的内存总字节数**
    //（= 各被删块的 `total_memory_size()` 之和；无空块则返回 0）。
    // ⚠️ 原注释误写"返回删除数量"——与 `IntrusiveAllocator` 的实现矛盾（2026-09-15 核对，
    //    实现见 `intrusive_allocator.cpp` 的 `MemoryBlocks::delete_empty_memory_blocks`：
    //    `total_memory_freed += block->total_memory_size()`）。
    virtual size_t delete_empty_memory_blocks() = 0;

    // ⚠️ 三个 `total_*_size()` 的口径（2026-09-15 核对后明确，原注释有误）：
    //   它们统计的是**用户空间**（各槽位 `next_ - 1` 个 Element），**不含每个槽位自己的 4 字节槽头**
    //   ⇒ 这是"**用户可用/已用载荷**"口径，**不是**真实内存足迹（真实足迹还要加上槽头与块对齐余量）。
    //   恒等式（由实现保证）：`total_memory_size() == total_available_size() + total_reserved_size()`。
    //   ⚠️ 且 `total_memory_size()` **随碎片度变化**：释放触发相邻空槽合并 ⇒ 槽数减少 ⇒ 被回收的槽头
    //   计入用户空间 ⇒ 该值会**变大**（实测同一块：释放前 262124 → 删空块返回 262128，差 4 = 一个 Element）。
    //   历史：原注释写"占用的总字节数（**含内部记账开销**）"，与实现不符 —— 处置见
    //   `docs/audit/core/core_todo_list.md`（P2 第 10 项，按"改注释 + 文档化"结案，**不改实现**）。

    // 所有内存块当前可用的总字节数（用户空间口径，见上）。
    [[nodiscard]] virtual size_t total_available_size() const = 0;

    // 所有内存块已保留（分配出去但未归还）的总字节数（用户空间口径，见上）。
    [[nodiscard]] virtual size_t total_reserved_size() const = 0;

    // 所有内存块的总载荷字节数（用户空间口径，见上；**非**真实内存足迹、且随碎片度变化）。
    [[nodiscard]] virtual size_t total_memory_size() const = 0;

    // 设置指定亲和性池的块大小（影响后续块分配）。
    virtual void set_block_size(AllocatorAffinity allocator_affinity, size_t block_size) = 0;

    // 向 out 输出各内存块的统计信息。
    virtual void report(std::ostream& out) const = 0;

protected:
    // 分配器类型标识，默认块分配器。
    AllocatorType allocator_type_ = AllocatorType::VsgAllocator;

    // 分配器内部互斥锁，供子类在并发分配/释放时保护块索引。
    mutable std::mutex mutex_;

    // 默认对齐字节数。
    size_t default_alignment_ = 8;

    // 嵌套分配器：分配器被替换时，旧分配器必须保留以管理其已分配的内存。
    std::unique_ptr<Allocator> nested_allocator_;
};

// ---------------------------------------------------------------------------
// 便捷自由函数：转发到 Allocator::instance()。
// 未安装分配器时由 instance() 内部默认实现兜底（对齐分配），
// 行为与 VSG 的"使用 instance()，否则 malloc"语义一致。
// ---------------------------------------------------------------------------
[[nodiscard]] PLS_API void* allocate(std::size_t size, AllocatorAffinity allocator_affinity = AllocatorAffinity::Objects);
PLS_API void deallocate(void* ptr, std::size_t size = 0);

// ---------------------------------------------------------------------------
// std 容器分配器适配器：让 std::vector 等容器按指定亲和性分配内存，
// 与场景图对象共用内存池。对照 vsg::allocator_affinity_adapter。
// ---------------------------------------------------------------------------
template<typename T, AllocatorAffinity A>
struct allocator_affinity_adapter
{
    using value_type = T;

    allocator_affinity_adapter() = default;

    // 跨类型转换构造（std::allocator 惯例）。
    template<class U>
    explicit constexpr allocator_affinity_adapter(const allocator_affinity_adapter<U, A>&) noexcept {}

    // rebind 支持（std::allocator_traits 惯例）。
    template<class U>
    struct rebind
    {
        using other = allocator_affinity_adapter<U, A>;
    };

    // 分配 n 个 T 大小的内存，按亲和性 A 分池。
    [[nodiscard]] static value_type* allocate(std::size_t n)
    {
        return static_cast<value_type*>(pls::allocate(n * sizeof(value_type), A));
    }

    // 释放 n 个 T 大小的内存。
    static void deallocate(value_type* ptr, std::size_t n)
    {
        pls::deallocate(ptr, n * sizeof(value_type));
    }
};

// 同亲和性的适配器视为等价（无状态分配器）。
template<class T, class U, AllocatorAffinity A>
bool operator==(const allocator_affinity_adapter<T, A>&, const allocator_affinity_adapter<U, A>&)
{
    return true;
}

template<class T, class U, AllocatorAffinity A>
bool operator!=(const allocator_affinity_adapter<T, A>&, const allocator_affinity_adapter<U, A>&)
{
    return false;
}

// 四种亲和性的便捷别名。
template<typename T>
using allocator_affinity_objects = allocator_affinity_adapter<T, AllocatorAffinity::Objects>;
template<typename T>
using allocator_affinity_data = allocator_affinity_adapter<T, AllocatorAffinity::Data>;
template<typename T>
using allocator_affinity_nodes = allocator_affinity_adapter<T, AllocatorAffinity::Nodes>;
template<typename T>
using allocator_affinity_physics = allocator_affinity_adapter<T, AllocatorAffinity::Physics>;

} // namespace pls
