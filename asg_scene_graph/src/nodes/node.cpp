#include <asg/nodes/node.h>

#include <asg/core/allocator.h>
#include <asg/core/copy_op.h>

namespace asg
{

Node::Node(const Node& rhs, const CopyOp& copyop) : Inherit<Asset, Node>(rhs, copyop), mask_(rhs.mask_)
{
}

Node::~Node()
{
}

ref_ptr<Object> Node::clone(const CopyOp& copyop) const
{
    return Node::create(*this, copyop);
}

void* Node::operator new(std::size_t count)
{
    return asg::allocate(count, AllocatorAffinity::Nodes);
}

void Node::operator delete(void* ptr)
{
    asg::deallocate(ptr);
}

const char* Node::class_name() const noexcept
{
    return "asg::Node";
}

} // namespace asg
