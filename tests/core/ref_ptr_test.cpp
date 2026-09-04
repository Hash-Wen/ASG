// ---------------------------------------------------------------------------
// 测 include/pls/core/ref_ptr.h（族 6 配套，P1-3 收尾 2026-09-04）。
//
// 背景：带参 reset(T*)（不 ref 的"所有权转移"）已移除——它取名与
// std::shared_ptr 冲突、本质是 move；改为对齐 VSG：新增持有统一走
// operator=(T*)（ref 新指针后 unref 旧指针），无参 reset() 仅清空。
//
// 当前覆盖：
//   1. operator=(T*)：裸指针持有 +1、换绑时旧引用释放、p = nullptr 清空；
//   2. 自赋值/同址 guard：operator=(自身.get())、模板 upcast 同址二次赋值
//      引用计数不变；
//   3. 无参 reset()（std 语义）与 move 所有权转移的计数守恒。
// ---------------------------------------------------------------------------

#include <pls/core/ref_ptr.h>
#include <pls/nodes/node.h>

#include <catch2/catch_test_macros.hpp>

#include <utility>

TEST_CASE("core/ref_ptr.h operator=(T*) 持有赋值与清空", "[core][ref_ptr][reference_count]")
{
    // 裸对象初始计数为 0，operator=(T*) 接管并 ref → 1。
    auto* raw = new pls::Object;
    REQUIRE(raw->reference_count() == 0);
    pls::ref_ptr<pls::Object> a;
    a = raw;
    REQUIRE(a.get() == raw);
    REQUIRE(a->reference_count() == 1);
    REQUIRE(static_cast<bool>(a));

    // 换绑：新对象被持有，旧对象随之释放（旧指针已析构，不再触碰）。
    auto* raw2 = new pls::Object;
    a = raw2;
    REQUIRE(a->reference_count() == 1);

    // p = nullptr 等价清空（走 operator=(T*)），持有的 raw2 释放。
    a = nullptr;
    REQUIRE(a.get() == nullptr);
    REQUIRE(!a);

    // 同址 guard：对自身持有的指针再次 operator=(T*)，计数不变、无重复 ref。
    auto self = pls::Object::create(); // create 后计数 1
    REQUIRE(self->reference_count() == 1);
    self = self.get();
    REQUIRE(self->reference_count() == 1);
    self.reset();
    REQUIRE(self == nullptr);
}

TEST_CASE("core/ref_ptr.h 无参 reset / move 转移 / upcast 同址 guard", "[core][ref_ptr][reference_count]")
{
    // 无参 reset()（std 语义）：仅释放自身持有的引用并置空。
    auto o = pls::Object::create();
    auto q = o; // 拷贝共享：计数 2
    REQUIRE(o->reference_count() == 2);
    q.reset();
    REQUIRE(o->reference_count() == 1);
    REQUIRE(q == nullptr);

    // move 所有权转移：不增不减，计数守恒。
    auto m = pls::Object::create();
    REQUIRE(m->reference_count() == 1);
    pls::ref_ptr<pls::Object> n;
    n = std::move(m);
    REQUIRE(m == nullptr);
    REQUIRE(n->reference_count() == 1);

    // 模板 upcast 赋值（ref_ptr<Node> → ref_ptr<Object>）ref 到 2；
    // 同址二次赋值走 guard 直接返回，计数仍 2。
    auto node = pls::Node::create();
    REQUIRE(node->reference_count() == 1);
    pls::ref_ptr<pls::Object> obj;
    obj = node;
    REQUIRE(node->reference_count() == 2);
    obj = node;
    REQUIRE(node->reference_count() == 2);
    obj.reset();
    REQUIRE(node->reference_count() == 1);
}
