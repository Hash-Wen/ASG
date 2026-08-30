#include <pls/nodes/node.h>

#include <pls/core/allocator.h>
#include <pls/core/copy_op.h>

namespace pls
{

Node::Node(const Node& rhs, const CopyOp& copyop) : Inherit<Object, Node>(rhs, copyop)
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
    return pls::allocate(count, AllocatorAffinity::Nodes);
}

void Node::operator delete(void* ptr)
{
    pls::deallocate(ptr);
}

const char* Node::class_name() const noexcept
{
    return "pls::Node";
}

} // namespace pls
