#pragma once

// ---------------------------------------------------------------------------
// Trackball —— 轨迹球相机操纵器（**按 VSG 原版完整移植**，2026-10-08 重写）
//
// 参考实现：`vsg::Trackball`（`VulkanSceneGraph/src/vsg/app/Trackball.cpp`，原版 MIT；
// 逐函数对照与差异表见 `docs/reference/vsg_migration/06_app_mapping.md`）。
//
// **为什么重写**：旧版是里程碑 B "先跑通"的简化实现，`roadmap_v2 §4.4` 登记的六条
// 技术债里有三条出在这里，且实际手感问题集中在下列十条 —— 本次逐条对齐 VSG：
//
//   ① **归一化基准 = 渲染区**（旧版用**帧缓冲**尺寸；指针事件是**窗口坐标**，高 DPI
//      下两者差一个系统缩放比例(本机 125%) ⇒ 灵敏度随机器漂移、球面分界跟着漂）；
//   ② **tbc 用 VSG 的平滑投影** `h = 0.5 + cos(l·π)·0.5`（旧版 Holroyd 球面+双曲面：
//      球面只覆盖 |n| < 0.354，窗口大部分落在"平面区"，靠边缘拖拽会退化成滚转）；
//   ③ **ndc 做 aspect 校正**（x 乘 aspectRatio）⇒ 轨迹球在像素空间是**圆**；旧版是
//      椭圆（宽窗口下横向明显更钝）；
//   ④ **三键语义**：左=旋转 / 中=平移 / 右=拖拽缩放（旧版漏了右键缩放，且按钮映射
//      错位 —— 中键实际无响应）；
//   ⑤ **惯性 throw**：松手时指针仍在动 ⇒ 按当前速率继续（旧版松手即停）；
//   ⑥ **视点缓动**：键位视点用 `smoothstep` 插值（旧版硬切）；
//   ⑦ **持续按键漫游**：`Keyboard` + FrameEvent 按帧积分（旧版靠 GLFW auto-repeat，
//      起手 ~500ms 才动、速率跨平台不一致）；
//   ⑧ **handled_ 置位**：事件被消费后置位，多处理器共存不重复处理（旧债⑥）；
//   ⑨ **渲染区判定**：指针不在渲染区内不响应（旧债⑤）；
//   ⑩ **空格视点 = 构造时的启动视角**（旧版默认 eye=原点且示例从不注册 ⇒ 按空格
//      相机瞬移到原点、钻进居中放置的模型内部）；
//   （另：旧债③"LookAt 实时 cast 不缓存"一并偿还 —— 构造时缓存 `ref_ptr<LookAt>`。）
//
// 依赖：core（Visitor/Inherit/ref_ptr）、maths、app（Camera/LookAt/Window）、
//      ui（事件 + Keyboard + FrameEvent）。
//
// **与 VSG 的差异（全部有理由）**：
//   - 裁剪：触摸事件（无触摸需求）、`EllipsoidModel` 大地坐标与 `clampToGlobe`
//     （无 GIS 场景）、`windowOffsets` 多点拼屏（asg 是多窗口而非单窗口多视口，
//     事件的 `window_` 已能定位来源）、`double` 精度（全库 float）、`FrameStamp`
//     （改用 FrameEvent 自带的时间戳 + 帧序号）；
//   - 增加：失焦时一并清 `has_pointer_focus_`（防 Alt-Tab 换窗松手后"拖拽卡住"）；
//   - 增加：FrameEvent 里对 dt 取上限（防调试暂停/拖动窗口后一帧冲出去）；
//   - 增加：**缩放下限护栏**（`zoom_min_distance_ratio`，v6 `V6.12` ③ / `CHANGELOG` **`C97`**）
//     —— VSG 原版 `rotate()/pan()/zoom()` 三件套里 `zoom` **无下限**：连续拉近会让 eye **穿过**
//     center（`center-eye` 反向 ⇒ look_at 退化，画面翻转 / 被近平面剖开，实测在 `model_viewer`
//     上拖几格即出现）。护栏把它钳在**参考距离**的 `zoom_min_distance_ratio` 倍（默认 1%）；
//     设 `0` = 严格 VSG 行为（可关）。**参考距离**在每次"重新摆位"时刷新：构造、`set_camera`、
//     `set_viewpoint`（见 `reference_distance_`）—— 换模型 / 切视点后下限跟着走，不残留旧尺度。
// ---------------------------------------------------------------------------

