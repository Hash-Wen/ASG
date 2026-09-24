// ---------------------------------------------------------------------------
// 测 include/asg/nodes/compute_bounds.h（glTF 2.1 `boundingVolume` 的标准落点，
// 同时服务 LOD / 延迟加载 / 可见性剔除 —— 三者的公共前置）。
//
// 当前覆盖：
//   1. 单几何无变换：盒与几何体一致（走索引路径 —— create_box 为 24 顶点 + 36 索引）。
//   2. 单个 MatrixTransform：世界空间平移生效。
//   3. 嵌套 MatrixTransform：**累乘顺序**为 parent * child（对齐渲染路径的
//      collect_draw_children），缩放后平移 ≠ 平移后缩放。
//   4. 索引口径：有 indices 时**孤立顶点不撑大盒**（与 DrawIndexed 画出的集合一致）；
//      无 indices 时全部顶点参与；16 位 / 32 位索引两种宽度。
//   5. 空场景 / 无位置数据的几何：结果为空盒（valid() == false）。
//   6. 层级一致性（2.1 硬要求"父包住后代"）+ **坐标系语义**：`visit(N)` 的结果处于
//      **N 的父系**（已含 N 自身矩阵）⇒ 逐分量包含须在**同一坐标系**上比（父无变换时
//      两帧重合可直接比；父带变换时须先把子盒按父矩阵抬升），且子盒**不被父平移污染**。
//
// 说明：期望值一律先落成具名变量再进 REQUIRE —— 避免 Catch2 宏参数里的花括号逗号。
// ---------------------------------------------------------------------------

#include <asg/nodes/compute_bounds.h>

#include <asg/core/array.h>
#include <asg/core/visit.h>
#include <asg/maths/transform.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/geometry_builder.h>
#include <asg/nodes/group.h>
#include <asg/nodes/matrix_transform.h>

#include <catch2/catch_test_macros.hpp>

namespace
{

// 四点几何：前三点是一个三角形，第四点是**远离原点的孤立顶点**（索引口径用）。
asg::ref_ptr<asg::Geometry> make_triangle_with_orphan()
{
    auto geometry = asg::Geometry::create();
    geometry->assign(asg::Vec3Array::create({asg::vec3{-1.0f, 0.0f, 0.0f},
                                             asg::vec3{1.0f, 0.0f, 0.0f},
                                             asg::vec3{0.0f, 1.0f, 0.0f},
                                             asg::vec3{100.0f, 100.0f, 100.0f}}));
    return geometry;
}

} // namespace

TEST_CASE("nodes/compute_bounds.h 单几何（无变换）", "[nodes][compute_bounds][bounds]")
{
    auto geometry = asg::create_box(); // [-0.5, 0.5]^3，24 顶点 + 36 索引

    const auto result = asg::visit<asg::ComputeBounds>(geometry);

    const asg::dvec3 expected_min{-0.5, -0.5, -0.5};
    const asg::dvec3 expected_max{0.5, 0.5, 0.5};
    REQUIRE(result.bounds.valid());
    REQUIRE(result.bounds.min == expected_min);
    REQUIRE(result.bounds.max == expected_max);
}

TEST_CASE("nodes/compute_bounds.h 单个 MatrixTransform：世界平移", "[nodes][compute_bounds][transform]")
{
    auto transform = asg::MatrixTransform::create(asg::translate(asg::vec3{1.0f, 2.0f, 3.0f}));
    transform->add_child(asg::create_box());

    const auto result = asg::visit<asg::ComputeBounds>(transform);

    // ±0.5 平移 (1,2,3)。
    const asg::dvec3 expected_min{0.5, 1.5, 2.5};
    const asg::dvec3 expected_max{1.5, 2.5, 3.5};
    REQUIRE(result.bounds.min == expected_min);
    REQUIRE(result.bounds.max == expected_max);
}

