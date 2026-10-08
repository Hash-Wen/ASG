// E.1 压测：deferred 多线程并行录制的加速比验证。
//
// 程序化生成 N 个独立立方体几何（各自顶点缓冲 + 共享索引/UV/白纹理），铺在 XZ 平面
// 网格上。场景小（model_viewer 15 mesh）看不出多线程收益，此工具把 draw 数拉大后
// 对比：同一场景分别用 --threads 0/1/4 跑，读 [record-bench] cpu_submit。
//
// 用法：
//   mt_stress [--count N] [-m d3d11|d3d12|gl|vk] [--threads N]
//   （统计输出需 ASG_BENCH=1；如 PowerShell: $env:ASG_BENCH=1）
//
// 例（Vulkan，1500 draw，1 worker）：
//   mt_stress --count 1500 -m vk --threads 1
// 例（同上 4 worker）：
//   mt_stress --count 1500 -m vk --threads 4

#include <asg/app/camera.h>
#include <asg/app/close_handler.h>
#include <asg/app/trackball.h>
#include <asg/app/view.h>
#include <asg/app/viewer.h>
#include <asg/backend/render_engine.h>
#include <asg/core/array.h>
#include <asg/maths/vec3.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/geometry_builder.h>
#include <asg/nodes/group.h>
#include <asg/nodes/node.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace
{

// 解析命令行后端参数（-m d3d11/d3d12/gl/vk），默认 Vulkan（与 model_viewer 一致）。
asg::RenderEngine::Backend parse_backend(int argc, char* argv[])
{
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::strcmp(argv[i], "-m") == 0 || std::strcmp(argv[i], "--mode") == 0)
        {
            const char* mode = argv[i + 1];
            if (std::strcmp(mode, "d3d11") == 0) return asg::RenderEngine::Backend::D3D11;
            if (std::strcmp(mode, "d3d12") == 0) return asg::RenderEngine::Backend::D3D12;
            if (std::strcmp(mode, "gl") == 0 || std::strcmp(mode, "opengl") == 0)
                return asg::RenderEngine::Backend::OpenGL;
            if (std::strcmp(mode, "vk") == 0 || std::strcmp(mode, "vulkan") == 0)
                return asg::RenderEngine::Backend::Vulkan;
        }
    }
    return asg::RenderEngine::Backend::Vulkan;
}

// --count N：几何数量（每几何一个 draw call），默认 1000。
int parse_count(int argc, char* argv[])
{
    int result = 1000;
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::strcmp(argv[i], "--count") == 0)
        {
            result = std::atoi(argv[i + 1]);
        }
    }
    return std::max(result, 1);
}

// --threads N：worker 线程数（deferred 并行录制），默认 0（单线程现状）。
int parse_threads(int argc, char* argv[])
{
    int result = 0;
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::strcmp(argv[i], "--threads") == 0)
        {
            result = std::atoi(argv[i + 1]);
        }
    }
    return std::max(result, 0);
}

// 构建立方体集群场景：count 个独立立方体铺在 XZ 平面网格。每个立方体顶点各自
// 平移（独立顶点缓冲 → 独立 draw），索引/UV 为各几何独立副本（record 按几何处理）。
// 共享同一切片位置产生的 draw 数即 count——用于放大 CPU 录制成本。
asg::ref_ptr<asg::Group> build_scene(int count)
{
    constexpr float k_spacing = 2.2f; // 立方体边长 1，留 1.2 间隙防视觉粘连
    const int per_row = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(count))));
    const float total = static_cast<float>(per_row - 1) * k_spacing;

    auto root = asg::Group::create();
    for (int i = 0; i < count; ++i)
    {
        const int col = i % per_row;
        const int row = i / per_row;
        const float ox = static_cast<float>(col) * k_spacing - total * 0.5f;
        const float oz = static_cast<float>(row) * k_spacing - total * 0.5f;

        auto geom = asg::create_box(); // 单位立方体，24 顶点 / 36 索引 + UV
        auto* verts = dynamic_cast<asg::Vec3Array*>(geom->vertex_array.get());
        if (verts != nullptr)
        {
            for (auto& v : *verts)
            {
                v = asg::vec3{v.x + ox, v.y, v.z + oz};
            }
            verts->dirty(); // 标记数据变动（record 按需重建上传）
        }
        root->add_child(geom);
    }
    return root;
}

} // namespace

int main(int argc, char* argv[])
{
    const int count = parse_count(argc, argv);
    const int worker_threads = parse_threads(argc, argv);
    const auto backend = parse_backend(argc, argv);

    const char* backend_tag = "?";
    switch (backend)
    {
        case asg::RenderEngine::Backend::D3D11: backend_tag = "d3d11"; break;
        case asg::RenderEngine::Backend::D3D12: backend_tag = "d3d12"; break;
        case asg::RenderEngine::Backend::OpenGL: backend_tag = "gl"; break;
        case asg::RenderEngine::Backend::Vulkan: backend_tag = "vk"; break;
    }
    std::printf("[mt_stress] count=%d threads=%d backend=%s\n", count, worker_threads,
                backend_tag);
    std::fflush(stdout);

    auto scene = build_scene(count);

    // 相机：从 +x+y+z 方向斜视网格中心，视野覆盖整片网格。
    // ⚠️ `k_aspect` 只是**初始值**：窗口缩放后由 `Window` 自动跟随重算（2026-10-08，见 camera.h）。
    constexpr float k_fov_y = 3.14159265f / 3.0f;
    constexpr float k_aspect = 16.0f / 9.0f;
    const float per_row = std::sqrt(static_cast<float>(count));
    const float grid_span = std::max(per_row * 2.2f, 4.0f);
    const float radius = grid_span * 0.75f;
    const float dist = radius / std::tan(k_fov_y * 0.5f) * 1.2f;
    const float z_near = std::max(dist - radius, radius * 0.01f);
    const float z_far = dist + radius * 2.0f;

    auto camera = asg::Camera::create();
    camera->set_perspective(k_fov_y, k_aspect, z_near, z_far);
    const asg::vec3 center{0.0f, 0.0f, 0.0f};
    const asg::vec3 eye = center + asg::normalize(asg::vec3{0.6f, 0.5f, 1.0f}) * dist;
    camera->set_look_at(eye, center, asg::vec3{0.0f, 1.0f, 0.0f});

    auto viewer = asg::Viewer::create();
    viewer->window_traits().width = 1280;
    viewer->window_traits().height = 720;
    viewer->window_traits().backend = backend;
    viewer->window_traits().num_worker_threads = worker_threads;
    viewer->set_view(camera, scene);
    viewer->add_event_handler(asg::CloseHandler::create());
    viewer->add_event_handler(asg::Trackball::create(camera));

    viewer->run();
    return 0;
}
