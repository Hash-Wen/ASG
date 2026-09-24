#include <asg/core/allocator.h>
#include <asg/core/intrusive_allocator.h>

namespace asg
{
// 全局分配器单例：默认使用 IntrusiveAllocator（侵入式块分配器，对照 VSG 行为），
// 可通过返回的引用替换为其他实现。
std::unique_ptr<Allocator>& Allocator::instance()
{
    static std::unique_ptr<Allocator> s_allocator = std::make_unique<IntrusiveAllocator>();
    return s_allocator;
}

// 便捷入口：从全局分配器分配 size 字节。
void* allocate(std::size_t size, AllocatorAffinity allocator_affinity)
{
    return Allocator::instance()->allocate(size, allocator_affinity);
}

// 便捷入口：归还 ptr 到全局分配器。
void deallocate(void* ptr, std::size_t size)
{
    Allocator::instance()->deallocate(ptr, size);
}

} // namespace asg
