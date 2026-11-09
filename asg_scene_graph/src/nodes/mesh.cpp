#include <asg/nodes/mesh.h>

#include <asg/io/input.h>
#include <asg/io/output.h>

namespace asg
{

Mesh::Mesh(std::size_t num_primitives) : primitives_(num_primitives)
{
}

Mesh::Mesh(const Mesh& rhs, const CopyOp& copyop)
    : Inherit<Node, Mesh>(rhs, copyop), primitives_(copyop(rhs.primitives_))
{
}

Mesh::~Mesh()
{
}

ref_ptr<Object> Mesh::clone(const CopyOp& copyop) const
{
    return Mesh::create(*this, copyop);
}

void Mesh::add_primitive(ref_ptr<Geometry> primitive)
{
    primitives_.push_back(std::move(primitive));
}

void Mesh::traverse(Visitor& visitor)
{
    for (auto& primitive : primitives_)
    {
        primitive->accept(visitor);
    }
}

void Mesh::traverse(ConstVisitor& visitor) const
{
    for (auto& primitive : primitives_)
    {
        primitive->accept(visitor);
    }
}

const char* Mesh::class_name() const noexcept
{
    return "asg::Mesh";
}

void Mesh::read(Input& input)
{
    Node::read(input);

    uint32_t count = 0;
    input.read_value<uint32_t>("primitive_count", count);
    primitives_.resize(count);
    for (auto& primitive : primitives_)
    {
        primitive = input.read_object<Geometry>("primitive");
    }
}

void Mesh::write(Output& output) const
{
    Node::write(output);

    output.write_value<uint32_t>("primitive_count", static_cast<uint32_t>(primitives_.size()));
    for (const auto& primitive : primitives_)
    {
        output.write_object("primitive", primitive.get());
    }
}

int Mesh::compare(const Object& rhs) const
{
    if (int r = Node::compare(rhs); r != 0)
    {
        return r;
    }

    const auto& other = static_cast<const Mesh&>(rhs);
    if (primitives_.size() != other.primitives_.size())
    {
        return primitives_.size() < other.primitives_.size() ? -1 : 1;
    }
    for (size_t i = 0; i < primitives_.size(); ++i)
    {
        const auto& a = primitives_[i];
        const auto& b = other.primitives_[i];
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
