#include <asg/nodes/bound.h>

namespace asg
{

namespace
{
// 三态比较单个 double（NaN 视为相等，避免 compare 结果依赖未初始化值）。
int compare_double(double lhs, double rhs) noexcept
{
    if (lhs < rhs)
    {
        return -1;
    }
    if (rhs < lhs)
    {
        return 1;
    }
    return 0;
}

int compare_vec3(const dvec3& lhs, const dvec3& rhs) noexcept
{
    if (const int c = compare_double(lhs.x, rhs.x); c != 0)
    {
        return c;
    }
    if (const int c = compare_double(lhs.y, rhs.y); c != 0)
    {
        return c;
    }
    return compare_double(lhs.z, rhs.z);
}
} // namespace

Bound::~Bound() = default;

int Bound::compare(const Object& rhs) const
{
    const int base = Object::compare(rhs);
    if (base != 0)
    {
        return base;
    }
    const auto& other = static_cast<const Bound&>(rhs);
    if (const int c = compare_vec3(center, other.center); c != 0)
    {
        return c;
    }
    return compare_double(radius, other.radius);
}

// ---- SphereBound --------------------------------------------------------

SphereBound::~SphereBound() = default;

dbox SphereBound::aabb() const noexcept
{
    dbox box;
    const dvec3 extent{radius, radius, radius};
    box.min = dvec3{center.x - extent.x, center.y - extent.y, center.z - extent.z};
    box.max = dvec3{center.x + extent.x, center.y + extent.y, center.z + extent.z};
    return box;
}

ref_ptr<Object> SphereBound::clone(const CopyOp& copyop) const
{
    return Inherit<Bound, SphereBound>::create(*this, copyop);
}

const char* SphereBound::class_name() const noexcept
{
    return "asg::SphereBound";
}

int SphereBound::compare(const Object& rhs) const
{
    return Bound::compare(rhs);
}

// ---- BoxBound -----------------------------------------------------------

BoxBound::BoxBound(const dbox& b) : min(b.min), max(b.max)
{
    // 同步填好球视图（盒心 + 半对角线）：`radius` 必须 ≥ 0，否则 `valid()` 为假。
    center = dvec3{(b.min.x + b.max.x) * 0.5, (b.min.y + b.max.y) * 0.5, (b.min.z + b.max.z) * 0.5};
    const dvec3 half{(b.max.x - b.min.x) * 0.5, (b.max.y - b.min.y) * 0.5, (b.max.z - b.min.z) * 0.5};
    radius = length(half);
}

BoxBound::~BoxBound() = default;

dbox BoxBound::aabb() const noexcept
{
    dbox box;
    box.min = min;
    box.max = max;
    return box;
}

ref_ptr<Object> BoxBound::clone(const CopyOp& copyop) const
{
    return Inherit<Bound, BoxBound>::create(*this, copyop);
}

const char* BoxBound::class_name() const noexcept
{
    return "asg::BoxBound";
}

int BoxBound::compare(const Object& rhs) const
{
    const int base = Bound::compare(rhs);
    if (base != 0)
    {
        return base;
    }
    const auto& other = static_cast<const BoxBound&>(rhs);
    if (const int c = compare_vec3(min, other.min); c != 0)
    {
        return c;
    }
    return compare_vec3(max, other.max);
}

} // namespace asg
