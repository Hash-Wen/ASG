// 四后端对比示例：同一场景 + 同一相机，同时开四个窗口（D3D11 / D3D12 / OpenGL /
// Vulkan），2x2 并排摆放，便于肉眼对比各后端的渲染结果。点击关闭按钮或按 Esc 关闭
// 单个窗口，全部关闭后退出。

#include <pls/app/camera.h>
#include <pls/app/window.h>
#include <pls/app/window_traits.h>
#include <pls/backend/render_engine.h>
#include <pls/maths/mat4.h>
#include <pls/maths/vec3.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>

#include <iostream>
#include <string>
#include <utility>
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

// 构建场景：两个彩色三角形（位置与颜色各不相同），与 viewer 示例一致。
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
    // 相机：与 viewer 示例一致，aspect 16:9（四窗口尺寸统一为 640x360）。
    auto camera = pls::Camera::create();
    camera->set_perspective(3.14159265f / 3.0f, 16.0f / 9.0f, 0.1f, 100.0f);
    camera->set_look_at(pls::vec3{0.0f, 0.0f, 2.0f}, pls::vec3{0.0f, 0.0f, 0.0f}, pls::vec3{0.0f, 1.0f, 0.0f});

    auto scene = build_scene();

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

    // MVP 每帧不变（相机与窗口尺寸固定），循环外算一次。
    const pls::mat4 view_proj = camera->projection_matrix() * camera->view_matrix();

    // 单线程主循环：glfwPollEvents 是全局的，只需 poll 一次即可处理所有窗口事件。
    bool any_open = true;
    while (any_open)
    {
        pls::Window::poll_events();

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
            window->render_frame(scene, view_proj);
        }
    }

    return 0;
}
