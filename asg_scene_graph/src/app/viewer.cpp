// Viewer 实现：懒创建窗口 + 循环渲染，收口「开窗 → 场景图 → Camera/MVP → 渲染」
// 的端到端链路。

#include <asg/app/viewer.h>

#include <asg/animation/animation_player.h> // 每帧动画推进（header-only；只在本 .cpp 包含，不进公共头）
#include <asg/app/view_matrix.h>
#include <asg/ui/frame_event.h>

#include <algorithm>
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
        case RenderEngine::Backend::D3D12: return "D3D12";
        case RenderEngine::Backend::OpenGL: return "OpenGL";
        case RenderEngine::Backend::Vulkan: return "Vulkan";
        case RenderEngine::Backend::WebGPU: return "WebGPU";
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

        // 动画：**绑定一次**（扫场景里的 `AnimationGroup` 建轨），之后每帧按 dt 推进。
        // `bind` 建轨时 `playing` 默认 true ⇒ 有动画就自动播；没有 `AnimationGroup` 的场景
        //（典型：OSGB）建不出轨 ⇒ 每帧那条 `if` 直接跳过，零成本。
        //
        // ⚠️ **当前是 `run()` 的局部对象**（2026-11-05）：只服务单视图 `asg::show` 路径。
        //    用户的**目标形态是「一个 `AnimationManager` 实例挂在 `Viewer` 上」**（viewer 进程一份，
        //    可跨帧持有播放状态、可被外部 `play()/stop()/切 clip`），而不是每帧栈上新建。
        //    待 viewer 优化时提升为成员（`viewer.h` 不能直接 include `animation_player.h`，
        //    需 PIMPL / 前置声明 + `unique_ptr`）。**在那之前这里就是临时落点。**
        AnimationManager animation;
        if (play_animations_ && view_)
        {
            animation.bind(*view_);
        }
        auto last_frame_time = std::chrono::steady_clock::now();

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

            // 动画推进（写 `MatrixTransform::matrix`）—— **必须在 `render_frame` 之前**：
            // 收集期的 `collect_transform_worlds`（`modern_path.cpp:1266`）累乘的就是这个矩阵，
            // 所以「蒙皮关节矩阵」与「TRS 动画」天然同源（这正是不把它放进 `record()` 的原因：
            // 那里 `view_proj` 已算完，会把动画和相机时序搞错位）。
            {
                const auto frame_now = std::chrono::steady_clock::now();
                // clamp：掉帧/断点后 dt 可能很大，直接喂进去动画会「跳一大步」。
                const float dt =
                    std::min(std::chrono::duration<float>(frame_now - last_frame_time).count(), 0.1f);
                last_frame_time = frame_now;
                if (play_animations_ && animation.track_count() > 0u)
                {
                    animation.tick(dt);
                }
            }

            // 分页调度：按相机距离加载/卸载 PagedLOD 瓦片（v8 B.3，对齐 osgDB::DatabasePager）。
            // 在 render_frame 之前 —— 本帧新加载的瓦片当帧即可参与收集/绘制。
            if (view_ && view_->camera() && view_->camera()->view_matrix())
            {
                if (auto* look_at = view_->camera()->view_matrix()->cast<LookAt>())
                {
                    const dvec3 eye{static_cast<double>(look_at->eye.x),
                                    static_cast<double>(look_at->eye.y),
                                    static_cast<double>(look_at->eye.z)};
                    const double fov_y = static_cast<double>(view_->camera()->fovy());
                    const double screen_height = static_cast<double>(window_->height());
                    database_pager_.update(*view_, eye, fov_y, screen_height, frame_index);
                }
            }

            // 渲染一帧：MVP 由后端内部从 view 的 Camera 提取（对齐 VSG），调用方不再手动
            // 计算投影×视图矩阵。view 为空时后端仅清屏。
            window_->render_frame(view_);

            // 每帧回调（运行时统计 / 诊断）。放在 render_frame 之后：
            // 此时本帧的合并、上传、绘制都已完成，统计到的数字对应当前可见的这一帧。
            if (frame_callback_)
            {
                frame_callback_(*this, frame_index);
            }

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
