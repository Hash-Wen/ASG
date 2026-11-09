// ---------------------------------------------------------------------------
// 测 app/database_pager 的端到端分页：PagedLOD 指向一个真实 .gltf 瓦片，
// 「相机靠近（范围内）⇒ 异步加载出 child」「远离（无选中级）⇒ 超时卸载」。
//
// 异步加载用轮询 + sleep 等待（`asg::read` 在 worker 线程跑），断言"最终加载/卸载"。
// ---------------------------------------------------------------------------

#include <asg/app/database_pager.h>
#include <asg/app/view.h>

#include <asg/io/gltf.h> // write_gltf
#include <asg/nodes/geometry.h>
#include <asg/nodes/geometry_builder.h>
#include <asg/nodes/group.h>
#include <asg/nodes/paged_lod.h>

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <thread>

namespace
{

std::filesystem::path tile_gltf_path()
{
    return std::filesystem::temp_directory_path() / "asg_paged_tile.gltf";
}

void cleanup_tile()
{
    std::error_code ec;
    std::filesystem::remove(tile_gltf_path(), ec);
    std::filesystem::remove(tile_gltf_path().parent_path() / "asg_paged_tile.bin", ec);
}

} // namespace

TEST_CASE("app/database_pager 按距离加载/卸载瓦片", "[app][database_pager]")
{
    cleanup_tile();
    const std::filesystem::path path = tile_gltf_path();

    // 1. 写一个瓦片（box 场景）。默认 External 容器会写旁路 .bin。
    {
        auto scene = asg::Group::create();
        scene->add_child(asg::create_box());
        REQUIRE(asg::write_gltf(scene, path.string()));
    }

    // 2. PagedLOD：0-100 内显示瓦片（node 初始为 null ⇒ 从文件加载）。
    auto paged = asg::PagedLOD::create();
    paged->bound = asg::SphereBound::create(asg::dsphere{asg::dvec3{0.0, 0.0, 0.0}, 10.0});
    paged->children_that_cannot_expire = 0; // 测试：允许卸载所有级
    paged->add_child(nullptr, 0.0f, 100.0f, path.string());

    auto view = asg::View::create();
    view->add_child(paged);

    asg::DatabasePager pager;

    // 3. 近（eye 距离 5 < 100）⇒ 选中 index 0 ⇒ 异步加载。
    bool loaded = false;
    for (int frame = 0; frame < 400; ++frame)
    {
        pager.update(*view, asg::dvec3{5.0, 0.0, 0.0}, 1.0, 1080.0, static_cast<std::uint64_t>(frame));
        if (paged->children()[0].get() != nullptr)
        {
            loaded = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(loaded);

    // 4. 远（eye 距离 200 > 100）⇒ `selected < 0` ⇒ **不卸载**。
    //    相机「暂时」离开视野范围不应丢弃数据：清空后拉回来要全部重载（实测 `lods` 114→1→43
    //    反复抖动，每帧重传贴图，帧率 200→10）。卸载只在「切到另一级」时才发生。
    for (int frame = 400; frame < 460; ++frame)
    {
        pager.update(*view, asg::dvec3{200.0, 0.0, 0.0}, 1.0, 1080.0, static_cast<std::uint64_t>(frame));
    }
    REQUIRE(paged->children()[0].get() != nullptr);

    cleanup_tile();
}
