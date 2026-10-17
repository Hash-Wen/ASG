#include <asg/app/trackball_settings.h>

// ⚠️ 必须显式引入 `Window` 完整定义：`trackball_settings.h` 经 `ui/pointer_event.h` 间接
// 看到 `ui/window_event.h` 的 `observer_ptr<Window> window_`，而其**内联构造/访问器**
// 一旦被实例化就需要 `Window` 完整（同 `src/ui/keyboard.cpp:13` 的既有处理）。
#include <asg/app/window.h>
#include <asg/io/input.h>
#include <asg/io/output.h>

#include <cstdint>

namespace asg
{

void TrackballSettings::read(Input& input)
{
    // ⚠️ 每次 `read("key", v)` 在键缺失时**保持 `v` 的现值**（`Input::read` 先 match 再读）
    //    ⇒ 用"当前成员值"作入参即可天然实现"缺失 = 保持块内默认值"（值约定 §4.2 第 3 条）。

    // ButtonMask：无作用域枚举 ⇒ 经 uint16_t 数值通道（枚举指针不能隐式转整型指针）。
    uint16_t rotate_mask = static_cast<uint16_t>(rotate_button_mask);
    input.read("rotate_button_mask", rotate_mask);
    rotate_button_mask = static_cast<ButtonMask>(rotate_mask);

    uint16_t pan_mask = static_cast<uint16_t>(pan_button_mask);
    input.read("pan_button_mask", pan_mask);
    pan_button_mask = static_cast<ButtonMask>(pan_mask);

    uint16_t zoom_mask = static_cast<uint16_t>(zoom_button_mask);
    input.read("zoom_button_mask", zoom_mask);
    zoom_button_mask = static_cast<ButtonMask>(zoom_mask);

    float scale = zoom_scale;
    input.read("zoom_scale", scale);
    zoom_scale = scale;

    // bool：通道层是 int8_t（0/1），显式走 int8 以免依赖 bool 的位表示。
    int8_t throw_flag = supports_throw ? int8_t{1} : int8_t{0};
    input.read("supports_throw", throw_flag);
    supports_throw = throw_flag != 0;

    float zoom_floor = zoom_min_distance_ratio;
    input.read("zoom_min_distance_ratio", zoom_floor);
    zoom_min_distance_ratio = zoom_floor;
}

void TrackballSettings::write(Output& output) const
{
    // `write_value<W>` 按值接收（`Output::write(const char*, Args&...)` 要左值）
    // ⇒ 枚举/三元表达式这类 prvalue 也能直接写。
    output.write_value<uint16_t>("rotate_button_mask", static_cast<uint16_t>(rotate_button_mask));
    output.write_value<uint16_t>("pan_button_mask", static_cast<uint16_t>(pan_button_mask));
    output.write_value<uint16_t>("zoom_button_mask", static_cast<uint16_t>(zoom_button_mask));
    output.write_value<float>("zoom_scale", zoom_scale);
    output.write_value<int8_t>("supports_throw", supports_throw ? int8_t{1} : int8_t{0});
    output.write_value<float>("zoom_min_distance_ratio", zoom_min_distance_ratio);
}

} // namespace asg
