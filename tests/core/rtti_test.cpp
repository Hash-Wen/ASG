// ---------------------------------------------------------------------------
// 测 include/pls/core/inherit.h 的 RTTI 三件套（type_info/is_compatible/
// sizeof_object，P0-G1 修复，2026-09-03）。
// 覆盖：单层 Inherit<Object,X>（External/Objects/MipmapLayout/ScratchMemory）、
// 多层链（Group: Inherit<Node,Group>，Node: Inherit<Object,Node>）向上兼容、
// Data 家族（不经 Inherit、手动覆写）不受影响。
// ---------------------------------------------------------------------------

#include <pls/core/array3d.h>
#include <pls/core/external.h>
#include <pls/core/mipmap_layout.h>
#include <pls/core/objects.h>
#include <pls/core/scratch_memory.h>
#include <pls/nodes/group.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("core/inherit.h RTTI 三件套对 Inherit 派生正确", "[core][rtti][inherit]")
{
    // 单层 Inherit<Object, X>：type_info 返回真实派生类型。
    auto ext = pls::External::create();
    auto objs = pls::Objects::create();
    auto mipmap = pls::MipmapLayout::create();
    auto scratch = pls::ScratchMemory::create(1024);

    REQUIRE(ext->type_info() == typeid(pls::External));
    REQUIRE(objs->type_info() == typeid(pls::Objects));
    REQUIRE(mipmap->type_info() == typeid(pls::MipmapLayout));
    REQUIRE(scratch->type_info() == typeid(pls::ScratchMemory));

    // is_compatible：自身 true、非本链类型 false、沿 Base 链向上兼容。
    REQUIRE(ext->is_compatible(typeid(pls::External)));
    REQUIRE(objs->is_compatible(typeid(pls::Objects)));
    REQUIRE_FALSE(ext->is_compatible(typeid(pls::Objects)));
    REQUIRE(ext->is_compatible(typeid(pls::Object)));
    REQUIRE(objs->is_compatible(typeid(pls::Object)));

    // sizeof_object 返回真实派生尺寸。
    REQUIRE(ext->sizeof_object() == sizeof(pls::External));
    REQUIRE(objs->sizeof_object() == sizeof(pls::Objects));
    REQUIRE(mipmap->sizeof_object() == sizeof(pls::MipmapLayout));

    // 多层链 Group -> Node -> Object。
    auto grp = pls::Group::create();
    REQUIRE(grp->type_info() == typeid(pls::Group));
    REQUIRE(grp->is_compatible(typeid(pls::Group)));
    REQUIRE(grp->is_compatible(typeid(pls::Node)));
    REQUIRE(grp->is_compatible(typeid(pls::Object)));
    REQUIRE_FALSE(grp->is_compatible(typeid(pls::External)));
    REQUIRE(grp->sizeof_object() == sizeof(pls::Group));

    // Data 家族（不经 Inherit，手动覆写）不受影响。
    auto arr = pls::UByteArray3D::create(1, 1, 1);
    REQUIRE(arr->type_info() == typeid(pls::UByteArray3D));
    REQUIRE(arr->sizeof_object() == sizeof(pls::UByteArray3D));
}
