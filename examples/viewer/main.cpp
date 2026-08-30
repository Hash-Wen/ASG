// M5 验收示例：三行核心逻辑出窗渲染。构建两个彩色三角形（位置不同 + 颜色不同），
// 经 Viewer 打通「开窗 → 场景图 → Camera/MVP → 渲染」的端到端链路。
// 点击关闭按钮或按 Esc 退出。渲染后端在下方 window_traits().backend 写死。

#include <pls/app/camera.h>
#include <pls/app/viewer.h>
#include <pls/backend/render_engine.h>
#include <pls/maths/vec3.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>

#include <utility>

namespace
{

// 构建场景：两个彩色三角形，位置与颜色各不相同，验证「多 Geometry 各归其位」。
pls::ref_ptr<pls::Node> build_scene()
{
    pls::Geometry::Vertices left_triangle = {
        {{-0.6f, -0.4f, 0.0f}, {1.0f, 0.0f, 0.0f}},
        {{-0.2f, -0.4f, 0.0f}, {0.0f, 1.0f, 0.0f}},
        {{-0.4f, 0.4f, 0.0f}, {0.0f, 0.0f, 1.0f}},
    };

    pls::Geometry::Vertices right_triangle = {
        {{0.2f, -0.4f, 0.0f}, {1.0f, 1.0f, 0.0f}},
        {{0.6f, -0.4f, 0.0f}, {0.0f, 1.0f, 1.0f}},
        {{0.4f, 0.4f, 0.0f}, {1.0f, 0.0f, 1.0f}},
    };

    auto root = pls::Group::create();
    root->add_child(pls::Geometry::create(std::move(left_triangle)));
    root->add_child(pls::Geometry::create(std::move(right_triangle)));
    return root;
}

} // namespace

int main()
{
    // 相机：反深度透视 + 观察原点（fov 60°，aspect 16:9 与默认窗口 1280x720 匹配）。
    auto camera = pls::Camera::create();
    camera->set_perspective(3.14159265f / 3.0f, 16.0f / 9.0f, 0.1f, 100.0f);
    camera->set_look_at(pls::vec3{0.0f, 0.0f, 2.0f}, pls::vec3{0.0f, 0.0f, 0.0f}, pls::vec3{0.0f, 1.0f, 0.0f});

    // 三行核心逻辑：创建 Viewer → 绑定视图 → 运行。
    auto viewer = pls::Viewer::create();
    viewer->window_traits().backend = pls::RenderEngine::Backend::Vulkan; // 渲染后端写死于此，想换改这一行
    viewer->set_view(camera, build_scene());
    viewer->run();

    return 0;
}
