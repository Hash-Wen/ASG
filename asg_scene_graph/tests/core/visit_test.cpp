// ---------------------------------------------------------------------------
// 测 include/asg/core/visit.h（族 5 派发族补测，2026-09-04）。
// 覆盖：两族 × 5 重载 = 10 个——「构造新 visitor 按值返回」5 个（区间/单对象
// ref_ptr/单对象裸指针/常量容器/非常量容器）+「复用 visitor 返回引用」5 个
// （断言 & 返回 == &传入、可跨调用累加）；另覆盖空指针/空容器安全路径。
// ---------------------------------------------------------------------------

#include <asg/core/visit.h>
#include <asg/core/visitor.h>

#include <catch2/catch_test_macros.hpp>

#include <vector>

TEST_CASE("core/visit.h 构造新 visitor：五重载", "[core][visit][dispatch]")
{
    struct CountVisitor : asg::Visitor
    {
        int count = 0;
        void apply(asg::Object&) override { ++count; }
    };

    auto a = asg::Object::create();
    auto b = asg::Object::create();

    // 1) 迭代器区间 [begin, end)。
    std::vector<asg::ref_ptr<asg::Object>> objs{a, b};
    REQUIRE(asg::visit<CountVisitor>(objs.begin(), objs.end()).count == 2);

    // 2) 单对象（ref_ptr 形式）。
    REQUIRE(asg::visit<CountVisitor>(a).count == 1);

    // 3) 单对象（裸指针形式）。
    REQUIRE(asg::visit<CountVisitor>(b.get()).count == 1);

    // 4) 常量容器。
    const std::vector<asg::ref_ptr<asg::Object>> c_objs{a, b};
    REQUIRE(asg::visit<CountVisitor>(c_objs).count == 2);

    // 5) 非常量容器。
    std::vector<asg::ref_ptr<asg::Object>> m_objs{a, b, a};
    REQUIRE(asg::visit<CountVisitor>(m_objs).count == 3);
}

TEST_CASE("core/visit.h 复用 visitor：五重载可累加", "[core][visit][dispatch]")
{
    struct CountVisitor : asg::Visitor
    {
        int count = 0;
        void apply(asg::Object&) override { ++count; }
    };

    auto a = asg::Object::create();
    auto b = asg::Object::create();
    std::vector<asg::ref_ptr<asg::Object>> objs{a, b};
    const std::vector<asg::ref_ptr<asg::Object>> c_objs{a};

    CountVisitor v;
    // 每步都返回同一 visitor 的引用。
    REQUIRE(&asg::visit(v, a) == &v);                    // ref_ptr 单对象
    REQUIRE(&asg::visit(v, b.get()) == &v);              // 裸指针单对象
    REQUIRE(&asg::visit(v, objs) == &v);                 // 非常量容器
    REQUIRE(&asg::visit(v, c_objs) == &v);               // 常量容器
    REQUIRE(&asg::visit(v, objs.begin(), objs.end()) == &v); // 迭代器区间
    // 跨调用累加：1 + 1 + 2 + 1 + 2。
    REQUIRE(v.count == 7);

    // 空指针 / 空容器路径：无操作、不崩溃。
    asg::Object* nil = nullptr;
    asg::ref_ptr<asg::Object> empty_ref;
    std::vector<asg::ref_ptr<asg::Object>> empty;
    asg::visit(v, nil);
    asg::visit(v, empty_ref);
    asg::visit(v, empty);
    asg::visit(v, empty.begin(), empty.end());
    REQUIRE(v.count == 7);
}
