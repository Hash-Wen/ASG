// Trackball 实现 —— 按 VSG 原版移植（2026-10-08）。
//
// 逐函数对照 `vsg::Trackball`（VulkanSceneGraph，MIT），差异与理由见头文件顶部。
// 移植时的取值要点（不要"顺手优化"，这些是与上游对齐的部分）：
//   - rotate：在**相机空间**绕 center 旋转，再转回世界（VSG rotate() 同构），
//     因此 tbc 给出的屏幕空间轴无需预先变换；
//   - up 的更新方式 = 矩阵作用于「eye + up」的**偏移量**（不是直接乘 up），
//     这样滚转会被保留且不引入漂移；
//   - pan：delta 为 NDC 增量，世界位移 = 0.25 × eye-center 距离；
//   - zoom：ratio > 0 拉近（eye 向 center 靠拢）；滚轮每格 ±0.1；
//   - 归一化基准 = 渲染区（相机 viewport 优先，否则窗口**客户区**）。

#include <asg/app/trackball.h>

#include <asg/app/trackball_settings.h>
#include <asg/config/settings.h>
#include <asg/maths/common.h>
#include <asg/maths/transform.h>

#include <algorithm>
#include <cmath>

namespace asg
{

namespace
{

// 键盘"按住时长 → 速度"（对齐 VSG apply(FrameEvent&) 内的 times2speed lambda）：
//   - 仍按住：speed = min(按住时长, 1s) ⇒ 起手 1 秒内线性加速，之后匀速；
//   - 已释放：speed = min(按住时长, 1s) - 释放后时长 ⇒ 自然滑行减速到 0，
//     不需要额外状态机（"松手后滑一下"的手感就来自这里）。
double times_to_speed(const std::pair<double, double>& duration)
{
    if (duration.first <= 0.0) return 0.0;

    double speed = duration.first >= 1.0 ? 1.0 : duration.first;
    if (duration.second > 0.0)
    {
        speed -= duration.second;
        return speed > 0.0 ? speed : 0.0;
    }
    return speed;
}

// 三个分量是否全零（VSG 用 `if (rot || move)` 的向量真值，asg 的 Vec3 无该转换）。
bool nonzero(const vec3& v) noexcept
{
    return v.x != 0.0f || v.y != 0.0f || v.z != 0.0f;
}

// 单帧 dt 上限：正常帧 ≪ 16ms；调试断点 / 拖动窗口 / 系统休眠后一帧可能积累数秒，
// 不设上限会让键盘漫游与惯性"一帧冲出去很远"（VSG 无此保护，属 +1 安全项）。
constexpr double k_max_frame_delta = 0.1;

} // namespace

Trackball::Trackball(ref_ptr<Camera> camera) noexcept :
    camera_(std::move(camera))
{
    previous_time_ = clock::now();
    keyboard_ = Keyboard::create();

    if (camera_)
    {
        look_at_ = camera_->view_matrix().cast<LookAt>();
    }

    // 缩放下限的**参考距离**（`V6.12` ③）：构造时的启动视角就是基准（换模型 / 切视点会刷新）。
    if (look_at_)
    {
        reference_distance_ = length(look_at_->center - look_at_->eye);
    }

    // 对齐 VSG 构造：把**当前**视角注册为空格键视点（1 秒缓动）。
    // 这一条直接修掉旧版缺陷 —— 旧版 home 默认 eye=原点、示例又从不注册 ⇒
    // 按空格相机瞬移到原点，钻进了居中放置的模型内部。
    if (look_at_)
    {
        add_key_viewpoint(KEY_Space, LookAt::create(*look_at_), 1.0);
    }
}

ref_ptr<Trackball> Trackball::create(ref_ptr<Camera> camera)
{
    return ref_ptr<Trackball>(new Trackball(std::move(camera)));
}

Trackball::~Trackball() = default;

const char* Trackball::class_name() const noexcept
{
    return "asg::Trackball";
}

void Trackball::set_camera(ref_ptr<Camera> camera) noexcept
{
    camera_ = std::move(camera);
    look_at_ = camera_ ? camera_->view_matrix().cast<LookAt>() : ref_ptr<LookAt>();

    // 换相机 = 重新摆位 ⇒ 参考距离跟着重取（否则缩放下限残留旧相机的尺度）。
    reference_distance_ = look_at_ ? length(look_at_->center - look_at_->eye) : 0.0f;
}

// ---------------------------------------------------------------------------
// 渲染区 / 坐标换算
// ---------------------------------------------------------------------------

Camera::Viewport Trackball::render_area(const WindowEvent& event) const
{
    // ① 相机显式 viewport（width/height > 0 才有效；默认 0 表示"全窗"）。
    if (camera_)
    {
        const Camera::Viewport& vp = camera_->viewport();
        if (vp.width > 0 && vp.height > 0)
        {
            return vp;
        }
    }

    // ② 全窗：用**客户区**尺寸。⚠️ 这里必须用 client_width()/client_height()（窗口
    // 坐标，与指针事件同一坐标系），**不能**用 width()/height()（帧缓冲物理像素）——
    // 高 DPI 下后者比客户区大一个系统缩放比例，用它会让灵敏度随缩放漂移（旧版缺陷）。
    if (auto window = event.window_.ref_ptr())
    {
        Camera::Viewport vp;
        vp.width = window->client_width();
        vp.height = window->client_height();
        return vp;
    }

    return Camera::Viewport{};
}

vec2 Trackball::ndc(const PointerEvent& event) const
{
    const Camera::Viewport area = render_area(event);

    // aspect 校正（对齐 VSG ndc）：x 按宽度归一后再乘 aspectRatio ⇒ 轨迹球的
    // 单位圆在**像素空间**是正圆。旧版没这一步，宽窗口下横向要拖 1.78 倍距离才与
    // 纵向等效（"横着拖明显更钝"）。
    const float aspect = area.height > 0 ? static_cast<float>(area.width) / static_cast<float>(area.height) : 1.0f;

    const float x = static_cast<float>(event.x_ - area.x);
    const float y = static_cast<float>(event.y_ - area.y);

    return vec2(area.width > 0 ? (x / static_cast<float>(area.width) * 2.0f - 1.0f) * aspect : 0.0f,
                area.height > 0 ? (y / static_cast<float>(area.height) * 2.0f - 1.0f) : 0.0f);
}

vec3 Trackball::tbc(const PointerEvent& event) const
{
    const vec2 v = ndc(event);
    const float l = length(v);

    // Y 取反：屏幕 y 向下、NDC y 向上，二者相反（不翻转则垂直拖动方向错乱）。
    if (l < 1.0f)
    {
        // 球面：第三维随 l 平滑收敛到 0（对齐 VSG 的 cos 模型）。
        // 旧版是 Holroyd「r=0.5 球面 + 双曲面」：球面只覆盖 |n| < 0.354，窗口大部分
        // 落在双曲面（近似平面）分支，靠边缘拖拽会退化成滚转、且非线性。
        const float h = 0.5f + std::cos(l * PIf) * 0.5f;
        return vec3(v.x, -v.y, h);
    }

    // 圆外：落在平面（z = 0），仍是合法旋转（等价于"绕屏幕法线滚"）。
    return vec3(v.x, -v.y, 0.0f);
}

bool Trackball::within_render_area(const PointerEvent& event) const
{
    const Camera::Viewport area = render_area(event);
    return (event.x_ >= area.x && event.x_ < area.x + area.width) &&
           (event.y_ >= area.y && event.y_ < area.y + area.height);
}

// ---------------------------------------------------------------------------
// 三个基本操作
// ---------------------------------------------------------------------------

void Trackball::rotate(double angle, const vec3& axis)
{
    if (!look_at_) return;

    // 在**相机空间**绕 center 旋转（对齐 VSG rotate()）：tbc 给出的轴是屏幕/相机
    // 空间量，直接当世界轴用会在相机转过之后错配（旧版"转久了就乱"的根因）。
    // 这里注意：本函数名与 maths::rotate 同名 ⇒ 必须写 asg::rotate 限定，否则会
    // 解析到自身造成无限递归。
    const mat4 lv = lookAt(look_at_->eye, look_at_->center, look_at_->up);
    const vec3 center_eye_space = lv * look_at_->center;

    const mat4 matrix = inverse(lv) * translate(center_eye_space) *
                        asg::rotate(static_cast<float>(angle), axis) *
                        translate(-center_eye_space) * lv;

    // up 按**方向**变换：矩阵作用于 (eye + up) 的偏移量 ⇒ 滚转被保留、无累积漂移。
    look_at_->up = normalize(matrix * (look_at_->eye + look_at_->up) - matrix * look_at_->eye);
    look_at_->center = matrix * look_at_->center;
    look_at_->eye = matrix * look_at_->eye;
}

void Trackball::zoom(double ratio)
{
    if (!look_at_) return;

    // ratio > 0：eye 向 center 靠拢（拉近），距离缩为 1-ratio 倍（与 VSG 同式）。
    const vec3 look_vector = look_at_->center - look_at_->eye;
    const float distance = length(look_vector);
    if (distance <= 0.0f)
    {
        // eye 与 center 已重合：此时任何方向都无意义（旧实现会写回一个退化的 look_at）。
        return;
    }

    // 缩放下限护栏（`V6.12` ③）：钳住**新距离**而不是钳 ratio —— 后者在"每一帧都拉近一点"的
    // 拖拽/惯性路径上会随帧长漂（`zoom` 由 MoveEvent 与 FrameEvent 两处调用）。
    float new_distance = distance * (1.0f - static_cast<float>(ratio));
    if (zoom_min_distance_ratio > 0.0f && reference_distance_ > 0.0f)
    {
        const float floor_distance = reference_distance_ * zoom_min_distance_ratio;
        if (new_distance < floor_distance)
        {
            new_distance = floor_distance;
        }
    }

    // 按**方向**重建 eye（与原式的 `eye + look_vector * ratio` 比例等价）：`ratio > 1` 时原式会让
    // eye 越过 center（画面翻转），这里交给护栏去钳。
    look_at_->eye = look_at_->center - normalize(look_vector) * new_distance;
}

void Trackball::pan(const vec2& delta)
{
    if (!look_at_) return;

    const vec3 look_vector = look_at_->center - look_at_->eye;
    const vec3 look_normal = normalize(look_vector);
    const vec3 up_normal = look_at_->up;
    const vec3 side_normal = cross(look_normal, up_normal);

    // 每 NDC 单位的世界位移 = 0.25 × eye-center 距离（对齐 VSG）。
    // 旧实现是「2 × dist / 窗口高 × 像素数」≈ 此值的 4 倍 —— "平移一拖就飞"的根因。
    const float distance = length(look_vector) * 0.25f;

    const vec3 translation = side_normal * (-delta.x * distance) + up_normal * (delta.y * distance);
    look_at_->eye = look_at_->eye + translation;
    look_at_->center = look_at_->center + translation;
}

// ---------------------------------------------------------------------------
// 视点
// ---------------------------------------------------------------------------

void Trackball::add_key_viewpoint(KeySymbol key, ref_ptr<LookAt> look_at, double duration)
{
    key_viewpoint_map_[key] = Viewpoint{std::move(look_at), duration};
}

void Trackball::set_viewpoint(ref_ptr<LookAt> look_at, double duration)
{
    if (!look_at || !look_at_) return;

    thrown_ = false;

    // 切视点 = 重新摆位 ⇒ 参考距离取**目标**视点的距离（否则"近景视点"会被旧下限挡住拉不过去）。
    reference_distance_ = length(look_at->center - look_at->eye);

    if (duration == 0.0)
    {
        // 瞬时切换。
        look_at_->eye = look_at->eye;
        look_at_->center = look_at->center;
        look_at_->up = look_at->up;

        start_look_at_ = nullptr;
        end_look_at_ = nullptr;
        animation_duration_ = 0.0;
    }
    else
    {
        // 缓动：起点 = 当前视角快照，终点 = 目标；推进由 apply(FrameEvent&) 负责。
        start_time_ = previous_time_;
        start_look_at_ = LookAt::create(*look_at_);
        end_look_at_ = std::move(look_at);
        animation_duration_ = duration;
    }
}

// ---------------------------------------------------------------------------
// 事件
// ---------------------------------------------------------------------------

void Trackball::apply(ButtonPressEvent& event)
{
    if (event.handled_)
    {
        has_keyboard_focus_ = false;
        return;
    }

    // 指针与键盘焦点都要求"落在渲染区内按下"（对齐 VSG withinRenderArea）。
    has_pointer_focus_ = has_keyboard_focus_ = within_render_area(event);
    last_pointer_within_render_area_ = has_pointer_focus_;

    if (event.mask_ & rotate_button_mask)
        update_mode_ = ROTATE;
    else if (event.mask_ & pan_button_mask)
        update_mode_ = PAN;
    else if (event.mask_ & zoom_button_mask)
        update_mode_ = ZOOM;
    else
        update_mode_ = INACTIVE;

    // 消费事件（旧债⑥：handler 普遍不置位 ⇒ 多处理器共存时会重复处理）。
    if (has_pointer_focus_) event.handled_ = true;

    zoom_previous_ratio_ = 0.0f;
    pan_ = vec2(0.0f, 0.0f);
    rotate_angle_ = 0.0f;

    previous_pointer_event_ = ref_ptr<PointerEvent>(&event);
}

void Trackball::apply(ButtonReleaseEvent& event)
{
    if (event.handled_) return;

    if (supports_throw)
    {
        // 惯性触发条件（对齐 VSG）：松手与上一次指针事件**同毫秒** ⇒ 说明手还在动。
        thrown_ = previous_pointer_event_ &&
                  std::chrono::duration_cast<std::chrono::milliseconds>(event.time_ - previous_pointer_event_->time_).count() == 0;
    }

    last_pointer_within_render_area_ = within_render_area(event);
    has_pointer_focus_ = false;

    previous_pointer_event_ = ref_ptr<PointerEvent>(&event);
}

void Trackball::apply(MoveEvent& event)
{
    last_pointer_within_render_area_ = within_render_area(event);

    if (event.handled_ || !has_pointer_focus_) return;

    const vec2 new_ndc = ndc(event);
    const vec3 new_tbc = tbc(event);

    if (!previous_pointer_event_) previous_pointer_event_ = ref_ptr<PointerEvent>(&event);

    const vec2 prev_ndc = ndc(*previous_pointer_event_);
    const vec3 prev_tbc = tbc(*previous_pointer_event_);

    const double dt = std::chrono::duration<double, std::chrono::seconds::period>(event.time_ - previous_pointer_event_->time_).count();
    previous_delta_ = static_cast<float>(dt);
    previous_time_ = event.time_;

    if (event.mask_ & rotate_button_mask)
    {
        update_mode_ = ROTATE;
        event.handled_ = true;

        // 轴 = cross(当前, 上一)（对齐 VSG）；两向量均为单位向量 ⇒ **轴长即 sin(夹角)**，
        // 夹角取 asin 即得旋转角（旧版参数顺序曾反，导致"拖右实际左转"）。
        vec3 xp = cross(normalize(new_tbc), normalize(prev_tbc));
        const float xp_len = length(xp);
        if (xp_len > 0.0f)
        {
            rotate_angle_ = std::asin(std::min(xp_len, 1.0f));
            rotate_axis_ = xp / xp_len;
            rotate(static_cast<double>(rotate_angle_), rotate_axis_);
        }
        else
        {
            rotate_angle_ = 0.0f;
        }
    }
    else if (event.mask_ & pan_button_mask)
    {
        update_mode_ = PAN;
        event.handled_ = true;

        pan_ = new_ndc - prev_ndc;
        pan(pan_);
    }
    else if (event.mask_ & zoom_button_mask)
    {
        update_mode_ = ZOOM;
        event.handled_ = true;

        const float dy = new_ndc.y - prev_ndc.y;
        if (dy != 0.0f)
        {
            zoom_previous_ratio_ = zoom_scale * 2.0f * dy;
            zoom(static_cast<double>(zoom_previous_ratio_));
        }
    }

    thrown_ = false;

    previous_pointer_event_ = ref_ptr<PointerEvent>(&event);
}

void Trackball::apply(ScrollWheelEvent& event)
{
    // 仅在"上一次指针事件落在渲染区内"时才响应滚轮（对齐 VSG；避免鼠标在窗口外
    // 或标题栏上滚动时相机乱动）。
    if (event.handled_ || !last_pointer_within_render_area_) return;

    event.handled_ = true;

    zoom(static_cast<double>(event.delta_.y) * 0.1);
}

void Trackball::apply(KeyPressEvent& event)
{
    // 先喂键盘状态机（它自己会标 handled 以区分"已被消费的键"）。
    if (keyboard_) event.accept(*keyboard_);

    if (!has_keyboard_focus_ || event.handled_) return;

    auto itr = key_viewpoint_map_.find(event.key_base_);
    if (itr != key_viewpoint_map_.end())
    {
        previous_time_ = event.time_;
        set_viewpoint(itr->second.look_at, itr->second.duration);
        event.handled_ = true;
    }
}

void Trackball::apply(KeyReleaseEvent& event)
{
    if (keyboard_) event.accept(*keyboard_);
}

void Trackball::apply(FocusInEvent& event)
{
    if (keyboard_) event.accept(*keyboard_);
}

void Trackball::apply(FocusOutEvent& event)
{
    if (keyboard_) event.accept(*keyboard_);

    // +1 安全项（VSG 无）：失焦即视为拖拽结束 —— 否则 Alt-Tab 换窗后松手、再切回来
    // 会保持 has_pointer_focus_，鼠标一动相机就乱转。
    has_pointer_focus_ = false;
}

void Trackball::apply(FrameEvent& event)
{
    if (!look_at_)
    {
        previous_time_ = event.time_;
        return;
    }

    const double frame_delta = std::chrono::duration<double, std::chrono::seconds::period>(event.time_ - previous_time_).count();
    const double dt = std::clamp(frame_delta, 0.0, k_max_frame_delta);

    // --- ① 键盘漫游（对齐 VSG：按住时长 → 速度 → 本帧位移/转角）----------------
    if (has_keyboard_focus_ && keyboard_)
    {
        double speed = 0.0;
        vec3 move(0.0f, 0.0f, 0.0f);
        if ((speed = times_to_speed(keyboard_->times(move_left_key))) != 0.0) move.x -= static_cast<float>(speed);
        if ((speed = times_to_speed(keyboard_->times(move_right_key))) != 0.0) move.x += static_cast<float>(speed);
        if ((speed = times_to_speed(keyboard_->times(move_up_key))) != 0.0) move.y += static_cast<float>(speed);
        if ((speed = times_to_speed(keyboard_->times(move_down_key))) != 0.0) move.y -= static_cast<float>(speed);
        if ((speed = times_to_speed(keyboard_->times(move_forward_key))) != 0.0) move.z += static_cast<float>(speed);
        if ((speed = times_to_speed(keyboard_->times(move_backward_key))) != 0.0) move.z -= static_cast<float>(speed);

        vec3 rot(0.0f, 0.0f, 0.0f);
        if ((speed = times_to_speed(keyboard_->times(turn_left_key))) != 0.0) rot.x += static_cast<float>(speed);
        if ((speed = times_to_speed(keyboard_->times(turn_right_key))) != 0.0) rot.x -= static_cast<float>(speed);
        if ((speed = times_to_speed(keyboard_->times(pitch_up_key))) != 0.0) rot.y += static_cast<float>(speed);
        if ((speed = times_to_speed(keyboard_->times(pitch_down_key))) != 0.0) rot.y -= static_cast<float>(speed);
        if ((speed = times_to_speed(keyboard_->times(roll_left_key))) != 0.0) rot.z -= static_cast<float>(speed);
        if ((speed = times_to_speed(keyboard_->times(roll_right_key))) != 0.0) rot.z += static_cast<float>(speed);

        if (nonzero(move) || nonzero(rot))
        {
            const double scale_translation = dt * 0.2 * static_cast<double>(length(look_at_->center - look_at_->eye));
            const double scale_rotation = dt * 0.5;

            const vec3 up_vector = look_at_->up;
            const vec3 look_vector = normalize(look_at_->center - look_at_->eye);
            const vec3 side_vector = normalize(cross(look_vector, up_vector));

            const vec3 delta = side_vector * static_cast<float>(scale_translation * static_cast<double>(move.x)) +
                               up_vector * static_cast<float>(scale_translation * static_cast<double>(move.y)) +
                               look_vector * static_cast<float>(scale_translation * static_cast<double>(move.z));

            // 平移与三个轴向旋转合成一个矩阵（对齐 VSG）：一次作用到 eye/center/up，
            // 避免"先转再移"的顺序误差。
            const mat4 matrix = translate(look_at_->eye + delta) *
                                asg::rotate(static_cast<float>(rot.x * scale_rotation), up_vector) *
                                asg::rotate(static_cast<float>(rot.y * scale_rotation), side_vector) *
                                asg::rotate(static_cast<float>(rot.z * scale_rotation), look_vector) *
                                translate(-look_at_->eye);

            look_at_->up = normalize(matrix * (look_at_->eye + look_at_->up) - matrix * look_at_->eye);
            look_at_->center = matrix * look_at_->center;
            look_at_->eye = matrix * look_at_->eye;

            thrown_ = false;
        }
    }

    // --- ② 视点缓动（对齐 VSG：smoothstep 插值 eye/center 线性 + up 走最短弧）-----
    if (end_look_at_)
    {
        const double elapsed = std::chrono::duration<double, std::chrono::seconds::period>(event.time_ - start_time_).count();
        if (elapsed < animation_duration_)
        {
            const float r = smoothstep(0.0f, 1.0f, static_cast<float>(elapsed / animation_duration_));

            look_at_->eye = mix(start_look_at_->eye, end_look_at_->eye, r);
            look_at_->center = mix(start_look_at_->center, end_look_at_->center, r);

            // up 不做线性插值：两朝向之间的最短弧旋转（否则中间帧可能经过长度趋零的
            // 退化 up，画面会抽动）。对齐 VSG 非椭球分支。
            const float up_dot = dot(start_look_at_->up, end_look_at_->up) /
                                 (length(start_look_at_->up) * length(end_look_at_->up));
            const float angle = std::acos(std::clamp(up_dot, -1.0f, 1.0f));
            if (angle > 1.0e-6f)
            {
                const mat4 rotation = asg::rotate(angle * r, normalize(cross(start_look_at_->up, end_look_at_->up)));
                look_at_->up = rotation * start_look_at_->up;
            }
            else
            {
                look_at_->up = end_look_at_->up;
            }
        }
        else
        {
            look_at_->eye = end_look_at_->eye;
            look_at_->center = end_look_at_->center;
            look_at_->up = end_look_at_->up;

            end_look_at_ = nullptr;
            animation_duration_ = 0.0;
        }
    }
    // --- ③ 惯性 throw（对齐 VSG：按"本帧 dt / 上次事件间隔"的比例复现速率）-------
    else if (thrown_)
    {
        const double scale = previous_delta_ > 0.0 ? dt / static_cast<double>(previous_delta_) : 0.0;
        switch (update_mode_)
        {
            case ROTATE: rotate(static_cast<double>(rotate_angle_) * scale, rotate_axis_); break;
            case PAN: pan(vec2(pan_.x * static_cast<float>(scale), pan_.y * static_cast<float>(scale))); break;
            case ZOOM: zoom(static_cast<double>(zoom_previous_ratio_) * scale); break;
            default: break;
        }
    }

    previous_time_ = event.time_;
}

void Trackball::apply_options(const Settings& settings)
{
    // 逐键合并由 `Settings::find` 负责；链上没有该段 ⇒ 空 ⇒ **原样不动**（零扰动）。
    const auto block = settings.find<TrackballSettings>();
    if (!block)
    {
        return;
    }

    rotate_button_mask = block->rotate_button_mask;
    pan_button_mask = block->pan_button_mask;
    zoom_button_mask = block->zoom_button_mask;
    zoom_scale = block->zoom_scale;
    supports_throw = block->supports_throw;
    zoom_min_distance_ratio = block->zoom_min_distance_ratio;
}

void Trackball::capture_options(Settings& settings) const
{
    TrackballSettings block;
    block.rotate_button_mask = rotate_button_mask;
    block.pan_button_mask = pan_button_mask;
    block.zoom_button_mask = zoom_button_mask;
    block.zoom_scale = zoom_scale;
    block.supports_throw = supports_throw;
    block.zoom_min_distance_ratio = zoom_min_distance_ratio;

    // 写进 `settings` 的**当前层**（回读生效值 = 机制的输出端）。
    settings.set(block);
}

} // namespace asg
