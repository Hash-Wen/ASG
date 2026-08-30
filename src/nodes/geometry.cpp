#include <pls/nodes/geometry.h>

#include <utility>

namespace pls
{

Geometry::Geometry(Vertices vertices) : vertices_(std::move(vertices))
{
}

Geometry::Geometry(const Geometry& rhs, const CopyOp& copyop)
    : Inherit<Node, Geometry>(rhs, copyop), vertices_(rhs.vertices_)
{
}

Geometry::~Geometry()
{
}

ref_ptr<Object> Geometry::clone(const CopyOp& copyop) const
{
    return Geometry::create(*this, copyop);
}

void Geometry::assign(Vertices vertices)
{
    vertices_ = std::move(vertices);
}

const char* Geometry::class_name() const noexcept
{
    return "pls::Geometry";
}

} // namespace pls
