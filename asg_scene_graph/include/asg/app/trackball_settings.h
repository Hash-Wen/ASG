#pragma once

// ---------------------------------------------------------------------------
// TrackballSettings —— Trackball 的**手感常量**配置块（`V6.16` 机制的**首个真实消费者**）
//
// **形态**（`decisions.md` **D106** 口径 ③）：纯值类型 struct、**无基类**、零业务逻辑 ——
// 只带"稳定短名 + 成员 + `read`/`write`"。由 `Settings::set<T>` / `find<T>` 承载，
// 经 `HasReadWrite` 自动分发到 JSON 后端（**零新抽象、零继承**）。
//
// ⚠️ **本块的默认值必须与 `Trackball` 的成员默认值逐项一致** —— 否则
// `apply_options` 会在"链上没有该段"时**改变既有行为**（零扰动的构造性前提）。
//
// ⚠️ **本轮覆盖"手感常量"6 项**（3 个按钮掩码 + 缩放速率 + 惯性开关 + **缩放下限比例**；
//    `Trackball` 另有 **12 个键位**（`KeySymbol`）待**枚举字符串化**后并入
//    （值约定 §4.2 第 1 条：枚举一律字符串 ⇒ 需要 `to_string(KeySymbol)` 全套，
//    属独立小任务）。⇒ 设计页 §5 的"17 项"本轮落地为 **5 项 + 12 项待接**。
//
// ⚠️ **通道细节**：
//   - `ButtonMask` 是**无作用域枚举** `enum ButtonMask : uint16_t`（`ui/pointer_event.h`）
//     ⇒ 经 `uint16_t` 数值通道读写（枚举**指针**不能隐式转整型指针，故先落局部变量）；
//   - `bool` 在 `Input`/`Output` 通道层**退化为 `int8_t`**（基类无 bool 通道，VSG 同款）
//     ⇒ JSON 里是整数 `0`/`1`（设计页 §4.1 已记）。
//
// **依赖**：本头只前向声明 `Input`/`Output`（引用参数够用），完整类型在 .cpp 里引入 ——
// 与 `state/image.cpp`·`sampler.cpp`·`material.cpp` 的既有手法同款（设计页 §3.3）。
// ---------------------------------------------------------------------------

#include <asg/ui/pointer_event.h>

#include <cstdint>

namespace asg
{

class Input;
class Output;

// ⚠️ `ASG_API` 是必需的：块的 `read`/`write` 是**类内声明 + 自己 .cpp 里定义**的
//    out-of-line 符号（设计页 §3.3）⇒ 不导出的话使用方（示例 / 测试）链接不到。
//    它**不改变**"纯值类型 struct、无基类"这一形态（导出宏只管 DLL 符号）。
struct ASG_API TrackballSettings
{
    // 配置块稳定短名（D106 口径 ②；**同时是 JSON 段名 = 对外契约**）。
    static constexpr const char* k_options_name = "trackball";

    // --- 默认值 = `Trackball` 的成员默认值（逐项对齐，**改动须同时改两处**）--------
    ButtonMask rotate_button_mask = BUTTON_MASK_1; // 左键拖拽：轨迹球旋转
    ButtonMask pan_button_mask = BUTTON_MASK_2;    // 中键拖拽：平移
    ButtonMask zoom_button_mask = BUTTON_MASK_3;   // 右键拖拽：缩放
    float zoom_scale = 1.0f;                       // 右键缩放速率
    bool supports_throw = true;                    // 松手后按当前速率继续（惯性）
    // 缩放下限：拉近后 eye-center 距离不低于 `zoom_min_distance_ratio × 参考距离`（`0` = 关，
    // 退回严格 VSG 行为）。语义见 `app/trackball.h` 的差异表（`V6.12` ③）。
    float zoom_min_distance_ratio = 0.01f;

    void read(Input& input);
    void write(Output& output) const;
};

} // namespace asg
