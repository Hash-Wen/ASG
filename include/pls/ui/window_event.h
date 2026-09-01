#pragma once

#include <pls/core/observer_ptr.h>
#include <pls/ui/ui_event.h>

namespace pls
{

class Window;

// ---------------------------------------------------------------------------
// WindowEvent
//
// 携带产生事件的窗口引用的基类（对齐 VSG vsg::WindowEvent）。窗口用
// observer_ptr 弱引用持有：事件生命周期短于窗口，且避免事件队列与窗口之间
// 形成引用环（窗口被销毁后，事件里的 window 自动失效为空）。
// ---------------------------------------------------------------------------
class WindowEvent : public Inherit<UIEvent, WindowEvent>
{
public:
    WindowEvent() = default;

    WindowEvent(Window* window, time_point time) : Inherit(time), window_(window) {}

    observer_ptr<Window> window_;

    const char* class_name() const noexcept override { return "pls::WindowEvent"; }
};

// 窗口收到关闭请求（点击标题栏关闭按钮）。GLFW 平台下关闭按钮已由 GLFW 内部
// 置位 should-close 标志，CloseHandler 可据此显式 close()，也可留空处理。
class CloseWindowEvent : public Inherit<WindowEvent, CloseWindowEvent>
{
public:
    CloseWindowEvent() = default;

    CloseWindowEvent(Window* window, time_point time) : Inherit(window, time) {}

    const char* class_name() const noexcept override { return "pls::CloseWindowEvent"; }
};

// 窗口获得/失去键盘焦点（对齐 VSG vsg::FocusInEvent / vsg::FocusOutEvent）。
// Trackball 依赖它管理键盘焦点归属；GLFW 由 window_focus 回调产生。
class FocusInEvent : public Inherit<WindowEvent, FocusInEvent>
{
public:
    FocusInEvent() = default;

    FocusInEvent(Window* window, time_point time) : Inherit(window, time) {}

    const char* class_name() const noexcept override { return "pls::FocusInEvent"; }
};

class FocusOutEvent : public Inherit<WindowEvent, FocusOutEvent>
{
public:
    FocusOutEvent() = default;

    FocusOutEvent(Window* window, time_point time) : Inherit(window, time) {}

    const char* class_name() const noexcept override { return "pls::FocusOutEvent"; }
};

} // namespace pls
