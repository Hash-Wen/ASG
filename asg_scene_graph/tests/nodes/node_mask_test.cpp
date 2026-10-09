// ---------------------------------------------------------------------------
// 测 include/asg/nodes/node.h 的**可见性掩码**（数据面）+ include/asg/core/inherit.h
// 的**掩码门**（判定面）—— v5 能力线「可见性剪枝」（2026-10-08，CHANGELOG C42）。
//
// 语义（对齐 VSG `vsg/app/View.h::t_accept`，asg 单点实现见 `Inherit::accept`）：
//   - 节点在其掩码与访问者 `traversal_mask`（并上 `override_mask`）**相交**时才被访问；
//     不相交 ⇒ 该节点及其**整棵子树**都不访问（"组显隐扩散到组下" = 递归前剪枝）；
//   - 进入节点后 `traversal_mask` **先缓存（进入前的值）、再收窄**为
//     `& (override_mask | node.mask())`，访问完**恢复** ⇒ 掩码是**遍历路径上的状态**，
//     节点上不留任何痕迹。⚠️ 缓存与收窄的顺序反了会破坏路径隔离 —— 见 DAG 用例。
//
// 当前覆盖（用例名 → 行为面）：
//   1. 默认（全 `mask_all`）：访问数与不使用掩码一致，且访问后掩码复位。
//   2. 组掩码 = `mask_off` ⇒ 该组与整棵子树跳过，**兄弟组不受影响**（路径隔离）。
//   3. **DAG（共享子节点）**：同一几何挂在"可见组 A"与"不可见组 B"下 ⇒ 访问者只要
//      A 的位时仅经 A 命中一次；换成只要 B 的位则改由 B 命中 —— 且遍历后**共享节点的
//      掩码未被改写**（判定不落到节点上）。这是"多父引用下按路径判定"的常驻证据。
//   4. 收窄语义：位不连续的路径（祖父 bit0 → 父 bit1）即使访问者同时要 bit0|bit1，
//      父节点仍被剪掉（路径上的位必须逐级连续满足）。
//   5. `override_mask` 强制通过：无视节点掩码，且对**整棵子树**有效（包围盒靠它）。
//   6. 非节点对象（`Data`）不受掩码影响（编译期分支 `is_scene_graph_node` 的守卫）。
//
// 说明：期望值一律先落成具名变量再进 REQUIRE —— 避免 Catch2 宏参数里的花括号逗号。
// ---------------------------------------------------------------------------

#include <asg/nodes/node.h>

#include <asg/core/array.h>
#include <asg/core/const_visitor.h>
#include <asg/core/data.h>
#include <asg/core/mask.h>
#include <asg/core/visit.h>
#include <asg/maths/vec3.h>
#include <asg/nodes/compute_bounds.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>

#include <catch2/catch_test_macros.hpp>

namespace
{

// 位约定：bit0 / bit1 代表"两趟遍历"（如主视图 / 阴影视图），互不相交。
constexpr asg::Mask bit0 = 1ull;
constexpr asg::Mask bit1 = 2ull;

// 访问计数访问者：覆写 `apply(const Node&)`（Geometry / Group 等均降级到此），
// 计数后继续 `traverse` 驱动递归（与 ComputeBounds 同款写法）。
class CountNodes : public asg::ConstVisitor
{
public:
    int count = 0;

    void apply(const asg::Node& node) override
    {
        ++count;
        node.traverse(*this);
    }
};

// 非节点对象探针：`Data` 不经场景图掩码门（`Object::is_scene_graph_node == false`）。
class CountData : public asg::ConstVisitor
{
public:
    int count = 0;

    void apply(const asg::Data&) override { ++count; }
};

asg::ref_ptr<asg::Geometry> make_triangle()
{
    auto geometry = asg::Geometry::create();
    geometry->assign(asg::Vec3Array::create({asg::vec3{0.0f, 0.0f, 0.0f},
                                             asg::vec3{1.0f, 0.0f, 0.0f},
                                             asg::vec3{0.0f, 1.0f, 0.0f}}));
    return geometry;
}

} // namespace

TEST_CASE("nodes/node.h 可见性掩码默认全可见：访问数与非掩码路径一致", "[nodes][node][mask]")
{
    auto group = asg::Group::create();
    group->add_child(make_triangle());

    auto root = asg::Group::create();
    root->add_child(group);

    CountNodes visitor;
    root->accept(visitor);

    const int expected = 3; // root + group + geometry
    REQUIRE(visitor.count == expected);
    // 最外层 accept 返回后掩码复位（路径状态不泄漏给调用方）
    REQUIRE(visitor.traversal_mask == asg::mask_all);
}

TEST_CASE("nodes/node.h 组掩码为 0 ⇒ 整棵子树不访问，兄弟不受影响", "[nodes][node][mask][prune]")
{
    auto hidden = asg::Group::create();
    hidden->set_mask(asg::mask_off);
    hidden->add_child(make_triangle());

    auto visible = asg::Group::create();
    visible->add_child(make_triangle());

    auto root = asg::Group::create();
    root->add_child(hidden);
    root->add_child(visible);

    CountNodes visitor;
    root->accept(visitor);

    // root + visible + visible 的几何（hidden 组连其子树整体跳过）
    const int expected = 3;
    REQUIRE(visitor.count == expected);
}