TEST_CASE("nodes/compute_bounds.h 嵌套 MatrixTransform：累乘顺序 parent * child", "[nodes][compute_bounds][transform]")
{
    auto parent = asg::MatrixTransform::create(asg::translate(asg::vec3{10.0f, 0.0f, 0.0f}));
    auto child = asg::MatrixTransform::create(asg::scale(asg::vec3{2.0f, 2.0f, 2.0f}));
    child->add_child(asg::create_box());
    parent->add_child(child);

    const auto result = asg::visit<asg::ComputeBounds>(parent);

    // parent * child * (±0.5) = 先缩放到 ±1、再平移 10 ⇒ x ∈ [9, 11]、y/z ∈ [-1, 1]。
    const asg::dvec3 expected_min{9.0, -1.0, -1.0};
    const asg::dvec3 expected_max{11.0, 1.0, 1.0};
    REQUIRE(result.bounds.min == expected_min);
    REQUIRE(result.bounds.max == expected_max);

    // 反证：若顺序反了（child * parent ⇒ 先平移再放大），x 会变成 [19, 21]。
    REQUIRE(result.bounds.max.x != 21.0);
}

TEST_CASE("nodes/compute_bounds.h 索引口径：孤立顶点不撑大盒", "[nodes][compute_bounds][indices]")
{
    SECTION("无 indices：画的是全部顶点 ⇒ 孤立顶点参与")
    {
        auto geometry = make_triangle_with_orphan();

        const auto result = asg::visit<asg::ComputeBounds>(geometry);

        const asg::dvec3 expected_max{100.0, 100.0, 100.0};
        REQUIRE(result.bounds.max == expected_max);
    }

    SECTION("32 位 indices：只计被索引到的顶点（与 DrawIndexed 一致）")
    {
        auto geometry = make_triangle_with_orphan();
        geometry->indices = asg::UIntArray::create({0u, 1u, 2u}); // 不引用第 4 个顶点

        const auto result = asg::visit<asg::ComputeBounds>(geometry);

        const asg::dvec3 expected_min{-1.0, 0.0, 0.0};
        const asg::dvec3 expected_max{1.0, 1.0, 0.0};
        REQUIRE(result.bounds.min == expected_min);
        REQUIRE(result.bounds.max == expected_max);
    }

    SECTION("16 位 indices：按实际索引宽度读取")
    {
        auto geometry = make_triangle_with_orphan();
        geometry->indices = asg::UShortArray::create({0, 1, 2});

        const auto result = asg::visit<asg::ComputeBounds>(geometry);

        const asg::dvec3 expected_max{1.0, 1.0, 0.0};
        REQUIRE(result.bounds.max == expected_max);
    }

    SECTION("越界索引被跳过（不崩、不 UB）")
    {
        auto geometry = make_triangle_with_orphan();
        geometry->indices = asg::UIntArray::create({0u, 1u, 99u}); // 99 越界

        const auto result = asg::visit<asg::ComputeBounds>(geometry);

        const asg::dvec3 expected_max{1.0, 0.0, 0.0};
        REQUIRE(result.bounds.valid());
        REQUIRE(result.bounds.max == expected_max);
    }
}

TEST_CASE("nodes/compute_bounds.h 空场景 / 无位置数据：空盒", "[nodes][compute_bounds][bounds]")
{
    SECTION("空 Group")
    {
        auto group = asg::Group::create();
        REQUIRE_FALSE(asg::visit<asg::ComputeBounds>(group).bounds.valid());
    }

    SECTION("无 vertex_array 的 Geometry")
    {
        auto geometry = asg::Geometry::create();
        REQUIRE_FALSE(asg::visit<asg::ComputeBounds>(geometry).bounds.valid());
    }

    SECTION("无位置数据的几何不影响同树其它几何的盒")
    {
        auto group = asg::Group::create();
        group->add_child(asg::Geometry::create());
        group->add_child(asg::create_box());

        const auto result = asg::visit<asg::ComputeBounds>(group);

        const asg::dvec3 expected_min{-0.5, -0.5, -0.5};
        REQUIRE(result.bounds.valid());
        REQUIRE(result.bounds.min == expected_min);
    }
}

