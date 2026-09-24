#include <asg/core/intrusive_allocator.h>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <iostream>
#include <new>
#include <set>
#include <string>

namespace asg
{
namespace
{
// 调试开关：置 1 时输出分配/释放追踪与结构校验（对照 VSG 的 DEBUG_ALLOCATOR）。
constexpr bool debug_allocator = false;

// 亲和性枚举 → 名字（MemoryBlocks 命名与 report 输出用）。
const char* affinity_name(AllocatorAffinity affinity)
{
    switch (affinity)
    {
    case AllocatorAffinity::Objects: return "Objects";
    case AllocatorAffinity::Data: return "Data";
    case AllocatorAffinity::Nodes: return "Nodes";
    case AllocatorAffinity::Physics: return "Physics";
    default: return "Unknown";
    }
}
} // namespace

// ===========================================================================
// MemoryBlock：单个连续内存块
// ===========================================================================

IntrusiveAllocator::MemoryBlock::MemoryBlock(const std::string& name, size_t block_size, size_t alignment) :
    name_(name),
    alignment_(alignment),
    block_size_(block_size)
{
    // 对齐至少是 Element 大小（4 字节），保证槽位对齐。
    alignment_ = std::max(alignment_, sizeof(Element));
    element_alignment_ = static_cast<Element::Index>(alignment_ / sizeof(Element));

    // 整块内存按 max_align_t 与 16 字节中较大者对齐，满足任意类型放置。
    block_alignment_ = std::max(alignment_, alignof(std::max_align_t));
    block_alignment_ = std::max(block_alignment_, size_t{16});

    // 块大小向上取整到对齐倍数。
    block_size_ = ((block_size_ + alignment_ - 1) / alignment_) * alignment_;

    memory_ = static_cast<Element*>(operator new(block_size_, std::align_val_t{block_alignment_}));
    memory_end_ = memory_ + block_size_ / sizeof(Element);
    capacity_ = static_cast<Element::Index>(block_size_ / alignment_);
    first_slot_ = static_cast<Element::Index>(((1 + element_alignment_) / element_alignment_) * element_alignment_ - 1);

    // 初始化自由链表，覆盖整个缓冲区：槽位从 first_slot_ 开始按最大槽位尺寸
    // (1<<15) 切段，每段即一个空闲槽位；位置 0 预留做自由链表的哨兵。
    free_lists_.emplace_back();
    FreeList& free_list = free_lists_.front();
    free_list.count_ = 0;
    free_list.head_ = first_slot_;
    maximum_allocation_size_ = compute_maximum_allocation_size(block_size_, alignment_);

    memory_[0].index_ = 0; // 哨兵

    Element::Index previous_position = 0; // 0 标记自由链表的起点
    Element::Index position = first_slot_;
    for (; position < capacity_;)
    {
        Element::Index aligned_start = ((position + (1 << 15)) / element_alignment_) * element_alignment_;
        Element::Index next_position = std::min(aligned_start - 1, capacity_);

        memory_[position] = Element{(previous_position == 0) ? 0 : (position - previous_position), next_position - position, 1};
        memory_[position + 1].index_ = static_cast<Element::Index>(previous_position);
        memory_[position + 2].index_ = static_cast<Element::Index>((next_position < capacity_) ? next_position : 0);
        previous_position = position;
        position = next_position;
        ++free_list.count_;
    }

    if constexpr (debug_allocator)
    {
        std::cout << "MemoryBlock(" << block_size << ", " << alignment << ") blockSize=" << block_size_
                  << " capacity=" << capacity_ << " firstSlot=" << first_slot_
                  << " reserved=" << total_reserved_size() << " available=" << total_available_size() << std::endl;
        report(std::cout);
    }
}

IntrusiveAllocator::MemoryBlock::~MemoryBlock()
{
    operator delete(memory_, std::align_val_t{block_alignment_});
}

bool IntrusiveAllocator::MemoryBlock::has_free_slots(size_t size) const
{
    if (size > maximum_allocation_size_) return false;

    for (const auto& free_list : free_lists_)
    {
        if (free_list.count_ > 0) return true;
    }
    return false;
}

void* IntrusiveAllocator::MemoryBlock::allocate(std::size_t size)
{
    if constexpr (debug_allocator)
    {
        if (!validate()) std::cout << "ERROR before MemoryBlock::allocate(" << size << ") " << this << std::endl;
    }

    // 超过块内最大分配尺寸，返回 nullptr 交由上层走大分配路径。
    if (size > maximum_allocation_size_) return nullptr;

    constexpr size_t minimumNumElementsInSlot = 3;

    for (auto& free_list : free_lists_)
    {
        if (free_list.count_ == 0) continue;

        Element::Index free_position = free_list.head_;
        while (free_position != 0)
        {
            auto& slot = memory_[free_position];
            if (slot.status_ != 1)
            {
                // VSG 原为 throw，asg 禁用异常：断言 + 中止本次分配。
                assert(!"allocated slot found in freeList");
                return nullptr;
            }

            Element::Index previous_free_position = memory_[free_position + 1].index_;
            Element::Index next_free_position = memory_[free_position + 2].index_;

            size_t slot_space = static_cast<size_t>(slot.next_);
            if (slot.next_ == 0)
            {
                std::cerr << "Warn: MemoryBlock::allocate(" << size << ") slot = { " << static_cast<uint16_t>(slot.previous_)
                          << ", " << static_cast<uint16_t>(slot.next_) << ", " << static_cast<uint16_t>(slot.status_) << " }" << std::endl;
            }

            Element::Index next_position = free_position + static_cast<Element::Index>(slot_space);
            size_t slot_size = sizeof(Element) * (slot_space - 1);

            if (size <= slot_size)
            {
                // 槽位足够容纳 size 字节，进行分配。
                size_t num_elements_to_be_used = std::max((size + sizeof(Element) - 1) / sizeof(Element), minimumNumElementsInSlot);
                Element::Index next_aligned_start = static_cast<Element::Index>(((free_position + 1 + num_elements_to_be_used + element_alignment_) / element_alignment_) * element_alignment_);
                Element::Index minimum_aligned_end = next_aligned_start + static_cast<Element::Index>(minimumNumElementsInSlot);

                if constexpr (debug_allocator)
                {
                    std::cout << "allocating size=" << size << " freePosition=" << free_position << " nextPosition=" << next_position
                              << " nextAlignedStart=" << next_aligned_start << " minimumAlignedEnd=" << minimum_aligned_end << std::endl;
                }

                if (minimum_aligned_end < next_position)
                {
                    // 槽位空间充足，可分裂：剩余部分形成新空闲槽位。
                    Element::Index new_slot_position = next_aligned_start - 1;
                    slot.next_ = static_cast<Element::Offset>(new_slot_position - free_position);

                    // 新槽位插入自由链表（替代当前槽位的位置）。
                    auto& new_slot = memory_[new_slot_position] = Element(slot.next_, static_cast<Element::Offset>(next_position - new_slot_position), 1);
                    memory_[new_slot_position + 1].index_ = previous_free_position;
                    memory_[new_slot_position + 2].index_ = next_free_position;

                    if (previous_free_position != 0)
                    {
                        // 更新前驱自由槽位的 next 索引指向新槽位。
                        memory_[previous_free_position + 2].index_ = new_slot_position;
                    }
                    if (next_free_position != 0)
                    {
                        // 更新后继自由槽位的 previous 索引指向新槽位。
                        memory_[next_free_position + 1].index_ = new_slot_position;
                    }
                    if (next_position < capacity_)
                    {
                        auto& next_slot = memory_[next_position];
                        next_slot.previous_ = new_slot.next_;
                    }
                    if (free_position == free_list.head_)
                    {
                        // 槽位原本是链表头，分裂后头移向新槽位。
                        free_list.head_ = new_slot_position;
                    }
                }
                else
                {
                    // 槽位几乎被用尽，无法分裂：从自由链表移除整个槽位。
                    if (previous_free_position != 0)
                    {
                        memory_[previous_free_position + 2].index_ = next_free_position;
                    }
                    if (next_free_position != 0)
                    {
                        memory_[next_free_position + 1].index_ = previous_free_position;
                    }
                    if (free_position == free_list.head_)
                    {
                        free_list.head_ = next_free_position;
                    }
                    --free_list.count_; // 链表少了一个空闲槽位
                }

                slot.status_ = 0; // 标记槽位为已分配

                if constexpr (debug_allocator)
                {
                    std::cout << "allocate(" << size << ") " << this << " -> " << &memory_[free_position + 1] << " freePosition=" << free_position;
                    if (validate()) std::cout << std::endl;
                    else std::cout << " ERROR detected" << std::endl;
                }

                // 用户内存从槽位后一个 Element 开始（槽位本身是记账）。
                return &memory_[free_position + 1];
            }

            free_position = next_free_position;
        }
    }

    if constexpr (debug_allocator)
    {
        std::cout << "MemoryBlock::allocate(" << size << ") " << this << " No space found" << std::endl;
    }

    return nullptr;
}

void IntrusiveAllocator::MemoryBlock::SlotTester::record_slot(size_t position, const std::string& name)
{
    if (mem_[position].status_ == 0)
        elements_.push_back(Entry{name, position, mem_[position], 0, 0});
    else
        elements_.push_back(Entry{name, position, mem_[position], mem_[position + 1].index_, mem_[position + 2].index_});
}

void IntrusiveAllocator::MemoryBlock::SlotTester::report(std::ostream& out)
{
    out << "head = " << head_ << std::endl;
    for (const auto& entry : elements_)
    {
        out << "    " << entry.name_ << ", pos = " << entry.position_ << " slot { " << entry.slot_.previous_ << ", "
            << entry.slot_.next_ << ", " << static_cast<uint16_t>(entry.slot_.status_) << " } ";
        if (entry.slot_.status_ != 0)
            out << " previous free = " << entry.previous_free_ << ",  next free = " << entry.next_free_ << std::endl;
        else
            out << std::endl;
    }
}

bool IntrusiveAllocator::MemoryBlock::deallocate(void* ptr, std::size_t /*size*/)
{
    if (is_within(ptr))
    {
        auto& free_list = free_lists_.front();
        size_t max_size = 1 + maximum_allocation_size_ / sizeof(Element);

        // 槽位链命名约定：
        //   PP/P/C/N/NN：被释放槽位 C 及前后相邻槽位（按内存顺序）
        //   PPF/PNF/NPF/NNF：自由链表中相关槽位的 previous/next 索引
        // 目标是把 C 与相邻空闲槽位合并，维持空闲链表的双向一致。

        Element::Index C = static_cast<Element::Index>(static_cast<Element*>(ptr) - memory_) - 1;
        auto& slot = memory_[C];

        if constexpr (debug_allocator)
        {
            if (validate())
            {
                std::cout << "deallocate(" << ptr << ") " << this << " C=" << C << " slot={" << slot.previous_ << ", "
                          << slot.next_ << ", " << static_cast<uint32_t>(slot.status_) << "}" << std::endl;
            }
            else
            {
                std::cout << "ERROR before deallocate(" << ptr << ") " << this << std::endl;
            }
        }

        if (slot.next_ == 0)
        {
            std::cerr << "Warn: deallocate(" << ptr << ") C=" << C << " slot={" << slot.previous_ << ", " << slot.next_
                      << ", " << slot.status_ << "}" << std::endl;
            assert(!"slot.next == 0");
            return false;
        }

        if (slot.status_ != 0)
        {
            std::cerr << "Warn: deallocate(" << ptr << ") C=" << C << " attempt to deallocate available slot, slot={"
                      << slot.previous_ << ", " << slot.next_ << ", " << slot.status_ << "}" << std::endl;
            assert(!"attempt to deallocate already available slot");
            return false;
        }

        // 计算前后相邻槽位的位置。
        Element::Index P = (slot.previous_ > 0) ? (C - static_cast<Element::Index>(slot.previous_)) : 0;
        Element::Index N = C + static_cast<Element::Index>(slot.next_);
        if (N >= capacity_) N = 0;

        // 收集 P 在自由链表中的前驱/后继。
        Element::Index PPF = 0;
        Element::Index PNF = 0;
        if (P != 0 && memory_[P].status_ != 0)
        {
            PPF = memory_[P + 1].index_;
            PNF = memory_[P + 2].index_;
        }

        // 收集 N 及 N 在自由链表中的前驱/后继。
        Element::Index NN = 0;
        Element::Index NPF = 0;
        Element::Index NNF = 0;
        if (N != 0)
        {
            NN = N + static_cast<Element::Index>(memory_[N].next_);
            if (NN >= capacity_) NN = 0;
            if (memory_[N].status_ != 0)
            {
                NPF = memory_[N + 1].index_;
                NNF = memory_[N + 2].index_;
            }
        }

        // P、C、N 三者合并（P 与 N 均空闲且连成一片）。
        auto merge_pcn = [&]() -> void {
            memory_[P].next_ += memory_[C].next_ + memory_[N].next_;
            if (NN != 0) memory_[NN].previous_ = memory_[P].next_;

            // 更新自由链表：P 与 N 在链表中的连接关系有 3 种情形。
            if (PNF == N) // 情形 1：链表顺序与内存顺序一致（P→N 相邻）
            {
                memory_[P + 2].index_ = NNF;
                if (NNF != 0) memory_[NNF + 1].index_ = P;
            }
            else if (PPF == N) // 情形 2：链表顺序与内存顺序相反（N→P 相邻）
            {
                if (free_list.head_ == N)
                {
                    free_list.head_ = P;
                    memory_[P + 1].index_ = 0;
                }
                else
                {
                    memory_[P + 1].index_ = NPF;
                    if (NPF != 0) memory_[NPF + 2].index_ = P;
                }
            }
            else // 情形 3：P 与 N 在链表中不相连
            {
                if (NPF != 0) memory_[NPF + 2].index_ = NNF;
                if (NNF != 0) memory_[NNF + 1].index_ = NPF;
                if (free_list.head_ == N) free_list.head_ = NNF;
            }

            --free_list.count_; // N 不再是独立空闲槽位

            if constexpr (debug_allocator)
            {
                if (!validate()) std::cout << "ERROR after mergePCN() deallocate(" << ptr << ") " << this << std::endl;
            }
        };

        // P 与 C 两两合并（P 空闲，N 不空闲）。
        auto merge_pc = [&]() -> void {
            memory_[P].next_ += memory_[C].next_;
            if (N != 0) memory_[N].previous_ = memory_[P].next_;
            // 自由链表无需改动（P 位置与链表状态不变）。
            if constexpr (debug_allocator)
            {
                if (!validate()) std::cout << "ERROR after mergePC() deallocate(" << ptr << ") " << this << std::endl;
            }
        };

        // C 与 N 两两合并（N 空闲，P 不空闲）。
        auto merge_cn = [&]() -> void {
            memory_[C].status_ = 1;
            memory_[C].next_ += memory_[N].next_;
            if (NN != 0) memory_[NN].previous_ = memory_[C].next_;

            // C 取代 N 在自由链表中的位置。
            if (NPF != 0) memory_[NPF + 2].index_ = C;
            if (NNF != 0) memory_[NNF + 1].index_ = C;
            memory_[C + 1].index_ = NPF;
            memory_[C + 2].index_ = NNF;
            if (free_list.head_ == N) free_list.head_ = C; // N 若是链表头，头改为 C

            if constexpr (debug_allocator)
            {
                if (!validate()) std::cout << "ERROR after mergeCN() deallocate(" << ptr << ") " << this << std::endl;
            }
        };

        // C 独立插入自由链表头（前后均无空闲槽位可合并）。
        auto standalone = [&]() -> void {
            memory_[C].status_ = 1;
            memory_[C + 1].index_ = 0;
            memory_[C + 2].index_ = free_list.head_;
            if (free_list.head_ != 0)
            {
                memory_[free_list.head_ + 1].index_ = C; // 旧头的前驱指向 C
            }
            free_list.head_ = C;
            ++free_list.count_; // 链表多了一个空闲槽位

            if constexpr (debug_allocator)
            {
                if (!validate()) std::cout << "ERROR after standalone() deallocate(" << ptr << ") " << this << std::endl;
            }
        };

        // 按 P/N 的空闲状态与合并跨度选择合并策略。
        if (P != 0 && memory_[P].status_ != 0)
        {
            if (N != 0 && memory_[N].status_ != 0)
            {
                if ((static_cast<size_t>(memory_[P].next_) + static_cast<size_t>(memory_[C].next_) + static_cast<size_t>(memory_[N].next_)) <= max_size)
                    merge_pcn();
                else if ((static_cast<size_t>(memory_[P].next_) + static_cast<size_t>(memory_[C].next_)) <= max_size)
                    merge_pc();
                else if ((static_cast<size_t>(memory_[C].next_) + static_cast<size_t>(memory_[N].next_)) <= max_size)
                    merge_cn();
                else
                    standalone();
            }
            else if ((static_cast<size_t>(memory_[P].next_) + static_cast<size_t>(memory_[C].next_)) <= max_size)
                merge_pc();
            else
                standalone();
        }
        else if (N != 0 && memory_[N].status_ != 0)
        {
            if (static_cast<size_t>(memory_[C].next_) + static_cast<size_t>(memory_[N].next_) <= max_size)
                merge_cn();
            else
                standalone();
        }
        else
        {
            standalone();
        }

        return true;
    }

    if constexpr (debug_allocator)
    {
        std::cout << "deallocate(" << ptr << ") OUTWITH block : " << this << std::endl;
    }

    return false;
}

void IntrusiveAllocator::MemoryBlock::report(std::ostream& out) const
{
    out << "MemoryBlock " << this << " " << name_ << std::endl;
    out << "    alignment = " << alignment_ << std::endl;
    out << "    blockAlignment = " << block_alignment_ << std::endl;
    out << "    blockSize = " << block_size_ << ", memory = " << static_cast<void*>(memory_) << std::endl;
    out << "    maximumAllocationSize = " << maximum_allocation_size_ << std::endl;
    out << "    firstSlot = " << first_slot_ << std::endl;
    out << "    totalAvailableSize = " << total_available_size() << std::endl;
    out << "    totalReservedSize = " << total_reserved_size() << std::endl;

    size_t position = first_slot_;
    while (position < capacity_)
    {
        const auto& slot = memory_[position];
        if (slot.status_ == 1)
        {
            out << "   memory[" << position << "] slot { " << slot.previous_ << ", " << slot.next_ << ", " << slot.status_
                << "}, " << memory_[position + 1].index_ << ", " << memory_[position + 2].index_ << std::endl;
        }
        else
        {
            out << "   memory[" << position << "] slot { " << slot.previous_ << ", " << slot.next_ << ", " << slot.status_ << "} " << std::endl;
        }

        position += slot.next_;
        if (slot.next_ == 0) break;
    }

    out << "   freeList.size() = " << free_lists_.size() << " { " << std::endl;
    for (const auto& free_list : free_lists_)
    {
        out << "   FreeList ( count = " << free_list.count_ << " , head = " << free_list.head_ << " ) {" << std::endl;

        size_t free_position = free_list.head_;
        while (free_position != 0 && free_position < capacity_)
        {
            const auto& slot = memory_[free_position];
            out << "      slot " << free_position << " { " << slot.previous_ << ", " << slot.next_ << ", " << slot.status_
                << " } previous = " << memory_[free_position + 1].index_ << ", next = " << memory_[free_position + 2].index_ << std::endl;
            free_position = memory_[free_position + 2].index_;
        }

        out << "   }" << std::endl;
    }
}

bool IntrusiveAllocator::MemoryBlock::validate() const
{
    size_t previous = 0;
    size_t position = first_slot_;

    std::set<size_t> allocated;
    std::set<size_t> available;

    while (position < capacity_)
    {
        const auto& slot = memory_[position];
        if (slot.previous_ > capacity_ || slot.next_ > capacity_)
        {
            std::cerr << "validate() " << this << " corrupted invalid position = " << position << ", slot = {" << slot.previous_
                      << ", " << slot.next_ << ", " << int(slot.status_) << "}" << std::endl;
            return false;
        }

        if (slot.status_ == 0)
            allocated.insert(position);
        else
            available.insert(position);

        if (slot.previous_ != 0)
        {
            if (slot.previous_ > position)
            {
                std::cerr << "validate() " << this << " slot.previous invalid position = " << position << ", slot = {"
                          << slot.previous_ << ", " << slot.next_ << ", " << int(slot.status_) << "}" << std::endl;
                return false;
            }
            size_t previous_position = position - slot.previous_;
            if (previous_position != previous)
            {
                std::cerr << "validate() " << this << " failed : previous slot = " << previous
                          << " doesn't match slot.previous, position = " << position << ", slot = {" << slot.previous_ << ", "
                          << slot.next_ << ", " << int(slot.status_) << "}" << std::endl;
                return false;
            }

            size_t previous_free = memory_[position + 1].index_;
            size_t next_free = memory_[position + 2].index_;
            if (previous_free == position || next_free == position)
            {
                std::cerr << "validate() " << this << " failed : slot's previous/nextFree points back to itself, position = "
                          << position << ", slot = {" << slot.previous_ << ", " << slot.next_ << ", " << int(slot.status_)
                          << "} previousFree = " << previous_free << ", nextFree = " << next_free << std::endl;
                return false;
            }
        }

        if (slot.next_ == 0)
        {
            std::cerr << "validate() " << this << " failed: position = " << position << " slot = {" << slot.previous_ << ", "
                      << slot.next_ << ", " << static_cast<uint8_t>(slot.status_) << "}" << std::endl;
            return false;
        }

        previous = position;
        position += slot.next_;
    }

    std::set<size_t> inFreeList;

    for (const auto& free_list : free_lists_)
    {
        size_t previous_position = 0;
        size_t free_position = free_list.head_;
        while (free_position != 0 && free_position < capacity_)
        {
            const auto& slot = memory_[free_position];

            inFreeList.insert(free_position);

            if (slot.status_ != 1)
            {
                std::cerr << "validate() " << this << " failed, non available slot in freeList, freePosition = " << free_position
                          << ", slot = {" << slot.previous_ << ", " << slot.next_ << ", " << static_cast<uint8_t>(slot.status_) << "}" << std::endl;
                return false;
            }

            if (memory_[free_position + 1].index_ != previous_position || memory_[free_position + 1].index_ == free_position)
            {
                std::cerr << "validate() " << this << " failed, free list inconsistent, head = " << free_list.head_
                          << ", previousPosition = " << previous_position << ", freePosition = " << free_position << ", slot = {"
                          << slot.previous_ << ", " << slot.next_ << ", " << static_cast<uint8_t>(slot.status_)
                          << "} previousFree = " << memory_[free_position + 1].index_ << ", nextFree = " << memory_[free_position + 2].index_ << std::endl;
                return false;
            }

            previous_position = free_position;
            free_position = memory_[free_position + 2].index_;
        }
    }

    if (available.size() != inFreeList.size())
    {
        std::cerr << "validate() " << this << " failed, Different number of entries in available and in freeList:  available.size() = "
                  << available.size() << ", inFreeList.size() = " << inFreeList.size() << std::endl;
        return false;
    }

    return true;
}

size_t IntrusiveAllocator::MemoryBlock::total_available_size() const
{
    size_t count = 0;
    size_t position = first_slot_;
    while (position < capacity_)
    {
        const auto& slot = memory_[position];
        position += slot.next_;
        if (slot.status_ != 0) count += slot.next_ - 1;
    }

    return count * sizeof(Element);
}

size_t IntrusiveAllocator::MemoryBlock::total_reserved_size() const
{
    size_t count = 0;
    size_t position = first_slot_;
    while (position < capacity_)
    {
        const auto& slot = memory_[position];
        position += slot.next_;
        if (slot.status_ == 0) count += slot.next_ - 1;
    }

    return count * sizeof(Element);
}

size_t IntrusiveAllocator::MemoryBlock::total_memory_size() const
{
    size_t count = 0;
    size_t position = first_slot_;
    while (position < capacity_)
    {
        const auto& slot = memory_[position];
        position += slot.next_;
        count += slot.next_ - 1;
    }

    return count * sizeof(Element);
}

// ===========================================================================
// MemoryBlocks：同亲和性的一组内存块（池）
// ===========================================================================

IntrusiveAllocator::MemoryBlocks::MemoryBlocks(IntrusiveAllocator* parent, const std::string& name, size_t block_size, size_t alignment) :
    parent_(parent),
    name_(name),
    alignment_(alignment),
    block_size_(block_size),
    maximum_allocation_size_(IntrusiveAllocator::MemoryBlock::compute_maximum_allocation_size(block_size, alignment))
{
}

IntrusiveAllocator::MemoryBlocks::~MemoryBlocks()
{
}

void* IntrusiveAllocator::MemoryBlocks::allocate(std::size_t size)
{
    // 优先使用已知有空闲空间的块。
    if (memory_block_with_space_)
    {
        auto ptr = memory_block_with_space_->allocate(size);
        if (ptr) return ptr;
    }

    size_t new_block_size = std::max(size, block_size_);
    // 逐个尝试其余块。
    for (auto& block : memory_blocks_)
    {
        if (block != memory_block_with_space_)
        {
            auto ptr = block->allocate(size);
            if (ptr)
            {
                memory_block_with_space_ = block;
                return ptr;
            }
        }
    }

    // 所有块均无空间，新建一块并登记到父分配器的块索引。
    auto new_block = std::make_shared<MemoryBlock>(name_, new_block_size, alignment_);
    if (parent_)
    {
        parent_->memory_blocks_[new_block->memory_] = new_block;
    }

    if (memory_blocks_.empty())
    {
        maximum_allocation_size_ = new_block->maximum_allocation_size_;
    }

    memory_block_with_space_ = new_block;
    memory_blocks_.push_back(new_block);

    return new_block->allocate(size);
}

void IntrusiveAllocator::MemoryBlocks::report(std::ostream& out) const
{
    out << "IntrusiveAllocator::MemoryBlocks::report() memoryBlocks.size() = " << memory_blocks_.size() << std::endl;
    for (auto& memory_block : memory_blocks_)
    {
        memory_block->report(out);
    }
}

bool IntrusiveAllocator::MemoryBlocks::validate() const
{
    bool valid = true;
    for (auto& memory_block : memory_blocks_)
    {
        valid = memory_block->validate() && valid;
    }
    return valid;
}

size_t IntrusiveAllocator::MemoryBlocks::delete_empty_memory_blocks()
{
    size_t total_memory_freed = 0;
    auto itr = memory_blocks_.begin();
    while (itr != memory_blocks_.end())
    {
        auto& block = *itr;
        // 已分配的字节数为 0 即为空块，释放之。
        if (block->total_reserved_size() == 0)
        {
            total_memory_freed += block->total_memory_size();
            if (block == memory_block_with_space_)
            {
                memory_block_with_space_ = nullptr; // 空块移除后，缓存指针失效
            }
            if (parent_ && parent_->memory_blocks_.count(block->memory_) > 0)
            {
                parent_->memory_blocks_.erase(block->memory_); // 从父分配器索引移除
            }
            itr = memory_blocks_.erase(itr);
        }
        else
        {
            ++itr;
        }
    }
    return total_memory_freed;
}

size_t IntrusiveAllocator::MemoryBlocks::total_available_size() const
{
    size_t size = 0;
    for (auto& memory_block : memory_blocks_)
    {
        size += memory_block->total_available_size();
    }
    return size;
}

size_t IntrusiveAllocator::MemoryBlocks::total_reserved_size() const
{
    size_t size = 0;
    for (auto& memory_block : memory_blocks_)
    {
        size += memory_block->total_reserved_size();
    }
    return size;
}

size_t IntrusiveAllocator::MemoryBlocks::total_memory_size() const
{
    size_t size = 0;
    for (auto& memory_block : memory_blocks_)
    {
        size += memory_block->total_memory_size();
    }
    return size;
}

// ===========================================================================
// IntrusiveAllocator：块分配器主体
// ===========================================================================

IntrusiveAllocator::IntrusiveAllocator(size_t default_alignment) :
    Allocator(default_alignment)
{
    // 为每种亲和性建立一个内存块池，块大小默认 512 KB。
    // （VSG 的 ALLOCATOR_AFFINITY_LAST == PHYSICS + 1，对应 AllocatorAffinity::Last。）
    allocator_memory_blocks_.reserve(static_cast<size_t>(AllocatorAffinity::Last));
    for (size_t i = 0; i < static_cast<size_t>(AllocatorAffinity::Last); ++i)
    {
        auto affinity = static_cast<AllocatorAffinity>(i);
        allocator_memory_blocks_.push_back(std::make_unique<MemoryBlocks>(
            this, std::string("MemoryBlocks_") + affinity_name(affinity), 512 * 1024, default_alignment_));
    }
}

IntrusiveAllocator::IntrusiveAllocator(std::unique_ptr<Allocator> nested_allocator, size_t default_alignment) :
    Allocator(std::move(nested_allocator), default_alignment)
{
    allocator_memory_blocks_.reserve(static_cast<size_t>(AllocatorAffinity::Last));
    for (size_t i = 0; i < static_cast<size_t>(AllocatorAffinity::Last); ++i)
    {
        auto affinity = static_cast<AllocatorAffinity>(i);
        allocator_memory_blocks_.push_back(std::make_unique<MemoryBlocks>(
            this, std::string("MemoryBlocks_") + affinity_name(affinity), 512 * 1024, default_alignment_));
    }
}

IntrusiveAllocator::~IntrusiveAllocator()
{
}

void IntrusiveAllocator::report(std::ostream& out) const
{
    std::scoped_lock lock(mutex_);

    out << "IntrusiveAllocator report" << std::endl;
    for (auto& memory_blocks : allocator_memory_blocks_)
    {
        memory_blocks->report(out);
    }

    out << "    largeAllocations.size() = " << large_allocations_.size() << std::endl;
    // 顺带报出结构一致性（2026-09-15 补；族 4·调试完备）：report() 是**诊断调用**（低频），
    // 借这次只读遍历把"块索引损坏"从"事后崩溃"变成"当次报表可见"。
    // 放在持锁区内安全：validate() 是只读遍历、**不加锁**（见本文件 IntrusiveAllocator::validate）。
    out << "    validate() = " << (validate() ? "OK" : "FAILED") << std::endl;
}

void* IntrusiveAllocator::allocate(std::size_t size, AllocatorAffinity allocator_affinity)
{
    std::scoped_lock lock(mutex_);

    // VSG 原为 >（越界隐患），此处修正为 >=。
    if (allocator_affinity >= AllocatorAffinity::Last)
    {
        // 越界亲和性：退回对齐的 operator new，并按大分配登记以便释放。
        void* ptr = ::operator new(size, std::align_val_t{default_alignment_});
        large_allocations_[ptr] = std::make_pair(size, default_alignment_);
        return ptr;
    }

    auto& blocks = allocator_memory_blocks_[static_cast<size_t>(allocator_affinity)];
    auto ptr = blocks->allocate(size);

    // 超过块内最大分配尺寸（含超大分配）走大分配路径。
    if (ptr == nullptr && size > blocks->maximum_allocation_size_)
    {
        ptr = ::operator new(size, std::align_val_t{default_alignment_});
        large_allocations_[ptr] = std::make_pair(size, default_alignment_);
        return ptr;
    }

    return ptr;
}

bool IntrusiveAllocator::deallocate(void* ptr, std::size_t size)
{
    if (ptr == nullptr) return false;

    std::scoped_lock lock(mutex_);

    // 先查大分配表（超大分配直接释放）。
    auto large_itr = large_allocations_.find(ptr);
    if (large_itr != large_allocations_.end())
    {
        ::operator delete(ptr, std::align_val_t{large_itr->second.second});
        large_allocations_.erase(large_itr);
        return true;
    }

    // 按块内存起始地址二分定位所属块（上界）。
    auto itr = memory_blocks_.upper_bound(ptr);
    if (itr != memory_blocks_.end())
    {
        // 取第一个起始地址 > ptr 的块的前一个块；若 ptr 小于所有块，则取第一个块。
        if (itr != memory_blocks_.begin()) --itr;
        if (itr->second->deallocate(ptr, size)) return true;
    }
    else if (!memory_blocks_.empty())
    {
        // ptr 大于所有块的起始地址，尝试最后一个块。
        if (memory_blocks_.rbegin()->second->deallocate(ptr, size)) return true;
    }

    // 本分配器不拥有该指针：委托给嵌套分配器（若存在）。
    if (nested_allocator_) return nested_allocator_->deallocate(ptr, size);

    return false;
}

bool IntrusiveAllocator::validate() const
{
    bool valid = true;
    for (auto& memory_blocks : allocator_memory_blocks_)
    {
        valid = memory_blocks->validate() && valid;
    }
    return valid;
}

size_t IntrusiveAllocator::delete_empty_memory_blocks()
{
    size_t total_memory_freed = 0;
    for (auto& memory_blocks : allocator_memory_blocks_)
    {
        total_memory_freed += memory_blocks->delete_empty_memory_blocks();
    }
    return total_memory_freed;
}

size_t IntrusiveAllocator::total_available_size() const
{
    std::scoped_lock lock(mutex_);

    size_t size = 0;
    for (auto& memory_blocks : allocator_memory_blocks_)
    {
        size += memory_blocks->total_available_size();
    }
    return size;
}

size_t IntrusiveAllocator::total_reserved_size() const
{
    std::scoped_lock lock(mutex_);

    size_t size = 0;
    for (auto& memory_blocks : allocator_memory_blocks_)
    {
        size += memory_blocks->total_reserved_size();
    }
    return size;
}

size_t IntrusiveAllocator::total_memory_size() const
{
    std::scoped_lock lock(mutex_);

    size_t size = 0;
    for (auto& memory_blocks : allocator_memory_blocks_)
    {
        size += memory_blocks->total_memory_size();
    }
    return size;
}

void IntrusiveAllocator::set_block_size(AllocatorAffinity allocator_affinity, size_t block_size)
{
    if (allocator_affinity >= AllocatorAffinity::Last) return;

    // VSG 原用 vsg::make_string 拼名，asg 用 to_string 等价实现。
    std::string name = std::string("MemoryBlocks_") + affinity_name(allocator_affinity);
    allocator_memory_blocks_[static_cast<size_t>(allocator_affinity)] = std::make_unique<MemoryBlocks>(this, name, block_size, default_alignment_);
}

} // namespace asg
