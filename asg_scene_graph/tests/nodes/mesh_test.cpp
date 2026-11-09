// ---------------------------------------------------------------------------
// 测 include/asg/nodes/mesh.h（v8 mesh_design 新增）：物体节点，含多个 primitive。
//
// 判据：
//   1. `Mesh` 聚合多个 `Geometry`（primitive），每个 primitive 自带 material；
//   2. `traverse` 触达所有 primitive（`ComputeBounds` 覆盖并集）；
//   3. `clone()` 不切片（克隆后 primitives 保留）。
// ---------------------------------------------------------------------------

#include <asg/nodes/compute_bounds.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/geometry_builder.h>
#include <asg/nodes/mesh.h>

#include <asg/core/visit.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("nodes/mesh 聚合多个 primitive", "[nodes][mesh]")
{
    auto mesh = asg::Mesh::create();
    REQUIRE(mesh->primitives().empty());

    // sphere radius=1（AABB [-1,1]³）+ box（默认 [-0.5,0.5]³）。
    mesh->add_primitive(asg::create_sphere(1.0f, 16u));
    mesh->add_primitive(asg::create_box());

    REQUIRE(mesh->primitives().size() == 2u);
    REQUIRE(mesh->primitives()[0] != nullptr);
    REQUIRE(mesh->primitives()[1] != nullptr);

    // ComputeBounds 靠 Mesh::traverse 触达两个 primitive，bounds = 并集 [-1,1]³。
    const auto bounds = asg::visit<asg::ComputeBounds>(mesh.get()).bounds;
    const asg::dvec3 expected_min{-1.0, -1.0, -1.0};
    const asg::dvec3 expected_max{1.0, 1.0, 1.0};
    REQUIRE(bounds.valid());
    REQUIRE(bounds.min == expected_min);
    REQUIRE(bounds.max == expected_max);
}

TEST_CASE("nodes/mesh clone 不切片：primitives 保留", "[nodes][mesh]")
{
    auto mesh = asg::Mesh::create();
    mesh->add_primitive(asg::create_sphere(1.0f, 16u));

    const auto cloned = mesh->clone();
    const auto* as_mesh = dynamic_cast<const asg::Mesh*>(cloned.get());
    REQUIRE(as_mesh);
    REQUIRE(as_mesh->primitives().size() == 1u);

    // primitive 是 Geometry（不是切片成 Node）。
    const auto* geom = dynamic_cast<const asg::Geometry*>(as_mesh->primitives()[0].get());
    REQUIRE(geom);
    REQUIRE(geom->vertex_array != nullptr);
}