TEST_CASE("nodes/compute_bounds.h 层级一致性：父盒包住子的子树盒", "[nodes][compute_bounds][hierarchy]")
{
    // 2.1 的不变量"父包住后代"必须在**同一坐标系**上断言（见 compute_bounds.h「坐标系语义」）：
    // visit(N) 已含 N 自身矩阵 ⇒ 处于 N 的**父系**。故 visit(parent) 在 parent 的父系，
    // visit(child) 在 parent 系 —— 两者**不能直接比**（本用例的原稿正是在这里写错过）。
    SECTION("父无变换：两帧重合，直接逐分量断言包含")
    {
        auto parent = asg::Group::create();
        parent->add_child(asg::create_box()); // parent 系下 y ∈ [-0.5, 0.5]

        auto child = asg::MatrixTransform::create(asg::translate(asg::vec3{0.0f, 1.0f, 0.0f}));
        child->add_child(asg::create_box());
        parent->add_child(child); // parent 系下 y ∈ [0.5, 1.5]

        const auto root_bounds = asg::visit<asg::ComputeBounds>(parent).bounds;
        const auto child_bounds = asg::visit<asg::ComputeBounds>(child).bounds;

        REQUIRE(child_bounds.valid());
        REQUIRE(root_bounds.min.x <= child_bounds.min.x);
        REQUIRE(root_bounds.min.y <= child_bounds.min.y);
        REQUIRE(root_bounds.min.z <= child_bounds.min.z);
        REQUIRE(root_bounds.max.x >= child_bounds.max.x);
        REQUIRE(root_bounds.max.y >= child_bounds.max.y);
        REQUIRE(root_bounds.max.z >= child_bounds.max.z);

        // 父下另有几何 ⇒ 包含是**严格**的（不是"两盒恰好相等"）；
        // 且父盒 = 两个子盒的并集：y 下界来自直挂盒（-0.5）、上界来自子子树（1.5）。
        REQUIRE(root_bounds.min.y < child_bounds.min.y);
        REQUIRE(root_bounds.min.y == -0.5);
        REQUIRE(root_bounds.max.y == 1.5);
    }

    SECTION("父带平移：子盒处于 parent 系（不被父的平移污染），抬升后被父盒包含")
    {
        const asg::vec3 parent_translation{5.0f, 0.0f, 0.0f};

        auto parent = asg::MatrixTransform::create(asg::translate(parent_translation));
        parent->add_child(asg::create_box());

        auto child = asg::MatrixTransform::create(asg::translate(asg::vec3{0.0f, 1.0f, 0.0f}));
        child->add_child(asg::create_box());
        parent->add_child(child);

        const auto root_bounds = asg::visit<asg::ComputeBounds>(parent).bounds; // parent 的父系（此处 = 世界系）
        const auto child_bounds = asg::visit<asg::ComputeBounds>(child).bounds; // parent 系

        // 判别点：子盒**没有**被父的 +5 污染（若被污染，min.x 会是 4.5）。
        const asg::dvec3 expected_child_min{-0.5, 0.5, -0.5};
        const asg::dvec3 expected_child_max{0.5, 1.5, 0.5};
        REQUIRE(child_bounds.min == expected_child_min);
        REQUIRE(child_bounds.max == expected_child_max);

        // 按父矩阵抬升（纯平移 ⇒ 平移量相加）后，子盒被父盒逐分量包含。
        REQUIRE(root_bounds.min.x <= child_bounds.min.x + parent_translation.x);
        REQUIRE(root_bounds.min.y <= child_bounds.min.y + parent_translation.y);
        REQUIRE(root_bounds.min.z <= child_bounds.min.z + parent_translation.z);
        REQUIRE(root_bounds.max.x >= child_bounds.max.x + parent_translation.x);
        REQUIRE(root_bounds.max.y >= child_bounds.max.y + parent_translation.y);
        REQUIRE(root_bounds.max.z >= child_bounds.max.z + parent_translation.z);
    }
}
