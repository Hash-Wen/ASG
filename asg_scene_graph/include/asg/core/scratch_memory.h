#pragma once

#include <asg/core/inherit.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace asg
{

// ---------------------------------------------------------------------------
// ScratchMemory
//
// 临时内存 arena（参考 vsg::ScratchMemory 设计）：为渲染调用等场景提供一批
// 不需要析构的原始字节内存（如传给图形 API 的 C 结构数组）。按块链式增长，
// 空间不足时自动创建 next 块，用完整体 release 复用，避免反复 new/delete。
//
// 注意：buffer 用 new[]/delete[] 分配的是“原始字节内存”而非对象，不属于
// 规范中“业务逻辑禁止裸 new/delete”的范围；对象分配仍走 ref_ptr 体系。
// ---------------------------------------------------------------------------
class ScratchMemory : public Inherit<Object, ScratchMemory>
{
public:
    explicit ScratchMemory(std::size_t buffer_size)
        : size_(buffer_size), buffer_(new std::uint8_t[buffer_size]), ptr_(buffer_)
    {
    }

    ScratchMemory(const ScratchMemory&) = delete;
    ScratchMemory& operator=(const ScratchMemory&) = delete;

    // 分配 num 个 T 所需内存，指针按 sizeof(p) 对齐；当前块空间不足时链式
    // 向 next 申请。num == 0 返回 nullptr。
    template<typename T>
    T* allocate(std::size_t num = 1)
    {
        if (num == 0) return nullptr;

        std::size_t allocate_size = sizeof(T) * num;
        if ((ptr_ + allocate_size) <= (buffer_ + size_))
        {
            T* allocated_ptr = reinterpret_cast<T*>(ptr_);
            ptr_ = align(ptr_ + allocate_size);
            return allocated_ptr;
        }

        if (!next_) next_ = ScratchMemory::create(std::max(size_, allocate_size));
        return next_->allocate<T>(num);
    }

    // 重置分配指针到 buffer 起点，递归释放链上所有块，供复用。
    void release()
    {
        ptr_ = buffer_;
        if (next_) next_->release();
    }

    // 类名（完整名，同 Inherit 派生惯例；ScratchMemory 不可序列化，仅 RTTI 一致）。
    const char* class_name() const noexcept override { return "asg::ScratchMemory"; }

protected:
    ~ScratchMemory() override
    {
        delete[] buffer_;
    }

private:
    // 将指针对齐到 sizeof(p) 边界（原版以指针大小作为对齐值）。
    static std::uint8_t* align(std::uint8_t* p)
    {
        std::size_t alignment = sizeof(p);
        return reinterpret_cast<std::uint8_t*>(
            ((reinterpret_cast<std::size_t>(p) + alignment - 1) / alignment) * alignment);
    }

    std::size_t size_ = 0;
    std::uint8_t* buffer_ = nullptr;
    std::uint8_t* ptr_ = nullptr;
    ref_ptr<ScratchMemory> next_;
};

} // namespace asg
