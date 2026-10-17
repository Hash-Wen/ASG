// 被测头文件：include/asg/app/trackball.h（配套 ui/frame_event.h、ui/keyboard.h）
//
// 覆盖用例（当前）：
//   1. **三键语义**：左=旋转 / 中=平移 / 右=拖拽缩放 —— 把 2026-10-08 修掉的
//      「ButtonMask 映射错位（中键无响应、右键误当平移）」**断言化**；
//   2. **事件消费与渲染区判定**（roadmap_v2 §4.4 旧债⑥⑤）；
//   3. **ndc/tbc 归一化与 aspect 校正** —— 旧版用帧缓冲尺寸、且缺 aspect ⇒
//      灵敏度随窗口比例 / 系统 DPI 漂（断言化）；
//   4. **空格视点 = 构造时的启动视角 + smoothstep 缓动收敛** —— 旧版 home 默认原点、
//      示例从不注册 ⇒ 按空格相机瞬移到原点（钻进居中模型）；
//   5. **Keyboard 状态语义 + 按住键经 FrameEvent 前移**（旧债②：不再依赖 GLFW
//      auto-repeat 的 ~500ms 起手延迟）；
//   6. **缩放下限护栏**（`V6.12` ③ / `C97`）：默认钳在参考距离的 1%（eye 不穿过 center、
//      方向不翻），设 `0` = 严格 VSG 行为；参考距离随 `set_viewpoint` 刷新。
//
// 纯 CPU 用例：渲染区来源用**相机 viewport**（width/height > 0 优先）⇒ 不建窗口、
// 不需 GPU，进非 GPU 门禁（`asg_app` 组）。

#include <asg/app/camera.h>
#include <asg/app/trackball.h>
#include <asg/app/view_matrix.h>
#include <asg/core/ref_ptr.h>
#include <asg/maths/vec3.h>
#include <asg/ui/frame_event.h>
#include <asg/ui/key_event.h>
#include <asg/ui/keyboard.h>
#include <asg/ui/pointer_event.h>
#include <asg/ui/scroll_wheel_event.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <thread>

namespace
{

constexpr int k_width = 800;
constexpr int k_height = 600;

constexpr asg::ButtonMask k_left = asg::BUTTON_MASK_1;   // VSG/X11 惯例：1 = 左键
constexpr asg::ButtonMask k_middle = asg::BUTTON_MASK_2; // 2 = 中键
constexpr asg::ButtonMask k_right = asg::BUTTON_MASK_3;  // 3 = 右键

// 测试台：相机 + 启动视角（eye=(0,0,10) 看向原点，距离 10）+ 显式 viewport 800×600。
// viewport 让渲染区不依赖窗口 ⇒ 用例可纯 CPU 跑。
struct Rig
{
    asg::ref_ptr<asg::Camera> camera;
    asg::ref_ptr<asg::LookAt> look_at;
    asg::ref_ptr<asg::Trackball> trackball;

    Rig()
    {
        camera = asg::Camera::create();
        camera->set_perspective(1.0f, static_cast<float>(k_width) / static_cast<float>(k_height), 0.1f, 1000.0f);
        camera->set_look_at(asg::vec3{0.0f, 0.0f, 10.0f}, asg::vec3{0.0f, 0.0f, 0.0f}, asg::vec3{0.0f, 1.0f, 0.0f});
        camera->set_viewport(asg::Camera::Viewport{0, 0, k_width, k_height});

        look_at = camera->view_matrix().cast<asg::LookAt>();
        trackball = asg::Trackball::create(camera);
    }

    float distance() const { return asg::length(look_at->center - look_at->eye); }
};

void press(const asg::ref_ptr<asg::Trackball>& trackball, asg::ButtonMask mask, int x, int y, asg::time_point time)
{
    auto event = asg::ButtonPressEvent::create(nullptr, time, x, y, mask, 1u);
    event->accept(*trackball);
}

void drag(const asg::ref_ptr<asg::Trackball>& trackball, asg::ButtonMask mask, int x, int y, asg::time_point time)
{
    auto event = asg::MoveEvent::create(nullptr, time, x, y, mask);
    event->accept(*trackball);
}

void release(const asg::ref_ptr<asg::Trackball>& trackball, asg::ButtonMask mask, int x, int y, asg::time_point time)
{
    auto event = asg::ButtonReleaseEvent::create(nullptr, time, x, y, mask, 1u);
    event->accept(*trackball);
}

void frame(const asg::ref_ptr<asg::Trackball>& trackball, asg::time_point time, std::uint64_t index = 1)
{
    auto event = asg::FrameEvent::create(time, index);
    event->accept(*trackball);
}

} // namespace

