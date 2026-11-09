#include <asg/nodes/lod.h>

#include <asg/io/input.h>
#include <asg/io/output.h>

#include <cmath>
#include <cstdint>

namespace asg
{

LOD::LOD(const LOD& rhs, const CopyOp& copyop)
    : Inherit<Group, LOD>(rhs, copyop),
      // 深拷贝：两个 LOD 共享同一个 `Bound` 时，将来做「变换后重算包围体」会互相污染。
      bound(rhs.bound != nullptr ? rhs.bound->clone(copyop).cast<Bound>() : nullptr),
      center_mode(rhs.center_mode),
      range_mode(rhs.range_mode),
      ranges(rhs.ranges)
{
}

LOD::~LOD() = default;

ref_ptr<Object> LOD::clone(const CopyOp& copyop) const
{
    return LOD::create(*this, copyop);
}

const char* LOD::class_name() const noexcept
{
    return "asg::LOD";
}

void LOD::add_child(ref_ptr<Node> node, float min_range, float max_range)
{
    Group::add_child(std::move(node));
    ranges.push_back(Range{min_range, max_range});
}

int LOD::select_child(const dvec3& eye, double screen_height, double fov_y) const
{
    if (ranges.size() != children().size())
    {
        return -1;
    }
    // 无包围体 ⇒ 无法判定距离 ⇒ 不选级（安全失败：`PagedLOD` 不加载、收集期走 fallback）。
    if (bound == nullptr || !bound->valid())
    {
        return -1;
    }

    const dvec3 center = bound->center;
    const double center_distance = length(eye - center);

    double metric = 0.0;
    if (range_mode == RangeMode::PixelSizeOnScreen)
    {
        // 像素尺寸模式：`radius / distance`（越近 ⇒ 越大），对齐 OSG
        // `CullStack::clampedPixelSize()`：屏幕上的像素直径 ≈ radius * screenHeight / (distance * tan(fov/2))。
        // ⚠️ 之前写成了 `distance / radius`（越远越大），方向反了 —— 若数据用这种模式，
        //    会导致「拉远反而加载更细的层」。
        const double radius = bound->radius;
        const double tan_half = std::tan(fov_y * 0.5);
        const double safe_distance = (center_distance > 1e-6) ? center_distance : 1e-6;
        metric = (radius > 1e-9 && tan_half > 1e-9)
                     ? (radius / safe_distance * screen_height / (2.0 * tan_half))
                     : 0.0;
    }
    else
    {
        // 距离模式：**球心距离**（与 OSG `PagedLOD::traverse` 的
        // `nv.getDistanceToViewPoint(getCenter(), true)` 一致）。
        // ⚠️ 曾用「到包围球表面的距离」（`center_distance - radius`），等价于把每个阈值整体
        //    抬高一个 radius：`d_eff = t + r = r(2^k + 1)` 恰好落在 k 与 k+1 之间 ⇒ **整体提前一级**，
        //    这是「同一距离下 osgviewer 到第 N 级、我们到第 N+1 级」的结构性原因。
        metric = center_distance;
    }

    for (std::size_t i = 0; i < ranges.size(); ++i)
    {
        const double lo = static_cast<double>(ranges[i].min_range);
        const double hi = static_cast<double>(ranges[i].max_range);
        if (metric >= lo && metric < hi)
        {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void LOD::read(Input& input)
{
    Group::read(input);

    std::uint32_t count = 0;
    input.read_value<std::uint32_t>("range_count", count);
    ranges.resize(count);
    for (auto& range : ranges)
    {
        input.read_value<float>("min_range", range.min_range);
        input.read_value<float>("max_range", range.max_range);
    }

    // 序列化格式**不变**（4 个标量，跨 ascii/binary 双端）：读完后材料化成 `SphereBound`。
    // ⇒ `Bound` 不需要 `read/write`，既有 `.asg` 文件与 golden 全部原样通过。
    // ⚠️ 代价：`BoxBound` 落盘会退化成球（当前 OSGB 只产 `SphereBound`，可接受）。
    dvec3 bound_center{};
    double bound_radius = -1.0;
    input.read_value<double>("bound_center_x", bound_center.x);
    input.read_value<double>("bound_center_y", bound_center.y);
    input.read_value<double>("bound_center_z", bound_center.z);
    input.read_value<double>("bound_radius", bound_radius);
    if (bound_radius >= 0.0)
    {
        dsphere s;
        s.center = bound_center;
        s.radius = bound_radius;
        bound = SphereBound::create(s);
    }
    else
    {
        bound = nullptr;
    }

    std::uint32_t center_mode_value = 0;
    input.read_value<std::uint32_t>("center_mode", center_mode_value);
    center_mode = static_cast<CenterMode>(center_mode_value);

    std::uint32_t range_mode_value = 0;
    input.read_value<std::uint32_t>("range_mode", range_mode_value);
    range_mode = static_cast<RangeMode>(range_mode_value);
}

void LOD::write(Output& output) const
{
    Group::write(output);

    output.write_value<std::uint32_t>("range_count", static_cast<std::uint32_t>(ranges.size()));
    for (const auto& range : ranges)
    {
        output.write_value<float>("min_range", range.min_range);
        output.write_value<float>("max_range", range.max_range);
    }

    // 同 read：保持 4 个标量（`nullptr` 写成 radius = -1，读回时还原为 nullptr）。
    const dvec3 bound_center = (bound != nullptr) ? bound->center : dvec3{};
    const double bound_radius = (bound != nullptr) ? bound->radius : -1.0;
    output.write_value<double>("bound_center_x", bound_center.x);
    output.write_value<double>("bound_center_y", bound_center.y);
    output.write_value<double>("bound_center_z", bound_center.z);
    output.write_value<double>("bound_radius", bound_radius);

    output.write_value<std::uint32_t>("center_mode", static_cast<std::uint32_t>(center_mode));
    output.write_value<std::uint32_t>("range_mode", static_cast<std::uint32_t>(range_mode));
}

int LOD::compare(const Object& rhs) const
{
    if (int r = Group::compare(rhs); r != 0)
    {
        return r;
    }
    const auto& other = static_cast<const LOD&>(rhs);

    if (ranges.size() != other.ranges.size())
    {
        return ranges.size() < other.ranges.size() ? -1 : 1;
    }
    for (std::size_t i = 0; i < ranges.size(); ++i)
    {
        if (ranges[i].min_range != other.ranges[i].min_range)
        {
            return ranges[i].min_range < other.ranges[i].min_range ? -1 : 1;
        }
        if (ranges[i].max_range != other.ranges[i].max_range)
        {
            return ranges[i].max_range < other.ranges[i].max_range ? -1 : 1;
        }
    }
    if ((bound == nullptr) != (other.bound == nullptr))
    {
        return (bound == nullptr) ? -1 : 1;
    }
    if (bound != nullptr)
    {
        if (const int c = bound->compare(*other.bound); c != 0)
        {
            return c;
        }
    }
    if (center_mode != other.center_mode)
    {
        return center_mode < other.center_mode ? -1 : 1;
    }
    if (range_mode != other.range_mode)
    {
        return range_mode < other.range_mode ? -1 : 1;
    }
    return 0;
}

} // namespace asg
