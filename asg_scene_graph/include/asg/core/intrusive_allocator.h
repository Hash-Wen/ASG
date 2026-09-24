#pragma once

#include <asg/core/allocator.h>

#include <cstddef>
#include <cstdint>
#include <list>
#include <map>
#include <memory>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace asg
{
// ---------------------------------------------------------------------------
// 侵入式块分配器：Allocator 的默认实现（对照 vsg::IntrusiveAllocator）。
//
// 内存按固定大小块分配，块内用"位域双向链表 + 状态位"索引已分配/空闲槽位，
// 索引本身存放在用户内存所在的同一个块内（侵入式，故得名）。每块是一段
// 连续的 4 字节 Element 数组，Element 是位域 union：
//   - 作为槽位标记：previous(15bit) + next(15bit) + status(2bit)
//   - 作为自由链表节点：index(32bit)
//
// 分配按亲和性（AllocatorAffinity）分池，使节点、数据、普通对象分别聚集在
// 相邻内存，提升场景图遍历的缓存命中率。每次分配仅 4 字节记账开销，
// 最小占用 12 字节（3 个 Element：槽位 + 前后自由链表索引）。
// 块内最大分配为 (2^15-2)*4 字节，超过则退回对齐的 operator new/delete。
// ---------------------------------------------------------------------------
class ASG_API IntrusiveAllocator : public Allocator
{
public:
    // 以默认对齐（默认 8 字节）构造。
    explicit IntrusiveAllocator(size_t default_alignment = 8);
    // 嵌套构造：转发给旧分配器管理其已分配的内存（替换分配器时使用）。
    explicit IntrusiveAllocator(std::unique_ptr<Allocator> nested_allocator, size_t default_alignment = 8);

    ~IntrusiveAllocator() override;

    // 输出各亲和性内存块池的统计信息。
    void report(std::ostream& out) const override;

    // 从对应亲和性池分配 size 字节；池满则新建内存块，超大分配退回对齐 new。
    [[nodiscard]] void* allocate(std::size_t size, AllocatorAffinity allocator_affinity = AllocatorAffinity::Objects) override;

    // 释放 ptr 指向的内存（size 供记账，当前实现忽略）。成功返回 true。
    bool deallocate(void* ptr, std::size_t size) override;

    // 校验所有内存块内部结构一致性（调试用）。
    bool validate() const;

    // 删除所有已空的内存块，返回释放的可用字节数。
    size_t delete_empty_memory_blocks() override;
    // 三个 total_*_size() 的**口径与恒等式见基类 `Allocator` 的注释**（用户空间口径；不含每槽 4B 槽头；
    // `total_memory_size()` 随碎片度变化）。此处只列声明，避免两处注释漂移。
    // 所有内存块当前可用的总字节数。
    [[nodiscard]] size_t total_available_size() const override;
    // 所有内存块已保留（分配出去但未归还）的总字节数。
    [[nodiscard]] size_t total_reserved_size() const override;
    // 所有内存块的总载荷字节数（用户空间口径，见基类注释）。
    [[nodiscard]] size_t total_memory_size() const override;
    // 设置指定亲和性池的块大小（影响后续新块的分配）。
    void set_block_size(AllocatorAffinity allocator_affinity, size_t block_size) override;

protected:
    // -----------------------------------------------------------------------
    // 单个连续内存块：块内索引与用户数据共存。
    // -----------------------------------------------------------------------
    struct MemoryBlock
    {
        // 以 name 命名、块大小 block_size、对齐 alignment 构造；一次性分配整块内存。
        MemoryBlock(const std::string& name, size_t block_size, size_t alignment);
        virtual ~MemoryBlock();

        std::string name_;

        // 从本块分配 size 字节；空间不足返回 nullptr。
        void* allocate(std::size_t size);
        // 释放本块内的 ptr；ptr 不属于本块返回 false。
        bool deallocate(void* ptr, std::size_t size);

        void report(std::ostream& out) const;

        // 4 字节位域字：槽位标记与自由链表索引复用同一存储。
        struct Element
        {
            union
            {
                uint32_t index_; // 自由链表节点：索引

                struct
                {
                    unsigned int previous_ : 15; // 前一槽位距当前槽位的 Element 数
                    unsigned int next_ : 15;     // 下一槽位距当前槽位的 Element 数（0 表示块尾）
                    unsigned int status_ : 2;    // 0=已分配，1=可用（在自由链表中）
                };
            };

            using Offset = decltype(previous_);
            using Status = decltype(status_);
            using Index = decltype(index_);

            explicit Element(Index index) :
                index_(static_cast<Offset>(index)) {}

            Element(Offset previous, Offset next, Status status) :
                previous_(static_cast<Offset>(previous)),
                next_(static_cast<Offset>(next)),
                status_(status) {}

            Element() : index_(0) {}
            Element(const Element& rhs) : index_(rhs.index_) {}
            Element& operator=(const Element& rhs)
            {
                index_ = rhs.index_;
                return *this;
            }
        };

        // 自由链表头：count 为空闲槽位数量，head 为链表头位置。
        struct FreeList
        {
            Element::Index count_ = 0;
            Element::Index head_ = 0;
        };

        Element* memory_ = nullptr;      // 块内存起始（Element 数组）
        Element* memory_end_ = nullptr;  // 块内存结束

        size_t alignment_ = 8;             // 最小对齐 4（sizeof(Element)）
        size_t block_alignment_ = 16;      // 整块内存的对齐
        size_t block_size_ = 0;            // 块大小（向上取整到对齐倍数）
        size_t maximum_allocation_size_ = 0; // 块内可分配的最大字节数
        Element::Index element_alignment_ = 1; // alignment / sizeof(Element)
        Element::Index first_slot_ = 1;        // 第一个可用槽位位置
        Element::Index capacity_ = 0;          // 块内 Element 容量

        std::vector<FreeList> free_lists_;

        bool validate() const;

        // 是否还有能容纳 size 的空闲槽位（谓词，has_ 前缀）。
        bool has_free_slots(size_t size) const;

        // ptr 是否在本块内存范围内。
        inline bool is_within(const void* ptr) const { return memory_ <= ptr && ptr < memory_end_; }

        size_t total_available_size() const;
        size_t total_reserved_size() const;
        size_t total_memory_size() const;

        // 仅调试用：记录槽位链并输出（DEBUG_ALLOCATOR 开启时使用）。
        struct SlotTester
        {
            SlotTester(Element* mem, size_t head) :
                mem_(mem), head_(head) {}

            const Element* mem_ = nullptr;
            size_t head_ = 0;

            struct Entry
            {
                std::string name_;
                size_t position_;
                Element slot_;
                size_t previous_free_;
                size_t next_free_;
            };

            std::list<Entry> elements_;

            void record_slot(size_t position, const std::string& name);

            void report(std::ostream& out);
        };

        // 计算块内最大可分配大小：块大小减对齐，且不超过 (2^15-2) 个 Element。
        // （VSG 原拼写为 computeMaxiumAllocationSize，此处修正拼写。）
        static inline size_t compute_maximum_allocation_size(size_t block_size, size_t alignment)
        {
            return std::min(block_size - alignment, size_t((1 << 15) - 2) * sizeof(Element));
        }
    };

    // -----------------------------------------------------------------------
    // 同亲和性的一组内存块（池）：分配时优先使用有空闲空间的块。
    // -----------------------------------------------------------------------
    class MemoryBlocks
    {
    public:
        MemoryBlocks(IntrusiveAllocator* parent, const std::string& name, size_t block_size, size_t alignment);
        virtual ~MemoryBlocks();

        IntrusiveAllocator* parent_ = nullptr;
        std::string name_;
        size_t alignment_ = 8;
        size_t block_size_ = 0;
        size_t maximum_allocation_size_ = 0;
        std::vector<std::shared_ptr<MemoryBlock>> memory_blocks_;
        std::shared_ptr<MemoryBlock> memory_block_with_space_;

        void* allocate(std::size_t size);
        void report(std::ostream& out) const;
        bool validate() const;

        size_t delete_empty_memory_blocks();
        size_t total_available_size() const;
        size_t total_reserved_size() const;
        size_t total_memory_size() const;
    };

    // 各亲和性对应的内存块池（索引 = size_t(AllocatorAffinity)）。
    std::vector<std::unique_ptr<MemoryBlocks>> allocator_memory_blocks_;
    // 块内存起始地址 → 块（deallocate 时按地址定位所属块）。
    std::map<void*, std::shared_ptr<MemoryBlock>> memory_blocks_;
    // 超大分配（退回对齐 new）：地址 → (对齐, 大小)。
    std::map<void*, std::pair<size_t, size_t>> large_allocations_;
};

} // namespace asg
