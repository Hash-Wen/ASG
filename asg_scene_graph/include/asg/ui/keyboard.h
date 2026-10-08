#pragma once

// ---------------------------------------------------------------------------
// Keyboard —— 键盘按键状态跟踪器（对齐 VSG vsg::Keyboard，2026-10-08 移植）。
//
// 记录每个键的三个时刻（首次按下 / 最近按下 / 最近释放），从而回答两件事：
//   - `pressed(key)`：该键此刻是否按住；
//   - `times(key)` ：距首次按下过了多少秒、距最近按下过了多少秒。
//
// **为什么需要它**（roadmap_v2 §4.4 债②的偿还方式）：旧实现靠 GLFW 的
// auto-repeat 驱动键盘漫游 —— 那是**系统级**连发：起手有 ~500ms 延迟（按住不动）、
// 之后按 OS 速率连发，且速率跨平台不一致。改为"按下/释放事件只记状态 + 每帧查询
// 时长积分"后，移动**起手即动**、速度由真实按住时长决定、无跨平台差异。
//
// 用法（Trackball 即样板）：在自己的 `apply(KeyPressEvent&)` / `apply(KeyReleaseEvent&)`
// 里把事件转交给它（`event.accept(*keyboard)`），再在 `apply(FrameEvent&)` 里用
// `times()` 取时长并积分出本帧位移。
//
// 与 VSG 的差异：裁剪 io 序列化 / VSG_type_name（asg 全库一致）。
// 注意：`times()` 用**真实时钟**（`clock::now()`）计算时长，与 VSG 一致 —— 它只被
// FrameEvent（每帧一次）消费，不需要外部传时间轴。
// ---------------------------------------------------------------------------

#include <asg/core/inherit.h>
#include <asg/core/visitor.h>
#include <asg/ui/key_event.h>
#include <asg/ui/ui_event.h>
#include <asg/ui/window_event.h>

#include <map>
#include <utility>

namespace asg
{

class ASG_API Keyboard : public Inherit<Visitor, Keyboard>
{
public:
    Keyboard() = default;

    void apply(KeyPressEvent& key_press) override;
    void apply(KeyReleaseEvent& key_release) override;
    void apply(FocusInEvent& focus_in) override;
    void apply(FocusOutEvent& focus_out) override;

    // 单个键的按下/释放历史。三次按压的判定靠"时间戳是否相等"（对齐 VSG）：
    // 释放时刻 == 首次按下时刻 ⇒ 该键当前仍按住（未被释放过）。
    struct KeyHistory
    {
        time_point time_of_first_key_press = {};
        time_point time_of_last_key_press = {};
        time_point time_of_key_release = {};
        bool handled = false;
    };

    // 键 → 历史。公开（对齐 VSG），便于调试与将来扩展。
    std::map<KeySymbol, KeyHistory> key_state;

    // 该键是否按住（ignore_handled_keys：已被其他处理器消费的按键不计）。
    bool pressed(KeySymbol key, bool ignore_handled_keys = true) const;

    // 返回一对秒数：first = 距**首次**按下；second = 距**最近**按下（0 表示仍按住）。
    // 键从未按过时返回 {-1.0, -1.0}。
    std::pair<double, double> times(KeySymbol key, bool ignore_handled_keys = true) const;

    const char* class_name() const noexcept override { return "asg::Keyboard"; }
};

} // namespace asg
