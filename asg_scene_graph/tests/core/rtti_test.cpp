// ---------------------------------------------------------------------------
// 测 include/asg/core/inherit.h 的 RTTI 三件套（type_info/is_compatible/
// sizeof_object，P0-G1 修复，2026-09-03）。
// 覆盖：单层 Inherit<Object,X>（External/Objects/ScratchMemory）、
// 多层链（Group: Inherit<Node,Group>，Node: Inherit<Object,Node>）向上兼容、
// Data 家族（不经 Inherit、手动覆写）不受影响。
// ---------------------------------------------------------------------------

#include <asg/core/array3d.h>
#include <asg/core/external.h>
#include <asg/core/objects.h>
#include <asg/core/scratch_memory.h>
#include <asg/nodes/group.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("core/inherit.h RTTI 三件套对 Inherit 派生正确", "[core][rtti][inherit]")
{
    // 单层 Inherit<Object, X>：type_info 返回真实派生类型。
    auto ext = asg::External::create();
    auto objs = asg::Objects::create();
    auto scratch = asg::ScratchMemory::create(1024);

    REQUIRE(ext->type_info() == typeid(asg::External));
    REQUIRE(objs->type_info() == typeid(asg::Objects));
    REQUIRE(scratch->type_info() == typeid(asg::ScratchMemory));

    // is_compatible：自身 true、非本链类型 false、沿 Base 链向上兼容。
    REQUIRE(ext->is_compatible(typeid(asg::External)));
    REQUIRE(objs->is_compatible(typeid(asg::Objects)));
    REQUIRE_FALSE(ext->is_compatible(typeid(asg::Objects)));
    REQUIRE(ext->is_compatible(typeid(asg::Object)));
    REQUIRE(objs->is_compatible(typeid(asg::Object)));

    // sizeof_object 返回真实派生尺寸。
    REQUIRE(ext->sizeof_object() == sizeof(asg::External));
    REQUIRE(objs->sizeof_object() == sizeof(asg::Objects));

    // 多层链 Group -> Node -> Object。
    auto grp = asg::Group::create();
    REQUIRE(grp->type_info() == typeid(asg::Group));
    REQUIRE(grp->is_compatible(typeid(asg::Group)));
    REQUIRE(grp->is_compatible(typeid(asg::Node)));
    REQUIRE(grp->is_compatible(typeid(asg::Object)));
    REQUIRE_FALSE(grp->is_compatible(typeid(asg::External)));
    REQUIRE(grp->sizeof_object() == sizeof(asg::Group));

    // Data 家族（不经 Inherit，手动覆写）不受影响。
    auto arr = asg::UByteArray3D::create(1, 1, 1);
    REQUIRE(arr->type_info() == typeid(asg::UByteArray3D));
    REQUIRE(arr->sizeof_object() == sizeof(asg::UByteArray3D));
}
