#include <pls/app/trackball.h>

#include <pls/app/window.h>
#include <pls/maths/transform.h>

#include <cmath>

namespace pls
{

ref_ptr<Trackball> Trackball::create()
{
    return ref_ptr<Trackball>(new Trackball());
}

ref_ptr<Trackball> Trackball::create(ref_ptr<Camera> camera)
{
    return ref_ptr<Trackball>(new Trackball(std::move(camera)));
}

Trackball::~Trackball() = default;

const char* Trackball::class_name() const noexcept
{
    return "pls::Trackball";
}

ref_ptr<LookAt> Trackball::look_at() const
{
    if (!camera_) return {};
    return camera_->view_matrix().cast<LookAt>();
}

void Trackball::restore_home_viewpoint()
{
    auto la = look_at();
    if (la) apply_viewpoint(*la, home_);
}

void Trackball::apply_viewpoint(LookAt& la, const Viewpoint& viewpoint)
{
    la.eye = viewpoint.eye;
    la.center = viewpoint.center;
    la.up = viewpoint.up;
    // 重新正交化 up（与 LookAt 构造一致，避免直接赋值引入倾斜）。
    vec3 forward = normalize(la.center - la.eye);
    vec3 side = normalize(cross(forward, la.up));
    la.up = normalize(cross(side, forward));
}

void Trackball::rotate_view(LookAt& la, const vec3& axis, float angle) const
{
    // 在相机局部空间旋转（对齐 VSG Trackball::rotate，L586-599）：tball 返回的 axis
    // 是相机 NDC/屏幕空间轴，不能直接当世界空间轴用——相机旋转后 NDC 轴与世界轴
    // 错配，长时间旋转必然累积混乱（此前「转久了就乱」的根因）。
    // 流程：lookAt 转进相机空间 → 绕 center 在相机空间旋转 → inverse 转回世界。
    mat4 rotation = rotate(angle * rotate_scale_, axis);
    mat4 lv = lookAt(la.eye, la.center, la.up);
    vec3 center_eye_space = lv * la.center;
    mat4 matrix = inverse(lv) * translate(center_eye_space) * rotation * translate(-center_eye_space) * lv;
    la.eye = matrix * la.eye;
    la.center = matrix * la.center;
    // 重新正交化 up：float 精度下旋转误差累积会导致 up 漂移，每次旋转后重建
    // 正交 up（对齐 VSG rotate() 的 normalize 与 apply_viewpoint 范式）。
    vec3 forward = normalize(la.center - la.eye);
    vec3 side = normalize(cross(forward, la.up));
    la.up = normalize(cross(side, forward));
}

void Trackball::pan_view(LookAt& la, float dx, float dy, float height) const
{
    vec3 forward = normalize(la.center - la.eye);
    vec3 right = normalize(cross(forward, la.up));
    vec3 up = cross(right, forward);  // 与 forward/right 正交，避免依赖可能未正交的 la.up
    float dist = length(la.center - la.eye);
    // 每像素世界尺寸：高度方向覆盖约 2*dist（简化，不精确依赖 fov）。
    float world_per_pixel = pan_scale_ * 2.0f * dist / height;
    vec3 delta = (-dx * right + dy * up) * world_per_pixel;
    la.eye += delta;
    la.center += delta;
}

void Trackball::zoom_view(LookAt& la, float delta) const
{
    vec3 forward = normalize(la.center - la.eye);
    float dist = length(la.center - la.eye);
    // 指数缩放：滚轮每格按固定比例缩放，避免近距离步长过大。
    float new_dist = dist * std::exp(-delta * zoom_scale_);
    la.eye = la.center - forward * new_dist;
}

vec4 Trackball::tball(float x1, float y1, float x2, float y2, float width, float height)
{
    // 窗口坐标 → NDC [-1, 1]：X 直接映射；Y 保持向下（窗口原点左上）。
    auto to_ndc = [width, height](float x, float y) {
        return vec2(x / width * 2.0f - 1.0f, y / height * 2.0f - 1.0f);
    };

    // 轨迹球投影：圆内落到球面，圆外落到双曲面（对齐 VSG tball 算法）。
    auto project = [](float x, float y) {
        constexpr float r = 0.5f;
        float d = std::sqrt(x * x + y * y);
        if (d < r * 0.70710678118654752440f) {
            return std::sqrt(r * r - d * d);
        }
        float t = r / 1.41421356237309504880f;
        return t * t / d;
    };

    vec2 n1 = to_ndc(x1, y1);
    vec2 n2 = to_ndc(x2, y2);
    // 关键：构造球面坐标时翻转 Y（-n.y）。屏幕 y 向下、NDC Y 向上（Diligent 统一
    // DirectX 约定 + PLS perspective 用 +f 不翻转），二者方向相反，若不翻转则
    // 垂直拖动方向与相机旋转方向错乱（对齐 VSG tbc 的 -v.y）。
    vec3 a(n1.x, -n1.y, project(n1.x, -n1.y));
    vec3 b(n2.x, -n2.y, project(n2.x, -n2.y));

    // 旋转轴 = cross(当前点, 上一个点)（对齐 VSG Trackball::apply(MoveEvent&) 的
    // cross(control_tbc, prev_tbc)）。此前写成 cross(a, b)（prev × current），参数
    // 顺序反了导致旋转轴反向 → 左键拖动旋转方向反向（拖右实际左转）。
    vec3 axis = cross(b, a);
    float axis_len = length(axis);
    if (axis_len < 1e-6f) {
        return vec4(0.0f, 0.0f, 1.0f, 0.0f);  // 无旋转
    }
    axis /= axis_len;
    float angle = std::asin(axis_len / (length(a) * length(b)));
    return vec4(axis.x, axis.y, axis.z, angle);
}

void Trackball::apply(ButtonPressEvent& event)
{
    // 记录按下的按钮位（对齐 VSG：mask 位 = 1 << (button + 7)）。
    button_mask_ = static_cast<ButtonMask>(button_mask_ | (1u << (event.button_ + 7u)));
    last_x_ = event.x_;
    last_y_ = event.y_;
}

void Trackball::apply(ButtonReleaseEvent& event)
{
    button_mask_ = static_cast<ButtonMask>(button_mask_ & ~(1u << (event.button_ + 7u)));
}

void Trackball::apply(MoveEvent& event)
{
    auto la = look_at();
    if (!la) return;

    auto window = event.window_.ref_ptr();
    float width = window ? static_cast<float>(window->width()) : 1.0f;
    float height = window ? static_cast<float>(window->height()) : 1.0f;

    if (button_mask_ & BUTTON_MASK_1) {
        // 左键：轨迹球旋转。
        vec4 t = tball(static_cast<float>(last_x_), static_cast<float>(last_y_),
                       static_cast<float>(event.x_), static_cast<float>(event.y_), width, height);
        if (t.w != 0.0f) rotate_view(*la, vec3(t.x, t.y, t.z), t.w);
    } else if (button_mask_ & BUTTON_MASK_2) {
        // 中键：平移。
        float dx = static_cast<float>(event.x_ - last_x_);
        float dy = static_cast<float>(event.y_ - last_y_);
        pan_view(*la, dx, dy, height);
    }

    last_x_ = event.x_;
    last_y_ = event.y_;
}

void Trackball::apply(ScrollWheelEvent& event)
{
    auto la = look_at();
    if (!la) return;
    zoom_view(*la, event.delta_.y);
}

void Trackball::apply(KeyPressEvent& event)
{
    auto la = look_at();
    if (!la) return;

    KeySymbol key = event.key_base_;

    // 视点切换：空格回 home，数字键回预设。
    if (key == KEY_Space) {
        apply_viewpoint(*la, home_);
        return;
    }
    auto it = key_viewpoints_.find(key);
    if (it != key_viewpoints_.end()) {
        apply_viewpoint(*la, it->second);
        return;
    }

    // 键盘漫游：即时步进（按住时依赖 GLFW auto-repeat 持续触发）。
    vec3 forward = normalize(la->center - la->eye);
    vec3 right = normalize(cross(forward, la->up));
    vec3 up = cross(right, forward);

    float move = key_move_scale_ * length(la->center - la->eye);  // 平移步长随距离缩放
    float turn = key_rotate_scale_;                                // 旋转步长（弧度）

    switch (key) {
        // 平移（a/d 左右、w/s 前后、e/q 上下）。
        case KEY_a:
            la->eye -= right * move;
            la->center -= right * move;
            break;
        case KEY_d:
            la->eye += right * move;
            la->center += right * move;
            break;
        case KEY_w:
            la->eye += forward * move;
            la->center += forward * move;
            break;
        case KEY_s:
            la->eye -= forward * move;
            la->center -= forward * move;
            break;
        case KEY_e:
            la->eye += up * move;
            la->center += up * move;
            break;
        case KEY_q:
            la->eye -= up * move;
            la->center -= up * move;
            break;
        // 旋转（j/l 左右转、i/k 俯仰、u/o 滚转）。
        case KEY_j:
            rotate_view(*la, up, turn);
            break;
        case KEY_l:
            rotate_view(*la, up, -turn);
            break;
        case KEY_i:
            rotate_view(*la, right, -turn);
            break;
        case KEY_k:
            rotate_view(*la, right, turn);
            break;
        case KEY_u:
            rotate_view(*la, forward, turn);
            break;
        case KEY_o:
            rotate_view(*la, forward, -turn);
            break;
        default:
            break;
    }
}

void Trackball::apply(FocusOutEvent& event)
{
    // 失焦时清空按钮状态，避免拖拽卡死。
    button_mask_ = BUTTON_MASK_OFF;
}

} // namespace pls
