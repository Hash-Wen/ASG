#pragma once

#include <pls/ui/window_event.h>
#include <pls/maths/vec3.h>

namespace pls
{

// 鼠标滚轮事件（对齐 VSG vsg::ScrollWheelEvent）。delta 为滚动增量：
// x 为横向滚动（Shift+滚轮），y 为纵向滚动（GLFW scroll 回调的 xoffset/yoffset）。
class ScrollWheelEvent : public Inherit<WindowEvent, ScrollWheelEvent>
{
public:
    ScrollWheelEvent() = default;

    ScrollWheelEvent(Window* window, time_point time, const vec3& delta) : Inherit(window, time), delta_(delta) {}

    vec3 delta_ = {0.0f, 0.0f, 0.0f};

    const char* class_name() const noexcept override { return "pls::ScrollWheelEvent"; }
};

} // namespace pls
