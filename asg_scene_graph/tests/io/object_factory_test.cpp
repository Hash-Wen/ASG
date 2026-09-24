// ---------------------------------------------------------------------------
// 测 include/asg/io/object_factory.h（io 域首个测试文件，2026-09-04）。
// 覆盖：
//   1. 内置注册（构造函数集中注册）可经 create() 创建与转型；未知类型返回空；
//   2. mangled key 防御（P0 旧档候选关闭）：Itanium（"_Z…"）与 MSVC（"?"）
//      形态的类名被 add() 拒绝、不进注册表、create() 返回空；
//      正常 key 仍可注册与创建。
// ---------------------------------------------------------------------------

#include <asg/io/object_factory.h>
#include <asg/nodes/group.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("io/object_factory.h 内置注册与未知类型", "[io][object_factory][serialize]")
{
    asg::ObjectFactory& factory = *asg::ObjectFactory::instance();

    // 内置注册（构造函数集中 add）可创建并转型。
    auto group = factory.create("Group");
    REQUIRE(group != nullptr);
    REQUIRE(group->cast<asg::Group>() != nullptr);

    // 未知类型返回空（不抛异常，输出 warn）。
    REQUIRE(factory.create("NoSuchType_xyz") == nullptr);
}

TEST_CASE("io/object_factory.h mangled key 拒绝", "[io][object_factory][serialize]")
{
    asg::ObjectFactory& factory = *asg::ObjectFactory::instance();

    // Itanium（GCC/Clang demangle 失败回退形态）与 MSVC mangled 形态均拒绝。
    factory.add("_ZN3pls5GroupE", []() -> asg::ref_ptr<asg::Object> { return asg::Group::create(); });
    factory.add("?asg::Group@@", []() -> asg::ref_ptr<asg::Object> { return asg::Group::create(); });
    REQUIRE(factory.create_map().count("_ZN3pls5GroupE") == 0);
    REQUIRE(factory.create_map().count("?asg::Group@@") == 0);
    REQUIRE(factory.create("_ZN3pls5GroupE") == nullptr);

    // 正常 key 仍可注册与创建（注册表未被防御逻辑误伤）。
    factory.add("MyTestNode", []() -> asg::ref_ptr<asg::Object> { return asg::Group::create(); });
    REQUIRE(factory.create("MyTestNode") != nullptr);
}
