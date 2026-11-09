#include <asg/nodes/group.h>

#include <asg/io/input.h>
#include <asg/io/output.h>

namespace asg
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

void Group::set_child(std::size_t index, ref_ptr<Node> child)
{
    if (index < children_.size())
    {
        children_[index] = std::move(child);
    }
}

void Group::traverse(Visitor& visitor)
{
    for (auto& child : children_)
    {
        // ⚠️ 空占位合法：`PagedLOD` 的"待加载"级就是 nullptr（`DatabasePager` 回填前），
        // 遍历时必须跳过，否则空指针崩溃（`visitor` 侧 `accept` 不做判空）。
        if (child != nullptr)
        {
            child->accept(visitor);
        }
    }
}

void Group::traverse(ConstVisitor& visitor) const
{
    for (auto& child : children_)
    {
        if (child != nullptr)
        {
            child->accept(visitor);
        }
    }
}

const char* Group::class_name() const noexcept
{
    return "asg::Group";
}

void Group::read(Input& input)
{
    Node::read(input);

    // 子节点数量 + 逐个 child 对象（nullptr 子节点经预置 id=0 引用读写）。
    uint32_t count = 0;
    input.read_value<uint32_t>("child_count", count);
    children_.resize(count);
    for (auto& child : children_)
    {
        child = input.read_object<Node>("child");
    }
}

void Group::write(Output& output) const
{
    Node::write(output);

    output.write_value<uint32_t>("child_count", static_cast<uint32_t>(children_.size()));
    for (const auto& child : children_)
    {
        output.write_object("child", child.get());
    }
}

int Group::compare(const Object& rhs) const
{
    if (int r = Node::compare(rhs); r != 0)
    {
        return r;
    }

    // 类型与基类元数据相同（Node::compare 已保证）→ 比较子节点容器：
    // 数量优先，逐元素 ref_ptr 解引用递归内容比较（对齐 VSG
    // compare_pointer_container 的三态语义）。
    const auto& other = static_cast<const Group&>(rhs);
    if (children_.size() != other.children_.size())
    {
        return children_.size() < other.children_.size() ? -1 : 1;
    }
    for (size_t i = 0; i < children_.size(); ++i)
    {
        const auto& a = children_[i];
        const auto& b = other.children_[i];
        if (a.get() == b.get())
        {
            continue; // 同指针（含双空）
        }
        if (!a || !b)
        {
            return a ? 1 : -1; // 一空一非空
        }
        if (int r = a->compare(*b); r != 0)
        {
            return r;
        }
    }
    return 0;
}

} // namespace asg
