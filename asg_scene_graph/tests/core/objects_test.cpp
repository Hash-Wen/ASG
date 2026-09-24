// ---------------------------------------------------------------------------
// 测 include/pls/core/objects.h（Objects：无类型约束的 Object 集合容器）。
// 当前覆盖：预分配构造、add_child/children 访问、accept/traverse 触达子对象、
// RTTI/类名。深化方向：read/write 序列化 round-trip（child 任意 Object 类型）。
// ---------------------------------------------------------------------------

#include <pls/core/objects.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

TEST_CASE("core/objects.h Object 集合容器", "[core][objects]")
{
    // 预分配构造。
    auto pre = pls::Objects::create(3);
    REQUIRE(pre->children.size() == 3);

    // add_child + children 访问。
    auto objs = pls::Objects::create();
    objs->add_child(pls::Object::create());
    objs->add_child(pls::Object::create());
    REQUIRE(objs->children.size() == 2);

    // RTTI / 类名。
    REQUIRE(pls::cast<pls::Objects>(objs.get()) != nullptr);
    REQUIRE(std::string(objs->class_name()) == "pls::Objects");

    // accept 派发到 apply(Objects&)；traverse 逐一 accept 子对象
    // （Object::accept 默认分派 apply(Object&)，此处统计触达次数）。
    struct CountingVisitor : pls::Visitor
    {
        int count = 0;
        void apply(pls::Object&) override { ++count; }
    };

    pls::Visitor v;
    pls::ConstVisitor cv;
    objs->accept(v);
    objs->accept(cv);

    CountingVisitor counter;
    objs->traverse(counter);
    REQUIRE(counter.count == 2);
}
