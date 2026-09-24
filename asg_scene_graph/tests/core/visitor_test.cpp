// ---------------------------------------------------------------------------
// 测 include/asg/core/visitor.h 与 include/asg/core/const_visitor.h
// （P1-V，2026-09-04 专项配套）。
//
// 当前覆盖：
//   1. 降级转调链（VSG 语义）：只覆写祖先 apply 能收到派生叶子；
//      覆写精确类型优先命中、不上抛不重复。
//   2. 全链覆盖矩阵：Node 域（Group/Geometry/Camera/View）、视图策略域
//      （LookAt→ViewMatrix）、Data 兜底（Value accept → apply(Data&) → Object&）、
//      ui 事件域（12 个事件类型 → apply(WindowEvent&)）。
//   3. ConstVisitor 对称（const 链同构）。
// ---------------------------------------------------------------------------

#include <asg/core/const_visitor.h>
#include <asg/core/objects.h>
#include <asg/core/value.h>
#include <asg/core/visitor.h>

#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>

#include <asg/app/camera.h>
#include <asg/app/view.h>
#include <asg/app/view_matrix.h>
#include <asg/app/window.h> // 事件构造的 observer_ptr<Window> 需完整 Window

#include <asg/ui/key_event.h>
#include <asg/ui/pointer_event.h>
#include <asg/ui/scroll_wheel_event.h>
#include <asg/ui/window_event.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("core/visitor.h 降级转调：Node/数据域链", "[core][visitor][dispatch]")
{
    auto group = asg::Group::create();
    auto geometry = asg::Geometry::create();
    auto camera = asg::Camera::create();
    auto view = asg::View::create();

    // a) 只覆写 apply(Node&)：Group/Geometry/Camera/View 沿链全部收到。
    struct NodeCollector : asg::Visitor
    {
        int nodes = 0;
        void apply(asg::Node&) override { ++nodes; }
    };
    NodeCollector nc;
    geometry->accept(nc);
    REQUIRE(nc.nodes == 1);
    camera->accept(nc);
    REQUIRE(nc.nodes == 2);
    group->accept(nc); // apply(Group&) → Node&
    REQUIRE(nc.nodes == 3);
    view->accept(nc); // apply(View&) → Group& → Node&（多级链）
    REQUIRE(nc.nodes == 4);

    // b) 精确优先：覆写 Group/Geometry/Node 的访问者，叶子不重复、不上抛。
    struct PreciseCollector : asg::Visitor
    {
        int groups = 0;
        int geometries = 0;
        int nodes = 0;
        void apply(asg::Group&) override { ++groups; }
        void apply(asg::Geometry&) override { ++geometries; }
        void apply(asg::Node&) override { ++nodes; }
    };
    PreciseCollector pc;
    geometry->accept(pc); // 精确命中 apply(Geometry&)，不落到 Node
    REQUIRE(pc.geometries == 1);
    REQUIRE(pc.nodes == 0);
    group->accept(pc);
    REQUIRE(pc.groups == 1);
    view->accept(pc); // View 无覆写 → 基类 apply(View&) 自动转调 apply(Group&)
    REQUIRE(pc.groups == 2);
    REQUIRE(pc.nodes == 0);
    camera->accept(pc); // Camera 无覆写 → 沿链落到 apply(Node&)
    REQUIRE(pc.nodes == 1);

    // d) 视图策略域：LookAt → ViewMatrix 链。
    struct MatrixOnlyCollector : asg::Visitor
    {
        int matrices = 0;
        void apply(asg::ViewMatrix&) override { ++matrices; }
    };
    MatrixOnlyCollector moc;
    asg::LookAt look_at;
    look_at.accept(moc);
    REQUIRE(moc.matrices == 1);

    // e) Data 兜底：Value::accept 手动派发 apply(Data&)，覆写 Data&/Object& 均可达。
    auto objs = asg::Objects::create();
    objs->add_child(asg::Value<int>::create(42));
    struct DataCollector : asg::Visitor
    {
        int datas = 0;
        int objects = 0;
        void apply(asg::Data&) override { ++datas; }
        void apply(asg::Object&) override { ++objects; }
    };
    DataCollector dc;
    objs->traverse(dc); // Value accept → apply(Data&) 精确命中
    REQUIRE(dc.datas == 1);
    REQUIRE(dc.objects == 0);
    struct ObjectOnlyCollector : asg::Visitor
    {
        int objects = 0;
        void apply(asg::Object&) override { ++objects; }
    };
    ObjectOnlyCollector oc;
    objs->traverse(oc); // apply(Data&) → 转调 apply(Object&) 命中（补链后可达）
    REQUIRE(oc.objects == 1);
}

