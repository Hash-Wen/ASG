#include <pls/core/objects.h>

#include <pls/io/input.h>
#include <pls/io/output.h>

namespace pls
{

Objects::Objects(size_t num_children) :
    children(num_children)
{
}

Objects::~Objects()
{
}

void Objects::traverse(Visitor& visitor)
{
    for (auto& child : children)
    {
        if (child) child->accept(visitor);
    }
}

void Objects::traverse(ConstVisitor& visitor) const
{
    for (const auto& child : children)
    {
        if (child) child->accept(visitor);
    }
}

void Objects::read(Input& input)
{
    Object::read(input);

    // readObjects/writeObjects 容器模板 PLS 已裁（08_io_mapping.md），用显式
    // 循环替代（与 Group::read/write 同构）。
    uint32_t count = 0;
    input.read_value<uint32_t>("child_count", count);
    children.resize(count);
    for (auto& child : children)
    {
        child = input.read_object<Object>("child");
    }
}

void Objects::write(Output& output) const
{
    Object::write(output);

    output.write_value<uint32_t>("child_count", static_cast<uint32_t>(children.size()));
    for (const auto& child : children)
    {
        output.write_object("child", child.get());
    }
}

const char* Objects::class_name() const noexcept
{
    return "pls::Objects";
}

} // namespace pls
