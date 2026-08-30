#include <pls/nodes/group.h>

namespace pls
{

Group::Group(size_t num_children) : children_(num_children)
{
}

Group::Group(const Group& rhs, const CopyOp& copyop)
    : Inherit<Node, Group>(rhs, copyop), children_(copyop(rhs.children_))
{
}

Group::~Group()
{
}

ref_ptr<Object> Group::clone(const CopyOp& copyop) const
{
    return Group::create(*this, copyop);
}

void Group::add_child(ref_ptr<Node> child)
{
    children_.push_back(std::move(child));
}

void Group::traverse(Visitor& visitor)
{
    for (auto& child : children_)
    {
        child->accept(visitor);
    }
}

void Group::traverse(ConstVisitor& visitor) const
{
    for (auto& child : children_)
    {
        child->accept(visitor);
    }
}

const char* Group::class_name() const noexcept
{
    return "pls::Group";
}

} // namespace pls
