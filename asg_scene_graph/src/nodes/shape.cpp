#include <asg/nodes/shape.h>

#include <asg/io/input.h>
#include <asg/io/output.h>

namespace asg
{

namespace
{
// float 三态比较（0 相等 / -1 / +1），与 Material 的 compare_float 同语义。
int compare_float(float a, float b)
{
    return a == b ? 0 : (a < b ? -1 : 1);
}

// vec3 逐分量三态比较（按 x → y → z 顺序）。
int compare_vec3(const vec3& a, const vec3& b)
{
    if (a.x != b.x) return a.x < b.x ? -1 : 1;
    if (a.y != b.y) return a.y < b.y ? -1 : 1;
    if (a.z != b.z) return a.z < b.z ? -1 : 1;
    return 0;
}
} // namespace

// --- Shape（抽象基类） ------------------------------------------------------

Shape::~Shape()
{
}

// --- BoxShape ---------------------------------------------------------------

BoxShape::BoxShape(const BoxShape& rhs, const CopyOp& copyop)
    : Inherit<Shape, BoxShape>(rhs, copyop), size(rhs.size), center(rhs.center)
{
}

BoxShape::~BoxShape()
{
}

ref_ptr<Object> BoxShape::clone(const CopyOp& copyop) const
{
    return BoxShape::create(*this, copyop);
}

const char* BoxShape::class_name() const noexcept
{
    return "asg::BoxShape";
}

void BoxShape::read(Input& input)
{
    Object::read(input);
    input.read_value<float>("size.x", size.x);
    input.read_value<float>("size.y", size.y);
    input.read_value<float>("size.z", size.z);
    input.read_value<float>("center.x", center.x);
    input.read_value<float>("center.y", center.y);
    input.read_value<float>("center.z", center.z);
}

void BoxShape::write(Output& output) const
{
    Object::write(output);
    output.write_value<float>("size.x", size.x);
    output.write_value<float>("size.y", size.y);
    output.write_value<float>("size.z", size.z);
    output.write_value<float>("center.x", center.x);
    output.write_value<float>("center.y", center.y);
    output.write_value<float>("center.z", center.z);
}

int BoxShape::compare(const Object& rhs) const
{
    if (int r = Object::compare(rhs); r != 0)
    {
        return r;
    }
    const auto& other = static_cast<const BoxShape&>(rhs);
    if (int r = compare_vec3(size, other.size); r != 0)
    {
        return r;
    }
    return compare_vec3(center, other.center);
}

// --- SphereShape ------------------------------------------------------------

SphereShape::SphereShape(const SphereShape& rhs, const CopyOp& copyop)
    : Inherit<Shape, SphereShape>(rhs, copyop), radius(rhs.radius)
{
}

SphereShape::~SphereShape()
{
}

ref_ptr<Object> SphereShape::clone(const CopyOp& copyop) const
{
    return SphereShape::create(*this, copyop);
}

const char* SphereShape::class_name() const noexcept
{
    return "asg::SphereShape";
}

void SphereShape::read(Input& input)
{
    Object::read(input);
    input.read_value<float>("radius", radius);
}

void SphereShape::write(Output& output) const
{
    Object::write(output);
    output.write_value<float>("radius", radius);
}

int SphereShape::compare(const Object& rhs) const
{
    if (int r = Object::compare(rhs); r != 0)
    {
        return r;
    }
    const auto& other = static_cast<const SphereShape&>(rhs);
    return compare_float(radius, other.radius);
}

// --- CapsuleShape -----------------------------------------------------------

CapsuleShape::CapsuleShape(const CapsuleShape& rhs, const CopyOp& copyop)
    : Inherit<Shape, CapsuleShape>(rhs, copyop),
      height(rhs.height),
      radius_bottom(rhs.radius_bottom),
      radius_top(rhs.radius_top)
{
}

CapsuleShape::~CapsuleShape()
{
}

ref_ptr<Object> CapsuleShape::clone(const CopyOp& copyop) const
{
    return CapsuleShape::create(*this, copyop);
}

const char* CapsuleShape::class_name() const noexcept
{
    return "asg::CapsuleShape";
}

void CapsuleShape::read(Input& input)
{
    Object::read(input);
    input.read_value<float>("height", height);
    input.read_value<float>("radius_bottom", radius_bottom);
    input.read_value<float>("radius_top", radius_top);
}

void CapsuleShape::write(Output& output) const
{
    Object::write(output);
    output.write_value<float>("height", height);
    output.write_value<float>("radius_bottom", radius_bottom);
    output.write_value<float>("radius_top", radius_top);
}

int CapsuleShape::compare(const Object& rhs) const
{
    if (int r = Object::compare(rhs); r != 0)
    {
        return r;
    }
    const auto& other = static_cast<const CapsuleShape&>(rhs);
    if (int r = compare_float(height, other.height); r != 0)
    {
        return r;
    }
    if (int r = compare_float(radius_bottom, other.radius_bottom); r != 0)
    {
        return r;
    }
    return compare_float(radius_top, other.radius_top);
}

// --- CylinderShape ----------------------------------------------------------

CylinderShape::CylinderShape(const CylinderShape& rhs, const CopyOp& copyop)
    : Inherit<Shape, CylinderShape>(rhs, copyop),
      height(rhs.height),
      radius_bottom(rhs.radius_bottom),
      radius_top(rhs.radius_top)
{
}

CylinderShape::~CylinderShape()
{
}

ref_ptr<Object> CylinderShape::clone(const CopyOp& copyop) const
{
    return CylinderShape::create(*this, copyop);
}

const char* CylinderShape::class_name() const noexcept
{
    return "asg::CylinderShape";
}

void CylinderShape::read(Input& input)
{
    Object::read(input);
    input.read_value<float>("height", height);
    input.read_value<float>("radius_bottom", radius_bottom);
    input.read_value<float>("radius_top", radius_top);
}

void CylinderShape::write(Output& output) const
{
    Object::write(output);
    output.write_value<float>("height", height);
    output.write_value<float>("radius_bottom", radius_bottom);
    output.write_value<float>("radius_top", radius_top);
}

int CylinderShape::compare(const Object& rhs) const
{
    if (int r = Object::compare(rhs); r != 0)
    {
        return r;
    }
    const auto& other = static_cast<const CylinderShape&>(rhs);
    if (int r = compare_float(height, other.height); r != 0)
    {
        return r;
    }
    if (int r = compare_float(radius_bottom, other.radius_bottom); r != 0)
    {
        return r;
    }
    return compare_float(radius_top, other.radius_top);
}

// --- PlaneShape -------------------------------------------------------------

PlaneShape::PlaneShape(const PlaneShape& rhs, const CopyOp& copyop)
    : Inherit<Shape, PlaneShape>(rhs, copyop), size_x(rhs.size_x), size_z(rhs.size_z)
{
}

PlaneShape::~PlaneShape()
{
}

ref_ptr<Object> PlaneShape::clone(const CopyOp& copyop) const
{
    return PlaneShape::create(*this, copyop);
}

const char* PlaneShape::class_name() const noexcept
{
    return "asg::PlaneShape";
}

void PlaneShape::read(Input& input)
{
    Object::read(input);
    input.read_value<float>("size_x", size_x);
    input.read_value<float>("size_z", size_z);
}

void PlaneShape::write(Output& output) const
{
    Object::write(output);
    output.write_value<float>("size_x", size_x);
    output.write_value<float>("size_z", size_z);
}

int PlaneShape::compare(const Object& rhs) const
{
    if (int r = Object::compare(rhs); r != 0)
    {
        return r;
    }
    const auto& other = static_cast<const PlaneShape&>(rhs);
    if (int r = compare_float(size_x, other.size_x); r != 0)
    {
        return r;
    }
    return compare_float(size_z, other.size_z);
}

} // namespace asg
