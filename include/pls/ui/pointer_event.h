#pragma once

#include <pls/ui/window_event.h>

#include <cstdint>

namespace pls
{

// 鼠标按钮掩码：位标记当前按住的按钮集合（对齐 VSG vsg::ButtonMask）。
// GLFW 按钮 0/1/2 对应 BUTTON_MASK_1/2/3，按钮索引从 1 开始计数（对齐 VSG）。
// 值沿用 VSG 的 X11 惯例（256 起跳），避免与低 8 位按钮序号语义混淆。
// 采用无作用域枚举（非 enum class）：掩码需按位与/或组合，且对齐 VSG 原版写法。
enum ButtonMask : uint16_t
{
    BUTTON_MASK_OFF = 0,
    BUTTON_MASK_1 = 256,
    BUTTON_MASK_2 = 512,
    BUTTON_MASK_3 = 1024,
    BUTTON_MASK_4 = 2048,
    BUTTON_MASK_5 = 4096,
};

// ---------------------------------------------------------------------------
// PointerEvent
//
// 指针（鼠标）位置事件基类（对齐 VSG vsg::PointerEvent）。x/y 为窗口客户区
// 坐标（非 framebuffer 像素坐标），mask 为事件发生时按住的按钮集合。
// ---------------------------------------------------------------------------
class PointerEvent : public Inherit<WindowEvent, PointerEvent>
{
public:
    PointerEvent() = default;

    PointerEvent(Window* window, time_point time, int32_t x, int32_t y, ButtonMask mask) :
        Inherit(window, time), x_(x), y_(y), mask_(mask)
    {
    }

    int32_t x_ = 0;
    int32_t y_ = 0;
    ButtonMask mask_ = BUTTON_MASK_OFF;

    const char* class_name() const noexcept override { return "pls::PointerEvent"; }
};

// 鼠标按钮按下事件（对齐 VSG vsg::ButtonPressEvent）。button 为按钮索引
// （1-based，GLFW 0/1/2 → 1/2/3），与 ButtonMask 位一一对应。
class ButtonPressEvent : public Inherit<PointerEvent, ButtonPressEvent>
{
public:
    ButtonPressEvent() = default;

    ButtonPressEvent(Window* window, time_point time, int32_t x, int32_t y, ButtonMask mask, uint32_t button) :
        Inherit(window, time, x, y, mask), button_(button)
    {
    }

    uint32_t button_ = 0;

    const char* class_name() const noexcept override { return "pls::ButtonPressEvent"; }
};

// 鼠标按钮释放事件（对齐 VSG vsg::ButtonReleaseEvent）。
class ButtonReleaseEvent : public Inherit<PointerEvent, ButtonReleaseEvent>
{
public:
    ButtonReleaseEvent() = default;

    ButtonReleaseEvent(Window* window, time_point time, int32_t x, int32_t y, ButtonMask mask, uint32_t button) :
        Inherit(window, time, x, y, mask), button_(button)
    {
    }

    uint32_t button_ = 0;

    const char* class_name() const noexcept override { return "pls::ButtonReleaseEvent"; }
};

// 指针移动事件（对齐 VSG vsg::MoveEvent）。mask 携带移动时按住的按钮集合，
// Trackball 据此判断拖拽语义（按住左键旋转 / 中键平移）。
class MoveEvent : public Inherit<PointerEvent, MoveEvent>
{
public:
    MoveEvent() = default;

    MoveEvent(Window* window, time_point time, int32_t x, int32_t y, ButtonMask mask) :
        Inherit(window, time, x, y, mask)
    {
    }

    const char* class_name() const noexcept override { return "pls::MoveEvent"; }
};

} // namespace pls
