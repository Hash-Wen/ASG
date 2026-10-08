#pragma once

#include <asg/ui/ui_event.h>
#include <asg/app/view.h>
#include <asg/app/window.h>
#include <asg/app/window_traits.h>
#include <asg/core/inherit.h>
#include <asg/core/ref_ptr.h>
#include <asg/core/visitor.h>
#include <asg/nodes/node.h>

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

    const char* class_name() const noexcept override;

protected:
    ~Viewer() override;

private:
    WindowTraits traits_;
    ref_ptr<Window> window_;
    ref_ptr<View> view_;

    // 基础标题（含后端名，不含 fps）：标题栏实时显示时在其后拼接 fps。
    std::string base_title_;

    // 本帧收集的事件与已注册的事件处理器（对齐 VSG Viewer 的 _events/_eventHandlers）。
    UIEvents events_;
    EventHandlers event_handlers_;
};

} // namespace asg
