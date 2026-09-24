// ---------------------------------------------------------------------------
// 测 core/objects.h 与 nodes/group.h 的 read/write 序列化（族 7 收尾，
// 2026-09-04）。经 ObjectFactory（已注册 Object/Group/Geometry/Objects）做
// ascii 流式 round-trip：验证 Objects 容器的子对象类型/计数、Group 递归子图
// （含 Geometry 叶子）在写读后完整恢复。
// ---------------------------------------------------------------------------

#include <asg/core/objects.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>

#include <asg/io/ascii_input.h>
#include <asg/io/ascii_output.h>
#include <asg/io/object_factory.h>

#include <catch2/catch_test_macros.hpp>

#include <sstream>
#include <string>

TEST_CASE("core/objects.h Objects/Group 对象图序列化 round-trip", "[core][objects][serialize][round_trip]")
{
    // 构造两层的对象图：Object + Group（其内 Group 含 Geometry 叶子）。
    auto leaf = asg::Group::create();
    leaf->add_child(asg::Geometry::create());
    auto child_group = asg::Group::create();
    child_group->add_child(leaf);

    auto objs = asg::Objects::create();
    objs->add_child(asg::Object::create());
    objs->add_child(child_group);

    // 写端：对象引用写盘（类名 + 内容）。
    std::ostringstream oss;
    asg::AsciiOutput out(oss);
    out.write(objs.get());

    // 读端：按类名经 ObjectFactory 创建并回调 read()。
    std::istringstream iss(oss.str());
    asg::AsciiInput in(iss, asg::ObjectFactory::instance());
    auto obj = in.read();
    REQUIRE(obj != nullptr);
    auto dst = obj->cast<asg::Objects>();
    REQUIRE(dst != nullptr);

    // 容器结构与类型完整恢复。
    REQUIRE(dst->children.size() == 2);
    REQUIRE(std::string(dst->children[0]->class_name()) == "asg::Object");

    auto* g1 = dst->children[1]->cast<asg::Group>();
    REQUIRE(g1 != nullptr);
    REQUIRE(g1->children().size() == 1);

    auto* leaf_restored = g1->children()[0]->cast<asg::Group>();
    REQUIRE(leaf_restored != nullptr);
    REQUIRE(leaf_restored->children().size() == 1);
    REQUIRE(leaf_restored->children()[0]->cast<asg::Geometry>() != nullptr);
}
