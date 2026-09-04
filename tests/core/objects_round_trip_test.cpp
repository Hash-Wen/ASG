// ---------------------------------------------------------------------------
// 测 core/objects.h 与 nodes/group.h 的 read/write 序列化（族 7 收尾，
// 2026-09-04）。经 ObjectFactory（已注册 Object/Group/Geometry/Objects）做
// ascii 流式 round-trip：验证 Objects 容器的子对象类型/计数、Group 递归子图
// （含 Geometry 叶子）在写读后完整恢复。
// ---------------------------------------------------------------------------

#include <pls/core/objects.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>

#include <pls/io/ascii_input.h>
#include <pls/io/ascii_output.h>
#include <pls/io/object_factory.h>

#include <catch2/catch_test_macros.hpp>

#include <sstream>
#include <string>

TEST_CASE("core/objects.h Objects/Group 对象图序列化 round-trip", "[core][objects][serialize][round_trip]")
{
    // 构造两层的对象图：Object + Group（其内 Group 含 Geometry 叶子）。
    auto leaf = pls::Group::create();
    leaf->add_child(pls::Geometry::create());
    auto child_group = pls::Group::create();
    child_group->add_child(leaf);

    auto objs = pls::Objects::create();
    objs->add_child(pls::Object::create());
    objs->add_child(child_group);

    // 写端：对象引用写盘（类名 + 内容）。
    std::ostringstream oss;
    pls::AsciiOutput out(oss);
    out.write(objs.get());

    // 读端：按类名经 ObjectFactory 创建并回调 read()。
    std::istringstream iss(oss.str());
    pls::AsciiInput in(iss, pls::ObjectFactory::instance());
    auto obj = in.read();
    REQUIRE(obj != nullptr);
    auto dst = obj->cast<pls::Objects>();
    REQUIRE(dst != nullptr);

    // 容器结构与类型完整恢复。
    REQUIRE(dst->children.size() == 2);
    REQUIRE(std::string(dst->children[0]->class_name()) == "pls::Object");

    auto* g1 = dst->children[1]->cast<pls::Group>();
    REQUIRE(g1 != nullptr);
    REQUIRE(g1->children().size() == 1);

    auto* leaf_restored = g1->children()[0]->cast<pls::Group>();
    REQUIRE(leaf_restored != nullptr);
    REQUIRE(leaf_restored->children().size() == 1);
    REQUIRE(leaf_restored->children()[0]->cast<pls::Geometry>() != nullptr);
}
