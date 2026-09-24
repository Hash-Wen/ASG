// ---------------------------------------------------------------------------
// 测 include/pls/core/visit.h（族 5 派发族补测，2026-09-04）。
// 覆盖：两族 × 5 重载 = 10 个——「构造新 visitor 按值返回」5 个（区间/单对象
// ref_ptr/单对象裸指针/常量容器/非常量容器）+「复用 visitor 返回引用」5 个
// （断言 & 返回 == &传入、可跨调用累加）；另覆盖空指针/空容器安全路径。
// ---------------------------------------------------------------------------

#include <pls/core/visit.h>
#include <pls/core/visitor.h>

#include <catch2/catch_test_macros.hpp>

#include <vector>

TEST_CASE("core/visit.h 构造新 visitor：五重载", "[core][visit][dispatch]")
{
    struct CountVisitor : pls::Visitor
    {
        int count = 0;
        void apply(pls::Object&) override { ++count; }
    };

    auto a = pls::Object::create();
    auto b = pls::Object::create();

    // 1) 迭代器区间 [begin, end)。
    std::vector<pls::ref_ptr<pls::Object>> objs{a, b};
    REQUIRE(pls::visit<CountVisitor>(objs.begin(), objs.end()).count == 2);

    // 2) 单对象（ref_ptr 形式）。
    REQUIRE(pls::visit<CountVisitor>(a).count == 1);

    // 3) 单对象（裸指针形式）。
    REQUIRE(pls::visit<CountVisitor>(b.get()).count == 1);

    // 4) 常量容器。
    const std::vector<pls::ref_ptr<pls::Object>> c_objs{a, b};
    REQUIRE(pls::visit<CountVisitor>(c_objs).count == 2);

    // 5) 非常量容器。
    std::vector<pls::ref_ptr<pls::Object>> m_objs{a, b, a};
    REQUIRE(pls::visit<CountVisitor>(m_objs).count == 3);
}

TEST_CASE("core/visit.h 复用 visitor：五重载可累加", "[core][visit][dispatch]")
{
    struct CountVisitor : pls::Visitor
    {
        int count = 0;
        void apply(pls::Object&) override { ++count; }
    };

    auto a = pls::Object::create();
    auto b = pls::Object::create();
    std::vector<pls::ref_ptr<pls::Object>> objs{a, b};
    const std::vector<pls::ref_ptr<pls::Object>> c_objs{a};

    CountVisitor v;
    // 每步都返回同一 visitor 的引用。
    REQUIRE(&pls::visit(v, a) == &v);                    // ref_ptr 单对象
    REQUIRE(&pls::visit(v, b.get()) == &v);              // 裸指针单对象
    REQUIRE(&pls::visit(v, objs) == &v);                 // 非常量容器
    REQUIRE(&pls::visit(v, c_objs) == &v);               // 常量容器
    REQUIRE(&pls::visit(v, objs.begin(), objs.end()) == &v); // 迭代器区间
    // 跨调用累加：1 + 1 + 2 + 1 + 2。
    REQUIRE(v.count == 7);

    // 空指针 / 空容器路径：无操作、不崩溃。
    pls::Object* nil = nullptr;
    pls::ref_ptr<pls::Object> empty_ref;
    std::vector<pls::ref_ptr<pls::Object>> empty;
    pls::visit(v, nil);
    pls::visit(v, empty_ref);
    pls::visit(v, empty);
    pls::visit(v, empty.begin(), empty.end());
    REQUIRE(v.count == 7);
}
