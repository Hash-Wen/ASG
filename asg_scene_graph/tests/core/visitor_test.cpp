// ---------------------------------------------------------------------------
// 测 include/pls/core/visitor.h 与 include/pls/core/const_visitor.h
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

#include <pls/core/const_visitor.h>
#include <pls/core/objects.h>
#include <pls/core/value.h>
#include <pls/core/visitor.h>

#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>

#include <pls/app/camera.h>
#include <pls/app/view.h>
#include <pls/app/view_matrix.h>
#include <pls/app/window.h> // 事件构造的 observer_ptr<Window> 需完整 Window

#include <pls/ui/key_event.h>
#include <pls/ui/pointer_event.h>
#include <pls/ui/scroll_wheel_event.h>
#include <pls/ui/window_event.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("core/visitor.h 降级转调：Node/数据域链", "[core][visitor][dispatch]")
{
    auto group = pls::Group::create();
    auto geometry = pls::Geometry::create();
    auto camera = pls::Camera::create();
    auto view = pls::View::create();

    // a) 只覆写 apply(Node&)：Group/Geometry/Camera/View 沿链全部收到。
    struct NodeCollector : pls::Visitor
    {
        int nodes = 0;
        void apply(pls::Node&) override { ++nodes; }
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
    struct PreciseCollector : pls::Visitor
    {
        int groups = 0;
        int geometries = 0;
        int nodes = 0;
        void apply(pls::Group&) override { ++groups; }
        void apply(pls::Geometry&) override { ++geometries; }
        void apply(pls::Node&) override { ++nodes; }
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
    struct MatrixOnlyCollector : pls::Visitor
    {
        int matrices = 0;
        void apply(pls::ViewMatrix&) override { ++matrices; }
    };
    MatrixOnlyCollector moc;
    pls::LookAt look_at;
    look_at.accept(moc);
    REQUIRE(moc.matrices == 1);

    // e) Data 兜底：Value::accept 手动派发 apply(Data&)，覆写 Data&/Object& 均可达。
    auto objs = pls::Objects::create();
    objs->add_child(pls::Value<int>::create(42));
    struct DataCollector : pls::Visitor
    {
        int datas = 0;
        int objects = 0;
        void apply(pls::Data&) override { ++datas; }
        void apply(pls::Object&) override { ++objects; }
    };
    DataCollector dc;
    objs->traverse(dc); // Value accept → apply(Data&) 精确命中
    REQUIRE(dc.datas == 1);
    REQUIRE(dc.objects == 0);
    struct ObjectOnlyCollector : pls::Visitor
    {
        int objects = 0;
        void apply(pls::Object&) override { ++objects; }
    };
    ObjectOnlyCollector oc;
    objs->traverse(oc); // apply(Data&) → 转调 apply(Object&) 命中（补链后可达）
    REQUIRE(oc.objects == 1);
}

TEST_CASE("core/visitor.h 降级转调：ui 事件域链", "[core][visitor][dispatch]")
{
    // 只覆写 apply(WindowEvent&)：12 个事件类型（WindowEvent + 11 派生叶）全部收到。
    struct WindowCollector : pls::Visitor
    {
        int windows = 0;
        void apply(pls::WindowEvent&) override { ++windows; }
    };
    WindowCollector wc;

    pls::Window* window = nullptr;
    const pls::time_point t{};

    pls::WindowEvent window_event(window, t);
    window_event.accept(wc);
    REQUIRE(wc.windows == 1);

    pls::CloseWindowEvent close(window, t);
    close.accept(wc);
    REQUIRE(wc.windows == 2);
    pls::FocusInEvent focus_in(window, t);
    focus_in.accept(wc);
    REQUIRE(wc.windows == 3);
    pls::FocusOutEvent focus_out(window, t);
    focus_out.accept(wc);
    REQUIRE(wc.windows == 4);

    pls::PointerEvent pointer(window, t, 0, 0, pls::BUTTON_MASK_OFF);
    pointer.accept(wc);
    REQUIRE(wc.windows == 5);
    pls::ButtonPressEvent press(window, t, 0, 0, pls::BUTTON_MASK_1, 1);
    press.accept(wc);
    REQUIRE(wc.windows == 6);
    pls::ButtonReleaseEvent release(window, t, 0, 0, pls::BUTTON_MASK_OFF, 1);
    release.accept(wc);
    REQUIRE(wc.windows == 7);
    pls::MoveEvent move(window, t, 0, 0, pls::BUTTON_MASK_OFF);
    move.accept(wc);
    REQUIRE(wc.windows == 8);

    pls::KeyEvent key(window, t, pls::KEY_Undefined, pls::KEY_Undefined, pls::MODKEY_OFF);
    key.accept(wc);
    REQUIRE(wc.windows == 9);
    pls::KeyPressEvent key_press(window, t, pls::KEY_Space, pls::KEY_Space, pls::MODKEY_OFF);
    key_press.accept(wc);
    REQUIRE(wc.windows == 10);
    pls::KeyReleaseEvent key_release(window, t, pls::KEY_Space, pls::KEY_Space, pls::MODKEY_OFF);
    key_release.accept(wc);
    REQUIRE(wc.windows == 11);

    pls::ScrollWheelEvent scroll(window, t, pls::vec3{});
    scroll.accept(wc);
    REQUIRE(wc.windows == 12);
}

TEST_CASE("core/const_visitor.h 降级转调：const 链对称", "[core][visitor][const][dispatch]")
{
    // ConstVisitor 只覆盖节点/数据/视图类型：覆写 apply(const Node&) 收全部 Node 派生。
    struct ConstNodeCollector : pls::ConstVisitor
    {
        int nodes = 0;
        void apply(const pls::Node&) override { ++nodes; }
    };
    ConstNodeCollector cnc;

    auto group = pls::Group::create();
    auto geometry = pls::Geometry::create();
    auto camera = pls::Camera::create();
    auto view = pls::View::create();

    geometry->accept(cnc);
    camera->accept(cnc);
    group->accept(cnc);
    view->accept(cnc); // View → Group → Node
    REQUIRE(cnc.nodes == 4);

    // const 精确优先：覆写 apply(const ViewMatrix&) 收到 LookAt。
    struct ConstMatrixCollector : pls::ConstVisitor
    {
        int matrices = 0;
        void apply(const pls::ViewMatrix&) override { ++matrices; }
    };
    ConstMatrixCollector cmc;
    const pls::LookAt look_at;
    look_at.accept(cmc);
    REQUIRE(cmc.matrices == 1);
}