TEST_CASE("app/trackball.h 三键语义：左键旋转 / 中键平移 / 右键拖拽缩放", "[app][trackball][buttons]")
{
    SECTION("左键拖拽 = 旋转：eye 绕 center 转，距离不变")
    {
        Rig rig;
        const float distance_before = rig.distance();
        const asg::vec3 eye_before = rig.look_at->eye;
        const auto t = asg::clock::now();

        press(rig.trackball, k_left, 400, 300, t);
        drag(rig.trackball, k_left, 500, 300, t + std::chrono::milliseconds(16));

        CHECK(rig.look_at->eye.x != Catch::Approx(eye_before.x).margin(1e-4f));
        CHECK(rig.distance() == Catch::Approx(distance_before).epsilon(0.001f));
    }

    SECTION("中键拖拽 = 平移：eye 与 center 同步位移，距离与朝向不变")
    {
        Rig rig;
        const float distance_before = rig.distance();
        const asg::vec3 eye_before = rig.look_at->eye;
        const auto t = asg::clock::now();

        press(rig.trackball, k_middle, 400, 300, t);
        drag(rig.trackball, k_middle, 500, 300, t + std::chrono::milliseconds(16));

        // 拖右 ⇒ 世界位移沿 -side（内容跟着指针走）
        CHECK(rig.look_at->eye.x < eye_before.x);
        CHECK(rig.look_at->eye.y == Catch::Approx(eye_before.y).epsilon(0.001f));
        CHECK(rig.distance() == Catch::Approx(distance_before).epsilon(0.001f));

        // 世界位移 = 0.25 × dist × NDC 增量；NDC 增量 = 100/800×2×aspect(4/3) = 1/3
        CHECK(rig.look_at->eye.x == Catch::Approx(-0.25f * 10.0f * (100.0f / 800.0f * 2.0f * (4.0f / 3.0f))).epsilon(0.01f));
    }

    SECTION("右键拖拽 = 缩放：向下拖拉近（对齐 VSG），且不动 up")
    {
        Rig rig;
        const float distance_before = rig.distance();
        const asg::vec3 up_before = rig.look_at->up;
        const auto t = asg::clock::now();

        press(rig.trackball, k_right, 400, 300, t);
        drag(rig.trackball, k_right, 400, 400, t + std::chrono::milliseconds(16));

        CHECK(rig.distance() < distance_before);
        CHECK(rig.look_at->up.y == Catch::Approx(up_before.y).epsilon(0.001f));
    }

    SECTION("未按任何按钮移动 ⇒ 相机不动（且不消费事件）")
    {
        Rig rig;
        const asg::vec3 eye_before = rig.look_at->eye;
        const auto t = asg::clock::now();

        auto event = asg::MoveEvent::create(nullptr, t, 500, 300, asg::BUTTON_MASK_OFF);
        event->accept(*rig.trackball);

        CHECK_FALSE(event->handled_);
        CHECK(rig.look_at->eye.x == Catch::Approx(eye_before.x));
        CHECK(rig.look_at->eye.y == Catch::Approx(eye_before.y));
        CHECK(rig.look_at->eye.z == Catch::Approx(eye_before.z));
    }
}

TEST_CASE("app/trackball.h 事件消费与渲染区判定", "[app][trackball][handled]")
{
    SECTION("渲染区内按下 ⇒ 消费事件（旧债⑥）")
    {
        Rig rig;
        const auto t = asg::clock::now();
        auto event = asg::ButtonPressEvent::create(nullptr, t, 400, 300, k_left, 1u);
        event->accept(*rig.trackball);
        CHECK(event->handled_);
    }

    SECTION("渲染区外按下 ⇒ 不认焦点、不消费事件（旧债⑤）")
    {
        Rig rig;
        const asg::vec3 eye_before = rig.look_at->eye;
        const auto t = asg::clock::now();

        auto press_event = asg::ButtonPressEvent::create(nullptr, t, 900, 300, k_left, 1u); // x > viewport 宽
        press_event->accept(*rig.trackball);
        CHECK_FALSE(press_event->handled_);

        auto move_event = asg::MoveEvent::create(nullptr, t + std::chrono::milliseconds(16), 950, 300, k_left);
        move_event->accept(*rig.trackball);
        CHECK_FALSE(move_event->handled_);
        CHECK(rig.look_at->eye.x == Catch::Approx(eye_before.x));
    }
}

