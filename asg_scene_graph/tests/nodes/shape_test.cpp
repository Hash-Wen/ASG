// ---------------------------------------------------------------------------
// 测 include/asg/nodes/shape.h + geometry_builder.h 的 `create_sphere/capsule/cylinder/plane`
//（roadmap_v8 B.1 L1：glTF 2.1 `shapes[]` 的内置形状）。
//
// 2026-10-31（mesh_design 拆分）：`Shape` 拆成 `Asset` 纯参数，`create_*` 返回 `Geometry`
// 并挂 `Geometry::shape`。判据随之调整：
//   1. 各 `create_*` 产出的 `Geometry` 挂了正确的 `Shape` 派生（`shape_type()`/`class_name`）；
//   2. 顶点数 / 索引数与网格化参数一致（mesh 在 `Geometry` 上，不在 `Shape` 上）；
//   3. 局部 AABB 与形状参数一致（经 `ComputeBounds`，球 = [-r,+r]³ 等）；
//   4. `clone()` 不切片（克隆后 `Geometry::shape` 仍是具体 `Shape` 派生，参数保留）。
// ---------------------------------------------------------------------------

#include <asg/nodes/compute_bounds.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/geometry_builder.h>
#include <asg/nodes/shape.h>

#include <asg/core/array.h>
#include <asg/core/visit.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

namespace
{

// 用 ComputeBounds 求 Geometry 的局部 AABB（无变换 ⇒ bounds = 顶点 AABB）。
asg::dbox bounds_of(const asg::Geometry& geometry)
{
    // 传裸指针：`const Geometry&` 会命中 visit 的"常量容器"重载（Geometry 非容器，编译失败）。
    return asg::visit<asg::ComputeBounds>(&geometry).bounds;
}

} // namespace

TEST_CASE("nodes/shape create_sphere：类型 / 顶点数 / AABB", "[nodes][shape]")
{
    auto geometry = asg::create_sphere(1.0f, 32u);
    REQUIRE(geometry != nullptr);

    // shape 参数挂在 geometry->shape。
    REQUIRE(geometry->shape != nullptr);
    REQUIRE(geometry->shape->shape_type() == asg::ShapeType::Sphere);
    REQUIRE(std::string(geometry->shape->class_name()) == "asg::SphereShape");
    const auto* sphere = dynamic_cast<const asg::SphereShape*>(geometry->shape.get());
    REQUIRE(sphere != nullptr);
    REQUIRE(sphere->radius == 1.0f);

    // 经纬球：rings = 16 ⇒ (16+1)×(32+1) = 561 顶点；16×32×6 = 3072 索引。
    REQUIRE(geometry->vertex_array->value_count() == 561u);
    REQUIRE(geometry->indices->value_count() == 3072u);

    const auto bounds = bounds_of(*geometry);
    const asg::dvec3 expected_min{-1.0, -1.0, -1.0};
    const asg::dvec3 expected_max{1.0, 1.0, 1.0};
    REQUIRE(bounds.valid());
    REQUIRE(bounds.min == expected_min);
    REQUIRE(bounds.max == expected_max);
}

TEST_CASE("nodes/shape create_capsule：类型 / AABB", "[nodes][shape]")
{
    auto geometry = asg::create_capsule(0.5f, 1.0f, 32u);
    REQUIRE(geometry != nullptr);

    REQUIRE(geometry->shape != nullptr);
    REQUIRE(geometry->shape->shape_type() == asg::ShapeType::Capsule);
    const auto* capsule = dynamic_cast<const asg::CapsuleShape*>(geometry->shape.get());
    REQUIRE(capsule != nullptr);
    REQUIRE(capsule->height == 1.0f);
    REQUIRE(capsule->radius_bottom == 0.5f);
    REQUIRE(capsule->radius_top == 0.5f);

    // 沿 Y：下界 -height/2 - radius = -1，上界 +height/2 + radius = +1；X/Z = ±radius。
    const auto bounds = bounds_of(*geometry);
    const asg::dvec3 expected_min{-0.5, -1.0, -0.5};
    const asg::dvec3 expected_max{0.5, 1.0, 0.5};
    REQUIRE(bounds.valid());
    REQUIRE(bounds.min == expected_min);
    REQUIRE(bounds.max == expected_max);
}

TEST_CASE("nodes/shape create_cylinder：类型 / AABB", "[nodes][shape]")
{
    auto geometry = asg::create_cylinder(0.5f, 2.0f, 32u);
    REQUIRE(geometry != nullptr);

    REQUIRE(geometry->shape != nullptr);
    REQUIRE(geometry->shape->shape_type() == asg::ShapeType::Cylinder);
    const auto* cylinder = dynamic_cast<const asg::CylinderShape*>(geometry->shape.get());
    REQUIRE(cylinder != nullptr);
    REQUIRE(cylinder->height == 2.0f);

    // 沿 Y：±height/2 = ±1；X/Z = ±radius = ±0.5。
    const auto bounds = bounds_of(*geometry);
    const asg::dvec3 expected_min{-0.5, -1.0, -0.5};
    const asg::dvec3 expected_max{0.5, 1.0, 0.5};
    REQUIRE(bounds.valid());
    REQUIRE(bounds.min == expected_min);
    REQUIRE(bounds.max == expected_max);
}

TEST_CASE("nodes/shape create_plane：类型 / 顶点数 / AABB", "[nodes][shape]")
{
    auto geometry = asg::create_plane(2.0f, 3.0f);
    REQUIRE(geometry != nullptr);

    REQUIRE(geometry->shape != nullptr);
    REQUIRE(geometry->shape->shape_type() == asg::ShapeType::Plane);
    const auto* plane = dynamic_cast<const asg::PlaneShape*>(geometry->shape.get());
    REQUIRE(plane != nullptr);
    REQUIRE(plane->size_x == 2.0f);
    REQUIRE(plane->size_z == 3.0f);

    // 4 顶点四边形 + 6 索引。
    REQUIRE(geometry->vertex_array->value_count() == 4u);
    REQUIRE(geometry->indices->value_count() == 6u);

    // X ∈ [-1,1]、Z ∈ [-1.5,1.5]、Y = 0（平面）。
    const auto bounds = bounds_of(*geometry);
    const asg::dvec3 expected_min{-1.0, 0.0, -1.5};
    const asg::dvec3 expected_max{1.0, 0.0, 1.5};
    REQUIRE(bounds.valid());
    REQUIRE(bounds.min == expected_min);
    REQUIRE(bounds.max == expected_max);
}

TEST_CASE("nodes/shape clone 不切片：克隆后 shape 参数保留", "[nodes][shape]")
{
    auto geometry = asg::create_sphere(1.0f, 16u);
    const auto cloned = geometry->clone();

    // 克隆经 Inherit::create 用 Geometry 拷贝构造新建 ⇒ shape 引用随拷贝构造复制。
    const auto* as_geometry = dynamic_cast<const asg::Geometry*>(cloned.get());
    REQUIRE(as_geometry != nullptr);
    REQUIRE(as_geometry->shape != nullptr);
    const auto* as_sphere = dynamic_cast<const asg::SphereShape*>(as_geometry->shape.get());
    REQUIRE(as_sphere); // 非空（裸指针真值检查，避免 Catch2 对 `!= nullptr` 的宏展开问题）
    REQUIRE(as_sphere->shape_type() == asg::ShapeType::Sphere);
    REQUIRE(as_sphere->radius == 1.0f);
}
