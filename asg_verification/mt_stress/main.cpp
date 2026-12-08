// E.1 压测：deferred 多线程并行录制的加速比验证。
//
// 程序化生成 N 个独立立方体几何（各自顶点缓冲 + 共享索引/UV/白纹理），铺在 XZ 平面
// 网格上。场景小（model_viewer 15 mesh）看不出多线程收益，此工具把 draw 数拉大后
// 对比：同一场景分别用 --threads 0/1/4 跑，读 [record-bench] cpu_submit。
//
// 用法：
//   mt_stress [--count N] [-m d3d11|d3d12|gl|vk] [--threads N] [--bench]
//   （`--bench` = 开启 `[record-bench] cpu_submit` 统计；v7 `C20` 起走 `RenderSettings::bench`）
//
// 例（Vulkan，1500 draw，1 worker）：
//   mt_stress --count 1500 -m vk --threads 1
// 例（同上 4 worker）：
//   mt_stress --count 1500 -m vk --threads 4

#include <asg/config/argv_utf8.h> // v8：中文路径（argv 编码转换）
#include <asg/app/camera.h>
#include <asg/app/close_handler.h>
#include <asg/app/trackball.h>
#include <asg/app/view.h>
#include <asg/app/viewer.h>
#include <asg/backend/render_engine.h>
#include <asg/config/command_line.h>
#include <asg/config/settings.h>
#include <asg/core/array.h>
#include <asg/maths/vec3.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/geometry_builder.h>
#include <asg/nodes/group.h>
#include <asg/nodes/node.h>
#include <asg/state/render_settings.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace
{

// 命令行解析（`-m` / `--count` / `--threads`）已收口到库内 `config::CommandLine`
// （v6 `V6.16` `C3` 余项）：本工具不再自带 `parse_backend` / `parse_count` / `parse_threads`，
// 读法见 `main` 开头。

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
    // Windows 上 argv 是系统 ANSI（中文即 GBK）⇒ 中文路径会在此处损坏；转 UTF-8 才能读。
    asg::config::ArgvUtf8 utf8_args(argc, argv);
    argc = utf8_args.argc();
    argv = utf8_args.argv();
    // 命令行（消费式；v6 `V6.16` `C3` 余项）：**先读完所有选项**（本工具无位置参数）。
    asg::CommandLine command_line(&argc, argv);
    // `--count N`：几何数量（每几何一个 draw call），默认 1000；`--threads N`：worker 线程数，
    // 默认 0（单线程现状）。两者的下限钳制是**本工具的策略**（旧 `parse_count` / `parse_threads`
    // 的 `max(..., 1/0)` 同理）。
    const int count = static_cast<int>(std::max(command_line.value(1000, {"--count"}), std::int64_t{1}));
    const int worker_threads = static_cast<int>(std::max(command_line.value(0, {"--threads"}), std::int64_t{0}));
    // `--bench`：开启每帧提交耗时统计（`RenderSettings::bench`）。v7 `C20` 已把原 `ASG_BENCH`
    // 环境变量收进配置块，而本工具没有配置链入口 ⇒ 显式给一个开关，供 Debug/Release 口径对比。
    // 默认 `false` = 零开销（块内默认值）。
    const bool bench = command_line.has({"--bench"});
    // `-m d3d12|gl|vk|webgpu`（默认 Vulkan = 本工具既有口径）。
    const auto backend = asg::backend_from_name(command_line.value("vk", {"-m", "--mode"}),
                                                asg::RenderEngine::Backend::Vulkan);

    const char* backend_tag = "?";
    switch (backend)
    {
        case asg::RenderEngine::Backend::D3D12: backend_tag = "d3d12"; break;
        case asg::RenderEngine::Backend::OpenGL: backend_tag = "gl"; break;
        case asg::RenderEngine::Backend::Vulkan: backend_tag = "vk"; break;
        case asg::RenderEngine::Backend::WebGPU: backend_tag = "webgpu"; break;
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
    if (bench)
    {
        // ⚠️ `Settings::set` 是**整段替换**该层：用默认构造的块再改一个字段，
        // 保证其余字段仍是块内默认值（构造性零扰动），而不是把默认值在这里硬编码一遍。
        auto render_settings = asg::Settings::create();
        asg::RenderSettings render_defaults;
        render_defaults.bench = true;
        render_settings->set(render_defaults);
        viewer->window_traits().render_settings = render_settings;
    }
    viewer->set_view(camera, scene);
    viewer->add_event_handler(asg::CloseHandler::create());
    viewer->add_event_handler(asg::Trackball::create(camera));

    viewer->run();
    return 0;
}