TEST_CASE("core/visitor.h 降级转调：ui 事件域链", "[core][visitor][dispatch]")
{
    // 只覆写 apply(WindowEvent&)：12 个事件类型（WindowEvent + 11 派生叶）全部收到。
    struct WindowCollector : asg::Visitor
    {
        int windows = 0;
        void apply(asg::WindowEvent&) override { ++windows; }
    };
    WindowCollector wc;

    asg::Window* window = nullptr;
    const asg::time_point t{};

    asg::WindowEvent window_event(window, t);
    window_event.accept(wc);
    REQUIRE(wc.windows == 1);

    asg::CloseWindowEvent close(window, t);
    close.accept(wc);
    REQUIRE(wc.windows == 2);
    asg::FocusInEvent focus_in(window, t);
    focus_in.accept(wc);
    REQUIRE(wc.windows == 3);
    asg::FocusOutEvent focus_out(window, t);
    focus_out.accept(wc);
    REQUIRE(wc.windows == 4);

    asg::PointerEvent pointer(window, t, 0, 0, asg::BUTTON_MASK_OFF);
    pointer.accept(wc);
    REQUIRE(wc.windows == 5);
    asg::ButtonPressEvent press(window, t, 0, 0, asg::BUTTON_MASK_1, 1);
    press.accept(wc);
    REQUIRE(wc.windows == 6);
    asg::ButtonReleaseEvent release(window, t, 0, 0, asg::BUTTON_MASK_OFF, 1);
    release.accept(wc);
    REQUIRE(wc.windows == 7);
    asg::MoveEvent move(window, t, 0, 0, asg::BUTTON_MASK_OFF);
    move.accept(wc);
    REQUIRE(wc.windows == 8);

    asg::KeyEvent key(window, t, asg::KEY_Undefined, asg::KEY_Undefined, asg::MODKEY_OFF);
    key.accept(wc);
    REQUIRE(wc.windows == 9);
    asg::KeyPressEvent key_press(window, t, asg::KEY_Space, asg::KEY_Space, asg::MODKEY_OFF);
    key_press.accept(wc);
    REQUIRE(wc.windows == 10);
    asg::KeyReleaseEvent key_release(window, t, asg::KEY_Space, asg::KEY_Space, asg::MODKEY_OFF);
    key_release.accept(wc);
    REQUIRE(wc.windows == 11);

    asg::ScrollWheelEvent scroll(window, t, asg::vec3{});
    scroll.accept(wc);
    REQUIRE(wc.windows == 12);
}

TEST_CASE("core/const_visitor.h 降级转调：const 链对称", "[core][visitor][const][dispatch]")
{
    // ConstVisitor 只覆盖节点/数据/视图类型：覆写 apply(const Node&) 收全部 Node 派生。
    struct ConstNodeCollector : asg::ConstVisitor
    {
        int nodes = 0;
        void apply(const asg::Node&) override { ++nodes; }
    };
    ConstNodeCollector cnc;

    auto group = asg::Group::create();
    auto geometry = asg::Geometry::create();
    auto camera = asg::Camera::create();
    auto view = asg::View::create();

    geometry->accept(cnc);
    camera->accept(cnc);
    group->accept(cnc);
    view->accept(cnc); // View → Group → Node
    REQUIRE(cnc.nodes == 4);

    // const 精确优先：覆写 apply(const ViewMatrix&) 收到 LookAt。
    struct ConstMatrixCollector : asg::ConstVisitor
    {
        int matrices = 0;
        void apply(const asg::ViewMatrix&) override { ++matrices; }
    };
    ConstMatrixCollector cmc;
    const asg::LookAt look_at;
    look_at.accept(cmc);
    REQUIRE(cmc.matrices == 1);
}
