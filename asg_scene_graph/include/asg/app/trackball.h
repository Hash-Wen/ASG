#pragma once

// ---------------------------------------------------------------------------
// Trackball 相机交互控制器，参考 vsg::app::Trackball 迁移。
//
// 职责：把鼠标/键盘/滚轮事件转换为对相机 LookAt（eye/center/up）的修改，实现
// 「旋转 / 平移 / 缩放」三种基本相机操作。
//
// 裁剪说明（对齐 docs/planning/archive/roadmap_v2.md 3.3 决策）：
//   - 触摸事件、惯性 throw、视点动画、经纬度/椭球模型（EllipsoidModel）均不实现；
//   - 键盘漫游采用「按键即时步进」（依赖 GLFW auto-repeat 提供持续移动），
//     不引入 Keyboard 持续按键状态类，留待需要平滑漫游时再补。
//
// 依赖：core（Visitor/Inherit）、maths（vec3/mat4）、app（Camera/LookAt）、
//      ui（事件数据）。零外部依赖。
// ---------------------------------------------------------------------------

#include <asg/app/camera.h>
#include <asg/core/inherit.h>
#include <asg/core/visitor.h>
#include <asg/maths/vec3.h>
#include <asg/maths/vec4.h>
#include <asg/ui/key_event.h>
#include <asg/ui/pointer_event.h>
#include <asg/ui/scroll_wheel_event.h>
#include <asg/ui/window_event.h>

#include <cstdint>
#include <map>
#include <utility>

namespace asg
{

class ASG_API Trackball : public Inherit<Visitor, Trackball>
{
public:
    // 视点：eye/center/up 三元组，用于 home 视点与按键预设视点。
    struct Viewpoint
    {
        vec3 eye{0.0f, 0.0f, 0.0f};
        vec3 center{0.0f, 0.0f, -1.0f};
        vec3 up{0.0f, 1.0f, 0.0f};
    };

    Trackball() = default;
    explicit Trackball(ref_ptr<Camera> camera) noexcept : camera_(std::move(camera)) {}

    static ref_ptr<Trackball> create();
    static ref_ptr<Trackball> create(ref_ptr<Camera> camera);

    // 目标相机：Trackball 通过其 view_matrix() 读写 LookAt 的 eye/center/up。
    void set_camera(ref_ptr<Camera> camera) noexcept { camera_ = std::move(camera); }
    ref_ptr<Camera> camera() const noexcept { return camera_; }

    // --- 交互灵敏度（均为相对量，默认对齐 VSG 原版） ---
    void set_rotate_scale(float scale) noexcept { rotate_scale_ = scale; }          // 鼠标旋转角度系数
    void set_pan_scale(float scale) noexcept { pan_scale_ = scale; }                // 鼠标平移（相对 eye-center 距离）
    void set_zoom_scale(float scale) noexcept { zoom_scale_ = scale; }              // 滚轮缩放（指数系数）
    void set_key_move_scale(float scale) noexcept { key_move_scale_ = scale; }      // 键盘平移（相对 eye-center 距离）
    void set_key_rotate_scale(float scale) noexcept { key_rotate_scale_ = scale; }  // 键盘旋转（弧度/次）

    // --- 视点预设 ---
    // 注册按键 → 视点（数字键等，对齐 VSG addKeyViewpoint）。
    void add_key_viewpoint(KeySymbol key, const Viewpoint& viewpoint) { key_viewpoints_[key] = viewpoint; }
    // 设置/读取 home 视点（空格键切回）。
    void set_home_viewpoint(const Viewpoint& viewpoint) noexcept { home_ = viewpoint; }
    const Viewpoint& home_viewpoint() const noexcept { return home_; }
    // 立即把相机切到 home 视点。
    void restore_home_viewpoint();

    // --- 事件响应（Inherit 双重派发） ---
    void apply(ButtonPressEvent& event) override;
    void apply(ButtonReleaseEvent& event) override;
    void apply(MoveEvent& event) override;
    void apply(ScrollWheelEvent& event) override;
    void apply(KeyPressEvent& event) override;
    void apply(FocusOutEvent& event) override;

    const char* class_name() const noexcept override;

protected:
    ~Trackball() override;

private:
    // 取相机当前 LookAt（view_matrix() cast 失败返回空）。
    ref_ptr<LookAt> look_at() const;

    // 把 LookAt 直接设置为某个视点（重新正交化 up）。
    static void apply_viewpoint(LookAt& la, const Viewpoint& viewpoint);

    // 绕 center 旋转 eye 与 up（axis 单位向量，angle 弧度，内部乘 rotate_scale_）。
    void rotate_view(LookAt& la, const vec3& axis, float angle) const;

    // 屏幕空间平移（dx/dy 像素增量），按 eye-center 距离缩放（内部乘 pan_scale_）。
    void pan_view(LookAt& la, float dx, float dy, float height) const;

    // 沿视线缩放（指数，delta 为滚轮增量，内部乘 zoom_scale_）。
    void zoom_view(LookAt& la, float delta) const;

    // 轨迹球：两个窗口坐标点 → (axis.x, axis.y, axis.z, angle)。
    static vec4 tball(float x1, float y1, float x2, float y2, float width, float height);

    ref_ptr<Camera> camera_;

    // 鼠标拖拽状态：按下按钮集合 + 上次指针位置（MoveEvent 增量用）。
    ButtonMask button_mask_ = BUTTON_MASK_OFF;
    int32_t last_x_ = 0;
    int32_t last_y_ = 0;

    // 交互灵敏度。
    float rotate_scale_ = 1.0f;
    float pan_scale_ = 1.0f;
    // 指数缩放系数：zoom_view 里 new_dist = dist * exp(-delta * zoom_scale_)。
    // delta 是滚轮每格位移（GLFW yoffset，一格 ≈ 1.0）。0.15 表示每格缩约 14%
    // （exp(-0.15)≈0.86）；此前 0.001 太小，每格仅缩 0.1%，滚轮几乎无效。
    float zoom_scale_ = 0.15f;
    float key_move_scale_ = 0.05f;
    float key_rotate_scale_ = 0.05f;

    // home 视点 + 按键预设视点。
    Viewpoint home_;
    std::map<KeySymbol, Viewpoint> key_viewpoints_;
};

} // namespace asg