#include <asg/app/camera.h>
#include <asg/app/view_matrix.h>
#include <asg/app/window.h>
#include <asg/core/inherit.h>
#include <asg/core/ref_ptr.h>
#include <asg/core/visitor.h>
#include <asg/maths/vec2.h>
#include <asg/maths/vec3.h>
#include <asg/ui/frame_event.h>
#include <asg/ui/key_event.h>
#include <asg/ui/keyboard.h>
#include <asg/ui/pointer_event.h>
#include <asg/ui/scroll_wheel_event.h>
#include <asg/ui/window_event.h>

#include <map>
#include <utility>

namespace asg
{

// 配置上下文（`config` 域）。只用于 `apply_options` / `capture_options` 的引用参数，
// 故**前向声明**即可 —— 本头不拉入 `config` / `io` 的头（完整类型在 .cpp 里引入）。
class Settings;

class ASG_API Trackball : public Inherit<Visitor, Trackball>
{
public:
    explicit Trackball(ref_ptr<Camera> camera) noexcept;

    static ref_ptr<Trackball> create(ref_ptr<Camera> camera);

    // 目标相机（Trackball 通过其 view_matrix() 读写 LookAt 的 eye/center/up）。
    void set_camera(ref_ptr<Camera> camera) noexcept;
    ref_ptr<Camera> camera() const noexcept { return camera_; }

    // --- 轨迹球坐标换算（对齐 VSG ndc / tbc）----------------------------------
    // 事件坐标 → NDC（含 aspect 校正）。归一化基准见 render_area()。
    vec2 ndc(const PointerEvent& event) const;
    // 事件坐标 → 轨迹球球面/平面坐标（第三维由 l 决定）。
    vec3 tbc(const PointerEvent& event) const;
    // 事件坐标是否落在渲染区内（对齐 VSG withinRenderArea）。
    bool within_render_area(const PointerEvent& event) const;

    // --- 三个基本操作（对齐 VSG：virtual，便于派生定制）------------------------
    // 绕 center 旋转 eye/up；axis 为**相机空间**轴（由 tbc 的叉积给出）。
    virtual void rotate(double angle, const vec3& axis);
    // 沿视线缩放：ratio > 0 拉近（eye 向 center 靠拢，距离缩为 1-ratio 倍）。
    virtual void zoom(double ratio);
    // 屏幕空间平移：delta 为 **NDC** 增量，世界位移 = 0.25 × eye-center 距离。
    virtual void pan(const vec2& delta);

    // --- 视点（对齐 VSG addKeyViewpoint / setViewpoint）-----------------------
    struct Viewpoint
    {
        ref_ptr<LookAt> look_at;
        double duration = 0.0; // 0 = 瞬时切换；> 0 = 按秒缓动（smoothstep）
    };

    void add_key_viewpoint(KeySymbol key, ref_ptr<LookAt> look_at, double duration = 1.0);
    // 切到指定视点：duration > 0 时从当前视点缓动过去（对齐 VSG，默认 1 秒）。
    void set_viewpoint(ref_ptr<LookAt> look_at, double duration = 1.0);
    const std::map<KeySymbol, Viewpoint>& key_viewpoint_map() const noexcept { return key_viewpoint_map_; }
    // 是否正在做视点缓动（动画期间不响应 throw）。
    bool animating() const noexcept { return static_cast<bool>(end_look_at_); }

    // --- 事件响应（Inherit 双重派发，对齐 VSG 的重载集合）----------------------
    void apply(KeyPressEvent& event) override;
    void apply(KeyReleaseEvent& event) override;
    void apply(FocusInEvent& event) override;
    void apply(FocusOutEvent& event) override;
    void apply(ButtonPressEvent& event) override;
    void apply(ButtonReleaseEvent& event) override;
    void apply(MoveEvent& event) override;
    void apply(ScrollWheelEvent& event) override;
    // 每帧推进：键盘漫游积分 / 惯性 throw / 视点缓动（对齐 VSG apply(FrameEvent&)）。
    void apply(FrameEvent& event) override;

    const char* class_name() const noexcept override;

    // ------------------------------------------------------------------
    // 可调项（默认值 = VSG 原版）
    // ------------------------------------------------------------------

    // 按钮语义（注意 ButtonMask 用 VSG/X11 惯例：1=左 2=中 3=右；
    // GLFW 的编号不同，映射见 window.cpp 的 button_mask_for_glfw_button）。
    ButtonMask rotate_button_mask = BUTTON_MASK_1; // 左键拖拽：轨迹球旋转
    ButtonMask pan_button_mask = BUTTON_MASK_2;    // 中键拖拽：平移
    ButtonMask zoom_button_mask = BUTTON_MASK_3;   // 右键拖拽：缩放（向下拖 = 拉近）

