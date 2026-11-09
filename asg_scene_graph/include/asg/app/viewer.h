#pragma once

#include <asg/ui/ui_event.h>
#include <asg/app/database_pager.h>
#include <asg/app/view.h>
#include <asg/app/window.h>
#include <asg/app/window_traits.h>
#include <asg/core/inherit.h>
#include <asg/core/ref_ptr.h>
#include <asg/core/visitor.h>
#include <asg/nodes/node.h>

#include <cstdint>
#include <functional>
#include <utility>

namespace asg
{

// ---------------------------------------------------------------------------
// Viewer
//
// 最小可用查看器，参考 vsg::app::Viewer 设计：持有单个 View（相机 + 场景）与
// Window，run() 懒创建窗口并循环渲染，直到窗口关闭。
//
// 事件链路（对齐 VSG Viewer）：run() 每帧先放入一个 **FrameEvent**（每帧事件，
// 供惯性 / 缓动等"按帧推进"的逻辑使用），再 poll_events 收集窗口的离散输入事件
// 到 events_，最后 handle_events 分发给所有注册的处理器（CloseHandler / Trackball
// 等）。处理器是 Visitor 子类，经事件类的 accept 双重派发接收。
//
// VSG 原版 Viewer 含多视图、command graph、线程化、动画等完整能力，asg 最小化
// 仅保留「开窗 + 事件分发 + 循环渲染」链路（B1 事件接入，见 docs/planning/archive/roadmap_v2.md）。
// ---------------------------------------------------------------------------
class ASG_API Viewer : public Inherit<Object, Viewer>
{
public:
    Viewer() = default;

    // 窗口参数（run 前可修改，如指定渲染后端 / 窗口尺寸）。
    WindowTraits& window_traits() noexcept { return traits_; }
    const WindowTraits& window_traits() const noexcept { return traits_; }

    // 设置视图（相机 + 场景）。
    void set_view(ref_ptr<View> view) { view_ = std::move(view); }

    // 便捷重载：内部构造 View 并绑定。
    void set_view(ref_ptr<Camera> camera, ref_ptr<Node> scene_graph);

    // 注册事件处理器（如 CloseHandler / Trackball）。处理器按注册顺序接收事件。
    void add_event_handler(ref_ptr<Visitor> handler) { event_handlers_.push_back(std::move(handler)); }

    // 分发本帧收集的事件：逐个事件喂给所有处理器，某处理器置位 handled 后短路
    // 该事件（后续处理器不再收到）。
    void handle_events();

    // 运行主循环：懒创建窗口并循环渲染，直到窗口关闭。
    void run();

    // ---- 每帧回调（运行时诊断 / 简单动画的挂点）--------------------------------
    // `run()` 每帧在 `render_frame` **之后**调用一次，`frame_index` 从 1 递增。
    // 用途：运行时统计（PagedLOD 已加载/待加载、in_flight、fps…），不改变渲染行为。
    // ⚠️ 回调里不要修改场景图 —— 本帧已经提交绘制，改了下一帧才生效（且会和
    //    `DatabasePager::update` 的计时逻辑交错，容易写出难查的抖动）。
    using FrameCallback = std::function<void(Viewer&, std::uint64_t)>;
    void set_frame_callback(FrameCallback callback) { frame_callback_ = std::move(callback); }

    // 是否每帧推进场景里的动画（写 `MatrixTransform::matrix`）。
    // 默认 **true**：带 `AnimationGroup` 的模型（glTF 读入）打开就播；
    // **无 `AnimationGroup` 的场景（如 OSGB）零影响**（`bind` 建不出轨 ⇒ 每帧直接跳过）。
    // 关掉用于「固定姿态对拍 / 截图」——动画必须固定时间点才可复现。
    void set_play_animations(bool play) noexcept { play_animations_ = play; }
    [[nodiscard]] bool play_animations() const noexcept { return play_animations_; }

    // 分页调度器访问器（上层可往里注册额外读插件，如 OSGB ReaderWriter）。
    DatabasePager& database_pager() noexcept { return database_pager_; }
    const DatabasePager& database_pager() const noexcept { return database_pager_; }

    const char* class_name() const noexcept override;

protected:
    ~Viewer() override;

private:
    WindowTraits traits_;
    ref_ptr<Window> window_;
    ref_ptr<View> view_;

    // 分页调度（PagedLOD 按相机距离加载/卸载；v8 B.3）。
    DatabasePager database_pager_;

    // 每帧回调（可为空）。见 `set_frame_callback` 的说明。
    FrameCallback frame_callback_;

    // 每帧推进动画（见 `set_play_animations`）。
    bool play_animations_ = true;

    // 基础标题（含后端名，不含 fps）：标题栏实时显示时在其后拼接 fps。
    std::string base_title_;

    // 本帧收集的事件与已注册的事件处理器（对齐 VSG Viewer 的 _events/_eventHandlers）。
    UIEvents events_;
    EventHandlers event_handlers_;
};

} // namespace asg
