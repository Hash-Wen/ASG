// ---------------------------------------------------------------------------
// 测 include/pls/core/copy_op.h（族 2 Object 族补测，2026-09-04）。
// 覆盖：
//   1. CopyOp 空映射表（无 duplicate_）→ operator() 返回原对象（浅拷贝路径）；
//   2. Duplicate 映射表基本操作（insert/find/contains/operator[]/clear/reset）；
//   3. 图共享克隆：同一子节点在父容器出现两次 → 深克隆后两处指向同一份克隆
//      （同源只克隆一次），且 Duplicate 表登记了该映射。
// ---------------------------------------------------------------------------

#include <pls/core/copy_op.h>
#include <pls/nodes/group.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("core/copy_op.h 浅拷贝与 Duplicate 表操作", "[core][copy_op]")
{
    // 无映射表：CopyOp 为假、operator() 直接返回原对象。
    const pls::CopyOp empty_cop;
    REQUIRE_FALSE(static_cast<bool>(empty_cop));
    auto group = pls::Group::create();
    pls::ref_ptr<pls::Group> back = empty_cop(group);
    REQUIRE(back == group);

    // Duplicate 表：insert 空条目 → find 命中空 → operator[] 预登记。
    // Duplicate 非 Inherit 派生（无 Duplicate::create），直接构造入 ref_ptr。
    pls::ref_ptr<pls::Duplicate> dup(new pls::Duplicate);
    auto child = pls::Group::create();
    dup->insert(child.get());
    REQUIRE(dup->contains(child.get()));
    REQUIRE(dup->find(child.get()) != dup->end());
    REQUIRE(dup->size() == 1);
    REQUIRE(dup->operator[](child.get()) == nullptr); // 空条目
    dup->reset();                                     // 释放全部克隆引用
    dup->clear();
    REQUIRE(dup->size() == 0);
}

TEST_CASE("core/copy_op.h 图共享：同源只克隆一份", "[core][copy_op]")
{
    // 同一子节点被父容器引用两次。
    auto shared = pls::Group::create();
    auto root = pls::Group::create();
    root->add_child(shared);
    root->add_child(shared);

    pls::CopyOp copyop;
    copyop.duplicate_ = pls::ref_ptr<pls::Duplicate>(new pls::Duplicate);
    // CopyOp 语义：只有登记进 Duplicate 表的对象才会被深克隆（浅拷贝集之外
    // 的节点克隆后仍引用原对象）；登记共享子节点使其进入克隆集。
    copyop.duplicate_->insert(shared.get());
    auto root2 = root->clone(copyop).cast<pls::Group>();
    REQUIRE(root2 != nullptr);
    REQUIRE(root2 != root);

    const auto& children = root2->children();
    REQUIRE(children.size() == 2);
    REQUIRE(children[0] != nullptr);
    // 同源两处引用 → 克隆为同一对象（共享一份克隆）。
    REQUIRE(children[0].get() == children[1].get());
    // 且确实是克隆，不是原对象。
    REQUIRE(children[0].get() != shared.get());
    // Duplicate 表登记 shared → 克隆对象。
    auto itr = copyop.duplicate_->find(shared.get());
    REQUIRE(itr != copyop.duplicate_->end());
    REQUIRE(itr->second == children[0]);
}
