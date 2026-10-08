// Keyboard 实现（对齐 VSG src/vsg/ui/Keyboard.cpp，原版 MIT）。
//
// 语义要点（逐条对齐上游，改动仅在命名）：
//   - 按下：区分"重复按下"（auto-repeat 也走这里）与"全新按下" —— 用
//     `time_of_key_release <= time_of_last_key_press` 判定"上一条命已结束"，
//     此时**保留**首次按下时刻（这样按住时长从真实起点算起），只推进最近按下时刻；
//     否则视为全新按下，三个时刻一并重置。
//   - 释放：只记释放时刻（不清除记录），是否"仍按住"由 `首次 == 释放` 推断。
//   - 失焦：清空全部状态并置位 handled（否则 Alt-Tab 后"卡住不放"）。

#include <asg/ui/keyboard.h>

// WindowEvent 的内联构造函数要用 observer_ptr<Window> 的转换构造 ⇒ 需要 Window 完整定义。
// 本 TU 是 ui 域**首个源文件**（此前 ui 只有头文件，事件都在 window.cpp 里构造，那里
// Window 天然完整）；键盘状态机不碰窗口，这里仅为满足编译期完整性要求。
#include <asg/app/window.h>

namespace asg
{

void Keyboard::apply(KeyPressEvent& key_press)
{
    auto itr = key_state.find(key_press.key_base_);
    if (itr != key_state.end())
    {
        auto& history = itr->second;
        history.handled = key_press.handled_;
        if (history.time_of_key_release == key_press.time_ || history.time_of_key_release <= history.time_of_last_key_press)
        {
            // 上一轮已释放（或与最近按下同刻）⇒ 本次是新一轮：保留首次按下时刻，
            // 推进最近按下时刻，并把释放时刻也拉平到首次（= "仍按住"态）。
            history.time_of_key_release = history.time_of_first_key_press;
            history.time_of_last_key_press = key_press.time_;
        }
        else
        {
            history.time_of_first_key_press = key_press.time_;
            history.time_of_last_key_press = key_press.time_;
            history.time_of_key_release = key_press.time_;
        }
    }
    else
    {
        auto& history = key_state[key_press.key_base_];
        history.handled = key_press.handled_;
        history.time_of_first_key_press = key_press.time_;
        history.time_of_last_key_press = key_press.time_;
        history.time_of_key_release = key_press.time_;
    }
}

void Keyboard::apply(KeyReleaseEvent& key_release)
{
    auto itr = key_state.find(key_release.key_base_);
    if (itr != key_state.end())
    {
        auto& history = itr->second;
        history.handled = key_release.handled_;
        history.time_of_key_release = key_release.time_;
    }
}

void Keyboard::apply(FocusInEvent&)
{
}

void Keyboard::apply(FocusOutEvent& focus_out)
{
    focus_out.handled_ = true;
    key_state.clear();
}

bool Keyboard::pressed(KeySymbol key, bool ignore_handled_keys) const
{
    auto itr = key_state.find(key);
    if (itr == key_state.end()) return false;

    const auto& history = itr->second;
    // 释放时刻与首次按下不同 ⇒ 已经释放过 ⇒ 未按住。
    if (history.time_of_key_release != history.time_of_first_key_press)
    {
        return false;
    }

    if (ignore_handled_keys && history.handled) return false;

    return true;
}

std::pair<double, double> Keyboard::times(KeySymbol key, bool ignore_handled_keys) const
{
    auto itr = key_state.find(key);
    if (itr == key_state.end()) return {-1.0, -1.0};

    const auto current_time = clock::now();

    const auto& history = itr->second;
    if (history.time_of_key_release != history.time_of_first_key_press)
    {
        // 已释放：返回（距首次按下, 距最近按下）—— 两者之差即"释放后经过的时长"，
        // Trackball 用它做减速（times2speed 的 released 分支）。
        return {std::chrono::duration<double, std::chrono::seconds::period>(current_time - history.time_of_first_key_press).count(),
                std::chrono::duration<double, std::chrono::seconds::period>(current_time - history.time_of_last_key_press).count()};
    }

    if (ignore_handled_keys && history.handled) return {-1.0, -1.0};

    return {std::chrono::duration<double, std::chrono::seconds::period>(current_time - history.time_of_first_key_press).count(), 0.0};
}

} // namespace asg