TEST_CASE("app/trackball.h ndc/tbc 归一化与 aspect 校正", "[app][trackball][ndc]")
{
    Rig rig;
    const auto t = asg::clock::now();

    SECTION("中心 → ndc(0,0)；tbc 落在球顶 z=1")
    {
        auto event = asg::MoveEvent::create(nullptr, t, 400, 300, asg::BUTTON_MASK_OFF);
        const asg::vec2 n = rig.trackball->ndc(*event);
        CHECK(n.x == Catch::Approx(0.0f).margin(1e-5f));
        CHECK(n.y == Catch::Approx(0.0f).margin(1e-5f));

        const asg::vec3 b = rig.trackball->tbc(*event);
        CHECK(b.z == Catch::Approx(1.0f).margin(1e-4f));
    }

    SECTION("右边界 → ndc.x = aspect（4/3）；下边界 → ndc.y = 1")
    {
        auto right = asg::MoveEvent::create(nullptr, t, k_width, 300, asg::BUTTON_MASK_OFF);
        CHECK(rig.trackball->ndc(*right).x == Catch::Approx(4.0f / 3.0f).epsilon(0.001f));

        auto bottom = asg::MoveEvent::create(nullptr, t, 400, k_height, asg::BUTTON_MASK_OFF);
        CHECK(rig.trackball->ndc(*bottom).y == Catch::Approx(1.0f).epsilon(0.001f));
    }

    SECTION("圆外 → tbc 落到平面（z=0），仍是合法旋转输入")
    {
        auto outside = asg::MoveEvent::create(nullptr, t, k_width, 300, asg::BUTTON_MASK_OFF);
        CHECK(rig.trackball->tbc(*outside).z == Catch::Approx(0.0f).margin(1e-6f));
    }

    SECTION("窗口尺寸改变 ⇒ 同样的像素拖动仍给同样的比例（归一化基准正确性的前提）")
    {
        // 换一个 viewport（400×300）后，中心点的 ndc 仍为 0、右边界仍为 aspect。
        rig.camera->set_viewport(asg::Camera::Viewport{0, 0, 400, 300});
        auto center = asg::MoveEvent::create(nullptr, t, 200, 150, asg::BUTTON_MASK_OFF);
        CHECK(rig.trackball->ndc(*center).x == Catch::Approx(0.0f).margin(1e-5f));
        CHECK(rig.trackball->ndc(*center).y == Catch::Approx(0.0f).margin(1e-5f));
    }
}

TEST_CASE("app/trackball.h 空格视点 = 启动视角，且按 smoothstep 缓动收敛", "[app][trackball][viewpoint]")
{
    Rig rig;
    const asg::vec3 home_eye = rig.look_at->eye;

    // 先转开（用左键拖拽，等价于用户手转）。
    const auto t = asg::clock::now();
    press(rig.trackball, k_left, 400, 300, t);
    drag(rig.trackball, k_left, 520, 330, t + std::chrono::milliseconds(16));
    CHECK(rig.look_at->eye.x != Catch::Approx(home_eye.x).margin(1e-3f));

    // 空格：切回构造时注册的启动视角（旧版这里是"跳到原点"）。
    auto key = asg::KeyPressEvent::create(nullptr, t + std::chrono::milliseconds(32), asg::KEY_Space, asg::KEY_Space, asg::MODKEY_OFF, 0);
    key->accept(*rig.trackball);
    CHECK(key->handled_);
    CHECK(rig.trackball->animating());

    // 半途：仍在动画中，且尚未到位。
    frame(rig.trackball, t + std::chrono::milliseconds(532), 1);
    CHECK(rig.trackball->animating());
    CHECK(rig.look_at->eye.x != Catch::Approx(home_eye.x).margin(1e-3f));

    // 超过 1 秒：精确到位并结束动画。
    frame(rig.trackball, t + std::chrono::milliseconds(1500), 2);
    CHECK_FALSE(rig.trackball->animating());
    CHECK(rig.look_at->eye.x == Catch::Approx(home_eye.x).epsilon(1e-4f));
    CHECK(rig.look_at->eye.y == Catch::Approx(home_eye.y).epsilon(1e-4f));
    CHECK(rig.look_at->eye.z == Catch::Approx(home_eye.z).epsilon(1e-4f));
}

