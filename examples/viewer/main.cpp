// M5 验收示例：三行核心逻辑出窗渲染。构建两个彩色三角形（位置不同 + 颜色不同），
// 经 Viewer 打通「开窗 → 场景图 → Camera/MVP → 渲染」的端到端链路。
// B3 相机交互：注册 CloseHandler（Esc 退出）+ Trackball（鼠标/键盘相机交互）。
// 点击关闭按钮或按 Esc 退出。渲染后端在下方 window_traits().backend 写死。

#include <pls/app/camera.h>
#include <pls/app/close_handler.h>
#include <pls/app/trackball.h>
#include <pls/app/viewer.h>
#include <pls/backend/render_engine.h>
#include <pls/core/array.h>
#include <pls/maths/vec3.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>

namespace
{

// 构建场景：两个彩色三角形（C1 分离数组：位置/颜色各一个 vec3 数组），位置与
// 颜色各不相同，验证「多 Geometry 各归其位」。
pls::ref_ptr<pls::Node> build_scene()
{
    auto left_vertex = pls::Vec3Array::create({
        pls::vec3{-0.6f, -0.4f, 0.0f},
        pls::vec3{-0.2f, -0.4f, 0.0f},
        pls::vec3{-0.4f, 0.4f, 0.0f},
    });
    auto left_color = pls::Vec3Array::create({
        pls::vec3{1.0f, 0.0f, 0.0f},
        pls::vec3{0.0f, 1.0f, 0.0f},
        pls::vec3{0.0f, 0.0f, 1.0f},
    });

    auto right_vertex = pls::Vec3Array::create({
        pls::vec3{0.2f, -0.4f, 0.0f},
        pls::vec3{0.6f, -0.4f, 0.0f},
        pls::vec3{0.4f, 0.4f, 0.0f},
    });
    auto right_color = pls::Vec3Array::create({
        pls::vec3{1.0f, 1.0f, 0.0f},
        pls::vec3{0.0f, 1.0f, 1.0f},
        pls::vec3{1.0f, 0.0f, 1.0f},
    });

    auto root = pls::Group::create();
    auto left_geom = pls::Geometry::create();
    left_geom->vertex_array = left_vertex;
    left_geom->color_array = left_color;
    root->add_child(left_geom);

    auto right_geom = pls::Geometry::create();
    right_geom->vertex_array = right_vertex;
    right_geom->color_array = right_color;
    root->add_child(right_geom);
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
    viewer->window_traits().backend = pls::RenderEngine::Backend::OpenGL; // 渲染后端写死于此，想换改这一行
    // viewer->window_traits().backend = pls::RenderEngine::Backend::Vulkan; // 渲染后端写死于此，想换改这一行
    viewer->set_view(camera, build_scene());

    // B3：注册事件处理器——CloseHandler 接管 Esc 关闭，Trackball 接管相机交互
    // （左键旋转、中键平移、滚轮缩放、WASD/QE 平移、JKIL/UO 旋转、空格回视点）。
    viewer->add_event_handler(pls::CloseHandler::create());
    viewer->add_event_handler(pls::Trackball::create(camera));

    viewer->run();

    return 0;
}
