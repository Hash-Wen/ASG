// ---------------------------------------------------------------------------
// 测 nodes/lod.h（多级 range 选择，对齐 osg::LOD）+ nodes/paged_lod.h
// （每级文件名 + databasePath + 序列化）。
//
// 覆盖：距离模式 / 屏幕像素模式的选择、PagedLOD 的 file_path 拼接、ascii round-trip。
// ---------------------------------------------------------------------------

#include <asg/nodes/lod.h>
#include <asg/nodes/paged_lod.h>
#include <asg/nodes/group.h>

#include <asg/io/ascii_input.h>
#include <asg/io/ascii_output.h>
#include <asg/io/object_factory.h>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <sstream>

TEST_CASE("nodes/lod select_child 距离模式", "[nodes][lod]")
{
    auto lod = asg::LOD::create();
    lod->bound = asg::SphereBound::create(asg::dsphere{asg::dvec3{0.0, 0.0, 0.0}, 1.0});
    lod->add_child(asg::Group::create(), 0.0f, 10.0f);
    lod->add_child(asg::Group::create(), 10.0f, 100.0f);

    REQUIRE(lod->select_child(asg::dvec3{5.0, 0.0, 0.0}, 1080.0, 1.0) == 0);   // 距离 5 ⇒ 近
    REQUIRE(lod->select_child(asg::dvec3{50.0, 0.0, 0.0}, 1080.0, 1.0) == 1);  // 距离 50 ⇒ 远
    REQUIRE(lod->select_child(asg::dvec3{200.0, 0.0, 0.0}, 1080.0, 1.0) == -1); // 超出 ⇒ 无
}

TEST_CASE("nodes/lod select_child 屏幕像素模式", "[nodes][lod]")
{
    auto lod = asg::LOD::create();
    lod->range_mode = asg::RangeMode::PixelSizeOnScreen;
    lod->bound = asg::SphereBound::create(asg::dsphere{asg::dvec3{0.0, 0.0, 0.0}, 1.0});
    lod->add_child(asg::Group::create(), 100.0f, 1000.0f);

    const double fov = 1.0;
    const double screen_height = 1080.0;
    const double distance = 1.0; // 球心在原点，eye 在 (1,0,0)
    const double pixel = distance / 1.0 * screen_height / (2.0 * std::tan(fov * 0.5));
    REQUIRE(pixel > 100.0);
    REQUIRE(lod->select_child(asg::dvec3{1.0, 0.0, 0.0}, screen_height, fov) == 0);
}

TEST_CASE("nodes/paged_lod file_path + 序列化 round-trip", "[nodes][paged_lod]")
{
    auto lod = asg::PagedLOD::create();
    lod->bound = asg::SphereBound::create(asg::dsphere{asg::dvec3{1.0, 2.0, 3.0}, 4.0});
    lod->database_path = "Data/Tile_000";
    lod->add_child(asg::Group::create(), 0.0f, 10.0f, "near.gltf");
    lod->add_child(asg::Group::create(), 10.0f, 100.0f, "far.gltf");

    REQUIRE(lod->file_path(0) == "Data/Tile_000/near.gltf");
    REQUIRE(lod->file_path(1) == "Data/Tile_000/far.gltf");

    std::ostringstream oss;
    asg::AsciiOutput out(oss);
    out.write(lod.get());

    std::istringstream iss(oss.str());
    asg::AsciiInput in(iss, asg::ObjectFactory::instance());
    const auto obj = in.read();
    REQUIRE(obj != nullptr);
    auto* restored = obj->cast<asg::PagedLOD>();
    REQUIRE(restored != nullptr);
    REQUIRE(restored->compare(*lod) == 0);
    REQUIRE(restored->file_path(0) == "Data/Tile_000/near.gltf");
}