TEST_CASE("nodes/node.h DAG：共享子节点按路径判定（节点上不留状态）", "[nodes][node][mask][dag]")
{
    auto shared = make_triangle();

    auto group_a = asg::Group::create();
    group_a->set_mask(bit0);
    group_a->add_child(shared);

    auto group_b = asg::Group::create();
    group_b->set_mask(bit1);
    group_b->add_child(shared);

    auto root = asg::Group::create();
    root->add_child(group_a);
    root->add_child(group_b);

    SECTION("访问者只要 bit0 ⇒ 仅经 A 路径命中一次")
    {
        CountNodes visitor;
        visitor.traversal_mask = bit0;
        root->accept(visitor);

        const int expected = 3; // root + group_a + shared
        REQUIRE(visitor.count == expected);
    }

    SECTION("访问者只要 bit1 ⇒ 改由 B 路径命中一次")
    {
        CountNodes visitor;
        visitor.traversal_mask = bit1;
        root->accept(visitor);

        const int expected = 3; // root + group_b + shared
        REQUIRE(visitor.count == expected);
    }

    SECTION("两个位都要 ⇒ 两条路径各自成立（共享子树按路径各访问一次）")
    {
        CountNodes visitor;
        visitor.traversal_mask = bit0 | bit1;
        root->accept(visitor);

        // ⚠️ 本用例钉住"先缓存、后收窄"：顺序反了这里会得 3（兄弟看到被收窄的掩码）
        const int expected = 5; // root + A + shared + B + shared
        REQUIRE(visitor.count == expected);
    }

    SECTION("判定不落到节点上：共享节点的掩码与访问者掩码都不被改写")
    {
        CountNodes visitor;
        visitor.traversal_mask = bit0;
        root->accept(visitor);

        REQUIRE(shared->mask() == asg::mask_all);
        REQUIRE(visitor.traversal_mask == bit0);
    }
}

TEST_CASE("nodes/node.h 掩码沿路径收窄：位不连续即被剪", "[nodes][node][mask][narrow]")
{
    auto parent = asg::Group::create();
    parent->set_mask(bit1);
    parent->add_child(make_triangle());

    auto grandparent = asg::Group::create();
    grandparent->set_mask(bit0);
    grandparent->add_child(parent);

    SECTION("祖父 bit0 收窄后与父 bit1 不相交 ⇒ 父节点被剪")
    {
        CountNodes visitor;
        visitor.traversal_mask = bit0 | bit1; // 同时要两位
        grandparent->accept(visitor);

        const int expected = 1; // 仅 grandparent
        REQUIRE(visitor.count == expected);
    }

    SECTION("对照：父掩码与路径掩码一致时正常深入")
    {
        parent->set_mask(bit0);

        CountNodes visitor;
        visitor.traversal_mask = bit0 | bit1;
        grandparent->accept(visitor);

        const int expected = 3; // grandparent + parent + geometry
        REQUIRE(visitor.count == expected);
    }
}

TEST_CASE("nodes/node.h override_mask 强制通过：无视节点掩码且对整棵子树有效", "[nodes][node][mask][override]")
{
    auto hidden = asg::Group::create();
    hidden->set_mask(asg::mask_off);
    hidden->add_child(make_triangle());

    auto root = asg::Group::create();
    root->add_child(hidden);

    SECTION("无 override ⇒ 剪掉隐藏组")
    {
        CountNodes visitor;
        root->accept(visitor);

        const int expected = 1; // 仅 root
        REQUIRE(visitor.count == expected);
    }

    SECTION("override = mask_all ⇒ 整棵子树照常访问")
    {
        CountNodes visitor;
        visitor.override_mask = asg::mask_all;
        root->accept(visitor);

        const int expected = 3; // root + hidden + geometry
        REQUIRE(visitor.count == expected);
    }
}

TEST_CASE("nodes/compute_bounds.h 无视可见性（空间属性不随显隐变化）", "[nodes][compute_bounds][bounds][mask]")
{
    auto hidden = asg::Group::create();
    hidden->set_mask(asg::mask_off);
    hidden->add_child(make_triangle());

    auto root = asg::Group::create();
    root->add_child(hidden);

    // 隐藏组内的几何仍贡献包围盒 ⇒ 相机取景 / glTF `boundingVolume` 不随显隐抖动
    const asg::dbox box = asg::visit<asg::ComputeBounds>(root.get()).bounds;
    REQUIRE(box.valid());
}

TEST_CASE("nodes/node.h 非节点对象（Data）不受掩码影响", "[nodes][node][mask]")
{
    auto array = asg::Vec3Array::create({asg::vec3{0.0f, 0.0f, 0.0f}});

    CountData visitor;
    visitor.traversal_mask = asg::mask_off; // 掩码全 0
    array->accept(visitor);

    const int expected = 1; // Data 不经掩码门（is_scene_graph_node == false）
    REQUIRE(visitor.count == expected);
}