TEST_CASE("app/trackball.h 缩放下限护栏（V6.12 ③：默认 1% 参考距离，设 0 = 关）", "[app][trackball][zoom]")
{
    SECTION("连续拉近 ⇒ 停在参考距离的 1%，eye 不穿过 center")
    {
        Rig rig; // 启动距离 10 ⇒ 护栏 = 0.1
        for (int i = 0; i < 200; ++i)
        {
            rig.trackball->zoom(0.5); // 每步折半（模拟拖拽 + 惯性反复拉近）
        }

        CHECK(rig.distance() == Catch::Approx(0.1f).epsilon(0.01f));
        // 方向未翻：eye 仍在 center 的 +Z 一侧（无护栏时它会越过 center 到另一侧，画面翻转）。
        CHECK(rig.look_at->eye.z > rig.look_at->center.z);
    }

    SECTION("ratio > 1（一步冲过 center）也被钳住 ⇒ 距离仍为正、方向不翻")
    {
        Rig rig;
        rig.trackball->zoom(3.0); // 原式：新距离 = 10 × (1-3) = -20（反向 20）⇒ 瞬间翻转

        CHECK(rig.distance() == Catch::Approx(0.1f).epsilon(0.01f));
        CHECK(rig.look_at->eye.z > rig.look_at->center.z);
    }

    SECTION("设 0 = 严格 VSG 行为（可关）：照旧塌到 center")
    {
        Rig rig;
        rig.trackball->zoom_min_distance_ratio = 0.0f;
        for (int i = 0; i < 200; ++i)
        {
            rig.trackball->zoom(0.5);
        }

        CHECK(rig.distance() < 1e-6f); // 远低于护栏值 ⇒ 证明**没有**钳制
    }

    SECTION("参考距离随 set_viewpoint 刷新（换近景视点后下限跟着走，不残留旧尺度）")
    {
        Rig rig;
        rig.trackball->set_viewpoint(
            asg::LookAt::create(asg::vec3{0.0f, 0.0f, 1.0f}, asg::vec3{0.0f, 0.0f, 0.0f}, asg::vec3{0.0f, 1.0f, 0.0f}),
            0.0); // 瞬时切换 ⇒ 参考距离 = 1

        for (int i = 0; i < 200; ++i)
        {
            rig.trackball->zoom(0.5);
        }

        CHECK(rig.distance() == Catch::Approx(0.01f).epsilon(0.02f)); // 1 × 1%
    }
}

TEST_CASE("app/trackball.h Keyboard 状态语义与按住键漫游", "[app][trackball][keyboard]")
{
    SECTION("未按过的键：pressed=false，times={-1,-1}")
    {
        auto keyboard = asg::Keyboard::create();
        CHECK_FALSE(keyboard->pressed(asg::KEY_w));
        CHECK(keyboard->times(asg::KEY_w).first == Catch::Approx(-1.0));
        CHECK(keyboard->times(asg::KEY_w).second == Catch::Approx(-1.0));
    }

    SECTION("按下 ⇒ pressed=true 且 times().second=0；释放 ⇒ pressed=false")
    {
        auto keyboard = asg::Keyboard::create();
        const auto t = asg::clock::now();

        auto key_press = asg::KeyPressEvent::create(nullptr, t, asg::KEY_w, asg::KEY_w, asg::MODKEY_OFF, 0);
        key_press->accept(*keyboard);
        CHECK(keyboard->pressed(asg::KEY_w));
        CHECK(keyboard->times(asg::KEY_w).second == Catch::Approx(0.0));

        auto key_release = asg::KeyReleaseEvent::create(nullptr, t + std::chrono::milliseconds(10), asg::KEY_w, asg::KEY_w, asg::MODKEY_OFF, 0);
        key_release->accept(*keyboard);
        CHECK_FALSE(keyboard->pressed(asg::KEY_w));
    }

    SECTION("失焦 ⇒ 清空按键状态（防 Alt-Tab 后按键卡住）")
    {
        auto keyboard = asg::Keyboard::create();
        const auto t = asg::clock::now();

        auto key_press = asg::KeyPressEvent::create(nullptr, t, asg::KEY_w, asg::KEY_w, asg::MODKEY_OFF, 0);
        key_press->accept(*keyboard);
        CHECK(keyboard->pressed(asg::KEY_w));

        auto focus_out = asg::FocusOutEvent::create(nullptr, t);
        focus_out->accept(*keyboard);
        CHECK_FALSE(keyboard->pressed(asg::KEY_w));
    }

    SECTION("按住前进键 + FrameEvent ⇒ 相机前移（不再依赖 GLFW auto-repeat）")
    {
        Rig rig;
        const auto t = asg::clock::now();

        // 先在渲染区内点一下 ⇒ 取键盘焦点（VSG 语义：键盘漫游需窗口获得焦点）。
        press(rig.trackball, k_left, 400, 300, t);
        release(rig.trackball, k_left, 400, 300, t + std::chrono::milliseconds(16));

        const asg::vec3 eye_before = rig.look_at->eye;
        const float distance_before = rig.distance();

        auto key_press = asg::KeyPressEvent::create(nullptr, asg::clock::now(), asg::KEY_o, asg::KEY_o, asg::MODKEY_OFF, 0);
        key_press->accept(*rig.trackball);

        // Keyboard::times() 用真实时钟计时 ⇒ 睡一小会再推进一帧。
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        frame(rig.trackball, asg::clock::now(), 2);

        // 前移方向 = normalize(center - eye) = -Z ⇒ eye.z 减小；平移不改变距离。
        CHECK(rig.look_at->eye.z < eye_before.z);
        CHECK(rig.look_at->eye.x == Catch::Approx(eye_before.x).epsilon(0.001f));
        CHECK(rig.distance() == Catch::Approx(distance_before).epsilon(0.001f));
    }
}
