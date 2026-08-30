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
        Window::poll_events();

        // 逐帧计算 MVP：投影 × 视图（列主序，乘好后交给后端）。
        if (view_ && view_->camera())
        {
            const auto& camera = view_->camera();
            const mat4 view_proj = camera->projection_matrix() * camera->view_matrix();
            window_->render_frame(view_, view_proj);
        }
        else
        {
            window_->render_frame(ref_ptr<Node>{}, mat4{});
        }
    }
}

const char* Viewer::class_name() const noexcept
{
    return "pls::Viewer";
}

Viewer::~Viewer() = default;

} // namespace pls
