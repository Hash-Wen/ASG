#pragma once

// ---------------------------------------------------------------------------
// Bound —— **运行时包围体**（对外唯一表示，见 `backlog.md` 2026-11-04 条目）
//
// 分工（用户拍板）：
//   · `maths/` 的 `dsphere` / `dbox` / `dplane` = **值类型计算原语**（内部用，零成本）；
//   · `Bound`（本文件）= **对外唯一包围体表示**（节点字段 / `ComputeBounds` 返回 / 剔除依据）；
//   · `Shape` = **只做 glTF 2.1 往返**（局部空间、声明式），不参与运行时剔除。
//
// 模型对齐 OSG 的 `BoundingVolume`：**球视图在基类**（`center` + `radius`，任何 `Bound`
// 都有意义、零成本读取），盒视图由派生类提供（`aabb()`，按需转换）。
//
// 为什么不用「`center()`/`radius()` 纯虚」：`BoxBound` 的 `radius` 只能取「外接球半径」，
// 而 `LOD::select_child` 的像素模式拿它算 `radius / distance` —— 同尺寸几何用 `BoxBound`
// 会比 `SphereBound` 的 metric 大 √3 倍 ⇒ **选到不同的 LOD 级**。所以球视图必须是
// 「显式的外接球」，且 `BoxBound` 构造时就把它填好。
//
// 不继承 `Asset`：`Bound` 不进 glTF（派生量），不需要 Metadata/uuid。
// ---------------------------------------------------------------------------

#include <asg/core/copy_op.h>
#include <asg/core/inherit.h>
#include <asg/core/object.h>
#include <asg/export.h>
#include <asg/maths/box.h>
#include <asg/maths/sphere.h>
#include <asg/maths/vec3.h>

#include <cstdint>

namespace asg
{

// 包围体种类（与 `Shape` 的 `ShapeType` 一一对应，但不依赖它）。
enum class BoundType : std::uint8_t
{
    Sphere,
    Box,
};

// 包围体基类。
//
// ⚠️ `radius < 0` 表示**无效**（对齐 `dsphere::valid()` 的语义：默认构造的 `dsphere`
//    就是 `radius = -1`）。`LOD::bound` 为 `nullptr` 时同样视为「无包围体」，
//    由调用方决定退化行为（`select_child` 返回 -1）。
class ASG_API Bound : public Inherit<Object, Bound>
{
public:
    // 球视图（外接球）。任何 `Bound` 都必须填好这两个字段。
    dvec3 center{};
    double radius = -1.0;

    Bound() = default;
    Bound(const Bound& rhs, const CopyOp& copyop = {})
        : Inherit<Object, Bound>(rhs, copyop), center(rhs.center), radius(rhs.radius)
    {
    }

    [[nodiscard]] virtual BoundType bound_type() const noexcept = 0;

    // 盒视图（精确 AABB，世界空间）。派生类各自实现。
    [[nodiscard]] virtual dbox aabb() const noexcept = 0;

    [[nodiscard]] bool valid() const noexcept { return radius >= 0.0; }

    [[nodiscard]] dsphere sphere() const noexcept
    {
        dsphere s;
        s.center = center;
        s.radius = radius;
        return s;
    }

    int compare(const Object& rhs) const override;

protected:
    ~Bound() override;
};

// 球包围体：`center` / `radius` 就是球本身，无额外数据。
class ASG_API SphereBound : public Inherit<Bound, SphereBound>
{
public:
    SphereBound() = default;
    explicit SphereBound(const dsphere& s)
    {
        center = s.center;
        radius = s.radius;
    }
    SphereBound(const SphereBound& rhs, const CopyOp& copyop = {}) : Inherit<Bound, SphereBound>(rhs, copyop) {}

    [[nodiscard]] BoundType bound_type() const noexcept override { return BoundType::Sphere; }
    [[nodiscard]] dbox aabb() const noexcept override;

    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    int compare(const Object& rhs) const override;

protected:
    ~SphereBound() override;
};

// 盒包围体：额外存 `min` / `max`；`center` / `radius` 在构造时按**外接球**填好。
class ASG_API BoxBound : public Inherit<Bound, BoxBound>
{
public:
    dvec3 min{};
    dvec3 max{};

    BoxBound() = default;
    // 从 AABB 构造：同步填好基类的球视图（盒心 + 半对角线）。
    explicit BoxBound(const dbox& b);
    BoxBound(const BoxBound& rhs, const CopyOp& copyop = {})
        : Inherit<Bound, BoxBound>(rhs, copyop), min(rhs.min), max(rhs.max)
    {
    }

    [[nodiscard]] BoundType bound_type() const noexcept override { return BoundType::Box; }
    [[nodiscard]] dbox aabb() const noexcept override;

    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    int compare(const Object& rhs) const override;

protected:
    ~BoxBound() override;
};

} // namespace asg
