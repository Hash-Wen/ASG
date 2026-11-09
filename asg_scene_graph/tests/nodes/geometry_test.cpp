// ---------------------------------------------------------------------------
// 测 `Geometry` 拷贝构造（clone）对 v7 `V7.5` 成员的**完整性**。
//
// 回归背景（2026-10-28）：`joints_array` / `weights_array` / `morph` / `receive_shadow`
// 是 v7 蒙皮/morph/阴影里程碑后加的成员，但 `Geometry` 的拷贝构造与 `compare` 当时漏同步，
// 导致 `clone` 会**静默丢失**这几个成员（克隆出空蒙皮/无 morph/不收阴影）。本用例钉住修复。
// ---------------------------------------------------------------------------

#include <asg/nodes/geometry.h>
#include <asg/nodes/morph.h>

#include <asg/core/array.h>
#include <asg/core/copy_op.h>
#include <asg/io/ascii_input.h>
#include <asg/io/ascii_output.h>
#include <asg/io/object_factory.h>

#include <catch2/catch_test_macros.hpp>

#include <sstream>

TEST_CASE("nodes/geometry clone 保留蒙皮/morph/阴影成员", "[nodes][geometry]")
{
    auto geometry = asg::Geometry::create();
    geometry->joints_array = asg::Vec4Array::create({asg::vec4{0.0f, 1.0f, 2.0f, 3.0f}});
    geometry->weights_array = asg::Vec4Array::create({asg::vec4{0.25f, 0.25f, 0.25f, 0.25f}});
    auto morph = asg::MorphData::create();
    morph->position_deltas.push_back(asg::Vec3Array::create({asg::vec3{1.0f, 0.0f, 0.0f}}));
    morph->default_weights.push_back(1.0f);
    geometry->morph = morph;
    geometry->receive_shadow = false;

    // 深拷贝（带 Duplicate 映射表）。
    asg::CopyOp copyop;
    // Duplicate 非 Inherit 派生（无 create），直接构造入 ref_ptr。
    copyop.duplicate_ = asg::ref_ptr<asg::Duplicate>(new asg::Duplicate);
    // 预登记 morph ⇒ 命中时触发 MorphData::clone（深拷贝）。CopyOp 语义：只有登记进
    // 表的对象才深克隆，未登记的（如 joints/weights 数组）浅拷贝（共享）。
    copyop.duplicate_->insert(morph.get());
    const auto cloned = geometry->clone(copyop);
    const auto* as_geometry = dynamic_cast<const asg::Geometry*>(cloned.get());
    REQUIRE(as_geometry != nullptr);

    // joints / weights 保留（深拷贝、内容一致）。
    REQUIRE(as_geometry->joints_array != nullptr);
    REQUIRE(as_geometry->weights_array != nullptr);
    REQUIRE(as_geometry->joints_array->compare(*geometry->joints_array) == 0);
    REQUIRE(as_geometry->weights_array->compare(*geometry->weights_array) == 0);

    // morph 深拷贝：非空、是**独立对象**（非共享）、内容一致。
    REQUIRE(as_geometry->morph != nullptr);
    REQUIRE(as_geometry->morph.get() != geometry->morph.get());
    REQUIRE(as_geometry->morph->compare(*geometry->morph) == 0);

    // receive_shadow 保留。
    REQUIRE(as_geometry->receive_shadow == false);
}

TEST_CASE("nodes/geometry compare 覆盖蒙皮/morph/阴影成员", "[nodes][geometry]")
{
    auto make = []()
    {
        auto geometry = asg::Geometry::create();
        geometry->joints_array = asg::Vec4Array::create({asg::vec4{0.0f, 1.0f, 2.0f, 3.0f}});
        geometry->weights_array = asg::Vec4Array::create({asg::vec4{0.25f, 0.25f, 0.25f, 0.25f}});
        geometry->receive_shadow = false;
        return geometry;
    };

    auto a = make();
    auto b = make();
    REQUIRE(a->compare(*b) == 0); // 全同 ⇒ 相等

    b->receive_shadow = true;     // 仅阴影不同 ⇒ 不等
    REQUIRE(a->compare(*b) != 0);
    b->receive_shadow = false;

    b->joints_array = asg::Vec4Array::create({asg::vec4{9.0f, 9.0f, 9.0f, 9.0f}}); // 关节不同 ⇒ 不等
    REQUIRE(a->compare(*b) != 0);
}

TEST_CASE("nodes/geometry ascii round-trip 保留蒙皮/morph/阴影成员", "[nodes][geometry]")
{
    auto geometry = asg::Geometry::create();
    geometry->joints_array = asg::Vec4Array::create({asg::vec4{0.0f, 1.0f, 2.0f, 3.0f}});
    geometry->weights_array = asg::Vec4Array::create({asg::vec4{0.25f, 0.25f, 0.25f, 0.25f}});
    auto morph = asg::MorphData::create();
    morph->position_deltas.push_back(asg::Vec3Array::create({asg::vec3{1.0f, 0.0f, 0.0f}}));
    morph->default_weights.push_back(1.0f);
    geometry->morph = morph;
    geometry->receive_shadow = false;

    std::ostringstream oss;
    asg::AsciiOutput out(oss);
    out.write(geometry.get());

    std::istringstream iss(oss.str());
    asg::AsciiInput in(iss, asg::ObjectFactory::instance());
    const auto obj = in.read();
    REQUIRE(obj != nullptr);
    auto* restored = obj->cast<asg::Geometry>();
    REQUIRE(restored != nullptr);

    // 四个 v7 成员往返保留（漏任何一个都会在这里失败）。
    REQUIRE(restored->joints_array != nullptr);
    REQUIRE(restored->weights_array != nullptr);
    REQUIRE(restored->morph != nullptr);
    REQUIRE(restored->receive_shadow == false);

    // 整体内容相等（compare 覆盖 4 成员 + mesh 数组）。
    REQUIRE(restored->compare(*geometry) == 0);
}
