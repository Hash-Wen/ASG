// Viewer 实现：懒创建窗口 + 循环渲染，收口「开窗 → 场景图 → Camera/MVP → 渲染」
// 的端到端链路。

#include <asg/app/viewer.h>

#include <asg/ui/frame_event.h>

#include <chrono>
#include <cstdio>
#include <format>
#include <iostream>
#include <string>
#include <utility>

namespace asg
{

namespace
{

// 渲染后端名（用于标题栏/日志显示）。
const char* backend_name(RenderEngine::Backend backend)
{
    switch (backend)
    {
        case RenderEngine::Backend::D3D11: return "D3D11";
        case RenderEngine::Backend::D3D12: return "D3D12";
        case RenderEngine::Backend::OpenGL: return "OpenGL";
        case RenderEngine::Backend::Vulkan: return "Vulkan";
    }
    return "Unknown";
}

} // namespace

void Viewer::set_view(ref_ptr<Camera> camera, ref_ptr<Node> scene_graph)
{
    view_ = View::create(std::move(camera), std::move(scene_graph));
}

void Viewer::handle_events()
{
    for (auto& event : events_)
    {
        for (auto& handler : event_handlers_)
        {
            event->accept(*handler);
            // 短路分发：某处理器消费该事件（置位 handled）后，后续处理器不再收到。
            if (event->handled_)
            {
                break;
            }
        }
    }
}

void Viewer::run()
{
    try
    {
        // 基础标题：原始标题 + 后端名（后续实时拼接 fps 显示在标题栏）。
        base_title_ = traits_.title;
        if (base_title_.find(backend_name(traits_.backend)) == std::string::npos)
        {
            base_title_ += " [" + std::string(backend_name(traits_.backend)) + "]";
        }

        // 懒创建窗口：run 前未显式创建则用当前窗口参数创建。
        if (!window_)
        {
            window_ = Window::create(traits_);
        }

        if (!window_ || !window_->valid())
        {
            std::cerr << "error: failed to create window (backend unavailable?)\n";
            return;
        }

        // 启动即显示基础标题（含后端名），之后每 0.5 秒实时刷新 fps。
        window_->set_title(base_title_);

        // 帧率统计（每 0.5 秒在标题栏刷新一次）。
        auto last_report = std::chrono::steady_clock::now();
        std::uint32_t frame_count = 0;
        std::uint64_t frame_index = 0;

        while (!window_->should_close())
        {
            // 收集并分发本帧事件（对齐 VSG Viewer::eventTraversal 的三步）：
            //   ① 放入**本帧事件** FrameEvent —— 惯性 throw / 视点缓动等"必须按帧推进"
            //      的逻辑以它为唯一驱动源（没有输入时也要继续动）；
            //   ② poll 窗口的离散输入事件；
            //   ③ 统一分发给处理器。
            events_.clear();
            events_.push_back(FrameEvent::create(clock::now(), ++frame_index));
            window_->poll_events(events_);
            handle_events();

            // 渲染一帧：MVP 由后端内部从 view 的 Camera 提取（对齐 VSG），调用方不再手动
            // 计算投影×视图矩阵。view 为空时后端仅清屏。
            window_->render_frame(view_);

            // 周期在标题栏实时刷新 FPS（每 0.5 秒一次）。
            ++frame_count;
            const auto now = std::chrono::steady_clock::now();
            const auto elapsed = std::chrono::duration_cast<std::chrono::duration<double>>(now - last_report);
            if (elapsed.count() >= 0.5)
            {
                const double fps = static_cast<double>(frame_count) / elapsed.count();
                window_->set_title(std::format("{} fps={:.1f}", base_title_, fps));
                last_report = now;
                frame_count = 0;
            }
        }
    }
    catch (const std::exception& e)
    {
        std::cerr << "error: Viewer::run terminated by exception: " << e.what() << "\n";
        std::fflush(stderr);
        throw;
    }
    catch (...)
    {
        std::cerr << "error: Viewer::run terminated by unknown exception\n";
        std::fflush(stderr);
        throw;
    }
}

const char* Viewer::class_name() const noexcept
{
    return "asg::Viewer";
}

Viewer::~Viewer() = default;

} // namespace asg
