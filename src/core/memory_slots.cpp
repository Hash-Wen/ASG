#include <pls/core/memory_slots.h>

namespace pls
{

MemorySlots::MemorySlots(size_t available_memory_size, int tracking) :
    memory_tracking(tracking)
{
    insert_available_slot(0, available_memory_size);
    total_memory_size_ = available_memory_size;
}

MemorySlots::~MemorySlots()
{
    if (memory_tracking & CheckActions)
    {
        check();
    }
}

size_t MemorySlots::total_available_size() const
{
    size_t total_size = 0;
    for (const auto& [size, offset] : available_memory_)
    {
        total_size += size;
    }
    return total_size;
}

size_t MemorySlots::total_reserved_size() const
{
    size_t total_size = 0;
    for (const auto& [offset, size] : reserved_memory_)
    {
        total_size += size;
    }
    return total_size;
}

bool MemorySlots::check() const
{
    size_t available_size = 0;
    for (const auto& [offset, size] : offset_sizes_)
    {
        available_size += size;
    }

    size_t reserved_size = 0;
    for (const auto& [offset, size] : reserved_memory_)
    {
        reserved_size += size;
    }

    return (available_size + reserved_size) == total_memory_size_;
}

void MemorySlots::insert_available_slot(size_t offset, size_t size)
{
    offset_sizes_.emplace(offset, size);
    available_memory_.emplace(size, offset);
}

void MemorySlots::remove_available_slot(size_t offset, size_t size)
{
    offset_sizes_.erase(offset);
    auto end = available_memory_.upper_bound(size);
    for (auto itr = available_memory_.lower_bound(size); itr != end; ++itr)
    {
        if (itr->second == offset)
        {
            available_memory_.erase(itr);
            break;
        }
    }
}

MemorySlots::OptionalOffset MemorySlots::reserve(size_t size, size_t alignment)
{
    if (full()) return OptionalOffset(false, 0);

    // first-fit：从空闲槽表中找第一个 size ≥ 所需的空间。
    auto itr = available_memory_.lower_bound(size);
    while (itr != available_memory_.end())
    {
        size_t slot_size = itr->first;
        size_t slot_start = itr->second;
        size_t slot_end = slot_start + slot_size;
        size_t aligned_start = ((slot_start + alignment - 1) / alignment) * alignment;
        size_t aligned_end = aligned_start + size;
        if (aligned_end <= slot_end) // 槽足够容纳对齐后的预留块
        {
            remove_available_slot(slot_start, slot_size);

            // 对齐导致的槽前空隙与预留块后的槽尾均重新插入为空闲槽。
            if (slot_start < aligned_start)
            {
                insert_available_slot(slot_start, aligned_start - slot_start);
            }
            if (aligned_end < slot_end)
            {
                insert_available_slot(aligned_end, slot_end - aligned_end);
            }

            reserved_memory_.emplace(aligned_start, size);

            if (memory_tracking & CheckActions) check();

            return {true, aligned_start};
        }
        else // 槽不够大，继续查下一个更大的空闲槽
        {
            ++itr;
        }
    }

    if (memory_tracking & CheckActions) check();

    return {false, 0};
}

bool MemorySlots::release(size_t offset, size_t size)
{
    auto itr = reserved_memory_.find(offset);
    if (itr == reserved_memory_.end())
    {
        // 该偏移不在预留块表中（重复归还 / 非法偏移）。
        return false;
    }

    if (size != itr->second)
    {
        size = itr->second;
    }

    reserved_memory_.erase(itr);

    if (offset_sizes_.empty())
    {
        insert_available_slot(offset, size);

        if (memory_tracking & CheckActions) check();

        return true;
    }

    size_t slot_start = offset;
    size_t slot_end = offset + size;

    // 与相邻空闲槽合并：先看紧邻的前一槽是否以 slot_start 结尾，再看
    // 紧邻的下一槽是否从 slot_end 开始（_offsetSizes 按 offset 有序）。
    auto next_slot_itr = offset_sizes_.lower_bound(slot_start);
    if (next_slot_itr != offset_sizes_.end())
    {
        if (next_slot_itr != offset_sizes_.begin())
        {
            auto prev_slot_itr = next_slot_itr;
            --prev_slot_itr;

            size_t prev_slot_end = prev_slot_itr->first + prev_slot_itr->second;
            if (prev_slot_end == slot_start)
            {
                // 前一槽恰好邻接被归还块：并入。
                slot_start = prev_slot_itr->first;
                remove_available_slot(prev_slot_itr->first, prev_slot_itr->second);
            }
        }

        if (next_slot_itr->first == slot_end)
        {
            // 后一槽恰好从被归还块尾开始：并入。
            slot_end = next_slot_itr->first + next_slot_itr->second;
            remove_available_slot(next_slot_itr->first, next_slot_itr->second);
        }
    }
    else
    {
        // 被归还块位于全部空闲槽之后：只可能与最后一槽前向合并。
        auto prev_slot_itr = offset_sizes_.rbegin();
        size_t prev_slot_end = prev_slot_itr->first + prev_slot_itr->second;
        if (prev_slot_end == slot_start)
        {
            slot_start = prev_slot_itr->first;
            remove_available_slot(prev_slot_itr->first, prev_slot_itr->second);
        }
    }

    insert_available_slot(slot_start, slot_end - slot_start);

    if (memory_tracking & CheckActions) check();

    return true;
}

} // namespace pls
