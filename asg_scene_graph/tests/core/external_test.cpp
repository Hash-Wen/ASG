// ---------------------------------------------------------------------------
// 测 include/asg/core/external.h（External 外部文件对象加载容器）。
// 当前覆盖：三种构造形态、add 占位/实体条目、entries 访问、RTTI/类名、
// accept/traverse 对空与非空外链对象的遍历。
// 深化方向：read/write 序列化 round-trip（需 ObjectFactory + ascii/binary
// 格式 + 外部文件读写，配合 helpers 注册）。
// ---------------------------------------------------------------------------

#include <asg/core/external.h>

#include <asg/core/visitor.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

TEST_CASE("core/external.h External 外部对象容器基本行为", "[core][external]")
{
    // 无参构造 + add：实体条目与空占位条目。
    auto e1 = asg::External::create();
    e1->add(asg::Path{"a.png"}, asg::Object::create());
    e1->add(asg::Path{"b.png"});
    REQUIRE(e1->entries.size() == 2);
    REQUIRE(e1->entries[asg::Path{"a.png"}] != nullptr);
    REQUIRE(e1->entries[asg::Path{"b.png"}] == nullptr);

    // (filename, object) 构造形态。
    auto e2 = asg::External::create(asg::Path{"tex.png"}, asg::Object::create());
    REQUIRE(e2->entries.size() == 1);

    // PathObjects 映射构造形态。
    asg::PathObjects entries{{asg::Path{"m.obj"}, asg::Object::create()}};
    auto e3 = asg::External::create(entries);
    REQUIRE(e3->entries.size() == 1);

    // RTTI / 类名（完整名，序列化写盘 + ObjectFactory 剥前缀兜底）。
    REQUIRE(asg::cast<asg::External>(e2.get()) != nullptr);
    REQUIRE(std::string(e2->class_name()) == "asg::External");

    // accept 派发到 apply(External&)；traverse 逐一 accept 外链对象
    // （空占位条目跳过，非空条目走 Object::accept 默认派发）。
    asg::Visitor v;
    asg::ConstVisitor cv;
    e2->accept(v);
    e2->accept(cv);
    e2->traverse(v);
    e2->traverse(cv);
    e1->traverse(v); // 含空条目，不应崩
}
