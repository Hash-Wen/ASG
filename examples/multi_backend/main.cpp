// 四后端对比示例：同一场景 + 同一相机，同时开四个窗口（D3D11 / D3D12 / OpenGL /
// Vulkan），2x2 并排摆放，便于肉眼对比各后端的渲染结果。点击关闭按钮或按 Esc 关闭
// 单个窗口，全部关闭后退出。

#include <pls/app/camera.h>
#include <pls/app/close_handler.h>
#include <pls/app/trackball.h>
#include <pls/app/view.h>
#include <pls/ui/ui_event.h>
#include <pls/app/window.h>
#include <pls/app/window_traits.h>
#include <pls/backend/render_engine.h>
#include <pls/core/array.h>
#include <pls/maths/vec3.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>

#include <iostream>
#include <string>
#include <vector>

namespace
{

// 后端名（用于窗口标题与启动日志）。
const char* backend_name(pls::RenderEngine::Backend backend)
{
    switch (backend)
    {
        case pls::RenderEngine::Backend::D3D11:
            return "D3D11";
        case pls::RenderEngine::Backend::D3D12:
            return "D3D12";
        case pls::RenderEngine::Backend::OpenGL:
            return "OpenGL";
        case pls::RenderEngine::Backend::Vulkan:
            return "Vulkan";
    }
    return "Unknown";
}

// 构建场景：两个彩色三角形（C1 分离数组），与 viewer 示例一致。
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
    // 相机：与 viewer 示例一致，aspect 16:9（四窗口尺寸统一为 640x360）。
    auto camera = pls::Camera::create();
    camera->set_perspective(3.14159265f / 3.0f, 16.0f / 9.0f, 0.1f, 100.0f);
    camera->set_look_at(pls::vec3{0.0f, 0.0f, 2.0f}, pls::vec3{0.0f, 0.0f, 0.0f}, pls::vec3{0.0f, 1.0f, 0.0f});

    auto scene = build_scene();

    // 用 View 封装相机 + 场景（对齐 VSG：多窗口共享同一 View，MVP 由后端从 View 的
    // Camera 提取）。Trackball 修改 camera 时，四个窗口共享的 view 同步反映。
    auto view = pls::View::create(camera, scene);

    // 四个后端 2x2 并排：每个窗口客户区 640x360。glfwSetWindowPos 的 x/y 是「客户区
    // 左上角」坐标，标题栏/边框位于其上方与左侧，故首行 y=40、首列 x=20 留出标题栏与
    // 边框空间，避免被推出屏幕外。位置可根据屏幕自行调整。
    const struct
    {
        pls::RenderEngine::Backend backend;
        int x;
        int y;
    } k_backends[] = {
        {pls::RenderEngine::Backend::D3D11, 20, 40},
        {pls::RenderEngine::Backend::D3D12, 680, 40},
        {pls::RenderEngine::Backend::OpenGL, 20, 440},
        {pls::RenderEngine::Backend::Vulkan, 680, 440},
    };

    std::vector<pls::ref_ptr<pls::Window>> windows;
    windows.reserve(4);
    for (const auto& config : k_backends)
    {
        pls::WindowTraits traits;
        traits.width = 640;
        traits.height = 360;
        traits.x = config.x;
        traits.y = config.y;
        traits.title = std::string("PLS - ") + backend_name(config.backend);
        traits.backend = config.backend;

        auto window = pls::Window::create(traits);
        windows.push_back(window);

        if (window->valid())
        {
            std::cout << "[" << backend_name(config.backend) << "] window created\n";
        }
        else
        {
            std::cout << "[" << backend_name(config.backend) << "] failed to create window\n";
        }
    }

    // 单线程主循环：glfwPollEvents 是全局的（每个窗口的 poll_events 内部都会调用，
    // 幂等无害），事件收集到临时列表后统一交给 CloseHandler / Trackball 分发——事件
    // 自带产生它的窗口（observer_ptr 弱引用），各窗口独立响应 Esc 关闭，互不影响。
    pls::UIEvents events;
    auto close_handler = pls::CloseHandler::create();
    auto trackball = pls::Trackball::create(camera);
    bool any_open = true;
    while (any_open)
    {
        events.clear();
        for (auto& window : windows)
        {
            if (window && window->valid())
            {
                window->poll_events(events);
            }
        }

        // B3：分发本帧事件——CloseHandler 关闭窗口，Trackball 处理相机交互。
        for (auto& event : events)
        {
            event->accept(*close_handler);
            event->accept(*trackball);
        }

        // Trackball 每帧可能修改相机（旋转/平移/缩放）；MVP 由后端内部从 view 的
        // Camera 每帧提取（对齐 VSG），无需在此手动重算。

        any_open = false;
        for (auto& window : windows)
        {
            if (!window)
            {
                continue;
            }

            // 收到关闭请求（关闭按钮 / Esc）：释放引用触发析构、真正销毁窗口；否则仅
            // 停止渲染但窗口仍停留在屏幕上（画面冻结，表现为「关不掉」）。
            if (window->should_close())
            {
                window = nullptr;
                continue;
            }

            any_open = true;
            window->render_frame(view);
        }
    }

    return 0;
}
