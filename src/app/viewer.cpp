// Viewer 实现：懒创建窗口 + 循环渲染，收口「开窗 → 场景图 → Camera/MVP → 渲染」
// 的端到端链路。

#include <pls/app/viewer.h>

#include <iostream>
#include <utility>

namespace pls
{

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

    while (!window_->should_close())
    {
        // 收集并分发本帧事件：清空上一帧残留，从窗口取新事件，喂给处理器。
        events_.clear();
        window_->poll_events(events_);
        handle_events();

        // 渲染一帧：MVP 由后端内部从 view 的 Camera 提取（对齐 VSG），调用方不再手动
        // 计算投影×视图矩阵。view 为空时后端仅清屏。
        window_->render_frame(view_);
    }
}

const char* Viewer::class_name() const noexcept
{
    return "pls::Viewer";
}

Viewer::~Viewer() = default;

} // namespace pls
