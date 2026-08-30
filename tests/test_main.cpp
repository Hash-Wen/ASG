// 单元测试入口。
//
// 测试策略：
// - 当前处于「最小可用 Viewer」阶段，M1（nodes 域）已完成 Node/Group/Geometry，
//   M2（app 域）已完成 Camera/View。
// - 本文件覆盖已实现模块的针对性测试：core 的 type_name、nodes 的场景图遍历与
//   Geometry 顶点存取、app 的 Camera 矩阵与 View 配对。
// - 后续随 roadmap（M3~M5）推进，按模块逐步补充测试。

#include <pls/app/camera.h>
#include <pls/app/view.h>
#include <pls/core/type_name.h>
#include <pls/core/visitor.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

TEST_CASE("type_name 返回可读类型名", "[core][type_name]")
{
    REQUIRE(pls::type_name<int>() == "int");
    REQUIRE(pls::type_name<float>() == "float");
    REQUIRE(pls::type_name<double>() == "double");
}

// M1 验收：能构建 Group -> [Geometry, Group -> Geometry] 树，Visitor 遍历能触达所有叶子。
TEST_CASE("M1 场景图遍历触达所有叶子", "[nodes][group][geometry]")
{
    // 场景树：root(Group) -> [ geom1(Geometry), sub(Group) -> geom2(Geometry) ]。
    auto geom1 = pls::Geometry::create(pls::Geometry::Vertices{
        {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}},
        {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
        {{0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}},
    });

    auto geom2 = pls::Geometry::create(pls::Geometry::Vertices{
        {{-1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f}},
        {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 1.0f}},
        {{0.0f, -1.0f, 0.0f}, {1.0f, 0.0f, 1.0f}},
    });

    auto sub = pls::Group::create();
    sub->add_child(geom2);

    auto root = pls::Group::create();
    root->add_child(geom1);
    root->add_child(sub);

    // 统计访问者：覆写关心的 Group / Geometry 重载。apply(Group&) 内显式调用
    // traverse 递归下钻（VSG 语义：accept 只做一次双重派发，递归由访问者驱动）。
    struct CountingVisitor : pls::Visitor
    {
        int group_count = 0;
        int geometry_count = 0;

        void apply(pls::Group& group) override
        {
            ++group_count;
            group.traverse(*this);
        }

        void apply(pls::Geometry&) override { ++geometry_count; }
    } visitor;

    root->accept(visitor);

    REQUIRE(visitor.group_count == 2);     // root + sub
    REQUIRE(visitor.geometry_count == 2);  // geom1 + geom2
}

// Geometry 顶点数组：构造注入、只读访问、assign 替换（move 语义）。
TEST_CASE("Geometry 顶点数组存取", "[nodes][geometry]")
{
    pls::Geometry::Vertices verts{
        {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}},
        {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
        {{0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}},
    };

    auto geom = pls::Geometry::create(verts);

    REQUIRE(geom->vertices().size() == 3);
    REQUIRE(geom->vertices()[0].position == pls::vec3{0.0f, 0.0f, 0.0f});
    REQUIRE(geom->vertices()[0].color == pls::vec3{1.0f, 0.0f, 0.0f});

    // assign 替换顶点数组（move 语义）。
    geom->assign(pls::Geometry::Vertices{
        {{0.5f, 0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}},
    });

    REQUIRE(geom->vertices().size() == 1);
    REQUIRE(geom->vertices()[0].position == pls::vec3{0.5f, 0.5f, 0.5f});
}

// M2 验收：Camera 能产出投影/视图矩阵（复用 maths::perspective/lookAt）。
TEST_CASE("Camera 投影与视图矩阵", "[app][camera]")
{
    auto camera = pls::Camera::create();

    // 默认单位矩阵。
    REQUIRE(camera->projection_matrix() == pls::mat4{});

    // 反深度透视投影：m(2,3) = -1（透视符号项）、m(3,3) = 0（透视除法项）。
    camera->set_perspective(1.5707963f, 1.0f, 0.1f, 100.0f);
    REQUIRE(camera->projection_matrix()(2, 3) == -1.0f);
    REQUIRE(camera->projection_matrix()(3, 3) == 0.0f);

    // 视图矩阵：lookAt 把 eye 变换到原点。
    const pls::vec3 eye{0.0f, 0.0f, 1.0f};
    camera->set_look_at(eye, pls::vec3{0.0f, 0.0f, 0.0f}, pls::vec3{0.0f, 1.0f, 0.0f});
    const pls::vec3 transformed = camera->view_matrix() * eye;
    REQUIRE(transformed[0] == Catch::Approx(0.0f).margin(1e-5f));
    REQUIRE(transformed[1] == Catch::Approx(0.0f).margin(1e-5f));
    REQUIRE(transformed[2] == Catch::Approx(0.0f).margin(1e-5f));
}

// M2 验收：View 能配对相机与场景子图。
TEST_CASE("View 配对相机与场景子图", "[app][view]")
{
    auto camera = pls::Camera::create();
    auto scene = pls::Group::create();
    scene->add_child(pls::Geometry::create(pls::Geometry::Vertices{
        {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}},
        {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
        {{0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}},
    }));

    auto view = pls::View::create(camera, scene);

    // 相机配对正确。
    REQUIRE(view->camera() == camera);

    // 场景子图作为子节点加入（View 继承 Group）。
    REQUIRE(view->children().size() == 1);
    REQUIRE(view->children()[0] == scene);

    // 替换相机。
    auto camera2 = pls::Camera::create();
    view->set_camera(camera2);
    REQUIRE(view->camera() == camera2);
}