    float zoom_scale = 1.0f;    // 右键缩放速率
    bool supports_throw = true; // 松手后按当前速率继续（惯性）

    // 缩放下限：拉近后 eye-center 距离不低于 `zoom_min_distance_ratio × 参考距离`。
    // `0` = 关闭（严格 VSG 行为：允许穿过 center）。参考距离见 `reference_distance_`。
    float zoom_min_distance_ratio = 0.01f;

    // 键盘漫游键位（默认对齐 VSG：ad 左右转 / ws 俯仰 / qe 滚转 / oi 前后 /
    // ←→↑↓ 平移）。注意：**这与旧实现完全不同**（旧版 WASD 是平移、JKILUO 是旋转）。
    KeySymbol turn_left_key = KEY_a;
    KeySymbol turn_right_key = KEY_d;
    KeySymbol pitch_up_key = KEY_w;
    KeySymbol pitch_down_key = KEY_s;
    KeySymbol roll_left_key = KEY_q;
    KeySymbol roll_right_key = KEY_e;
    KeySymbol move_forward_key = KEY_o;
    KeySymbol move_backward_key = KEY_i;
    KeySymbol move_left_key = KEY_Left;
    KeySymbol move_right_key = KEY_Right;
    KeySymbol move_up_key = KEY_Up;
    KeySymbol move_down_key = KEY_Down;

    // ------------------------------------------------------------------
    // 配置（`V6.16` 机制；块 = `TrackballSettings`，见 `app/trackball_settings.h`）
    // ------------------------------------------------------------------

    // 取配置链上的 `TrackballSettings`（**逐键合并**）并写入本对象。
    // ⚠️ 链上**没有**该段 ⇒ 原样不动（保持成员默认值 ⇒ 零扰动，构造性）。
    void apply_options(const Settings& settings);

    // 把当前值写进 `settings` 的**当前层**（回读生效值 = 机制的输出端）。
    void capture_options(Settings& settings) const;

protected:
    ~Trackball() override;

private:
    // 渲染区（**窗口坐标**，含偏移）：① 相机显式 viewport（多视口场景）；
    // ② 否则窗口客户区（全窗 viewport）。归一化与"是否在渲染区内"都以它为准。
    Camera::Viewport render_area(const WindowEvent& event) const;

    // 拖拽语义（对齐 VSG UpdateMode）：按下时按按钮定，松手后仍被 throw 复用。
    enum UpdateMode
    {
        INACTIVE = 0,
        ROTATE,
        PAN,
        ZOOM
    };

    ref_ptr<Camera> camera_;
    // 构造时缓存的 LookAt（对齐 VSG `_lookAt`；偿旧债③）。
    ref_ptr<LookAt> look_at_;
    ref_ptr<Keyboard> keyboard_;

    bool has_keyboard_focus_ = false;
    bool has_pointer_focus_ = false;
    bool last_pointer_within_render_area_ = false;

    // 缩放下限的**参考距离** = 最近一次"重新摆位"时的 eye-center 距离（构造 / set_camera /
    // set_viewpoint 刷新）。0 ⇒ 尚未取到参考 ⇒ 护栏不生效（不猜一个没依据的尺度）。
    float reference_distance_ = 0.0f;

    UpdateMode update_mode_ = INACTIVE;
    float zoom_previous_ratio_ = 0.0f;
    vec2 pan_;                  // 本帧平移量（NDC），供 throw 复用
    float rotate_angle_ = 0.0f; // 本帧旋转角，供 throw 复用
    vec3 rotate_axis_;

    time_point previous_time_ = {};
    // 上一个指针事件（按下或移动）。用 ref_ptr 持有 —— 事件列表每帧清空，VSG 的
    // 做法是让上一事件**活到下一次**，从而无需 last_x_/last_y_ 这类字段。
    ref_ptr<PointerEvent> previous_pointer_event_;
    float previous_delta_ = 0.0f;
    bool thrown_ = false;

    time_point start_time_ = {};
    ref_ptr<LookAt> start_look_at_;
    ref_ptr<LookAt> end_look_at_;
    double animation_duration_ = 0.0;

    std::map<KeySymbol, Viewpoint> key_viewpoint_map_;
};

} // namespace asg
