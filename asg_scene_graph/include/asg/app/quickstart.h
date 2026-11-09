#pragma once


// ---------------------------------------------------------------------------
// Quickstart（v7 `V7.11`）—— **降低"第一屏"门槛**的最小一层。
//
// 为什么需要它（实测证据，2026-10-27）：在此之前"显示一个盒子"要写 **111 行**
// （`asg_examples/checker_texture/main.cpp`），其中与内容无关的样板约 25 行 + 必须知道的隐藏前提：
//   · `Viewer::create()` + `set_view(camera, scene)` + `window_traits().backend`；
//   · **必须手动装** `CloseHandler`（否则 Esc 关不掉窗口）与 `Trackball`（否则鼠标转不动相机）；
//   · 相机要手写 `aspect = 16/9`（只有窗口保持默认尺寸时才正确）；
//   · 场景**没有默认灯光**的约定不清晰（不加灯是黑的，但示例里看不到"为什么"）；
//   · 贴图要手填 `properties.format = 37`（Vulkan 枚举值），后端概念泄漏进用户代码。
//
// 本层只做"**把上面前提全部变成默认**"这一件事，不引入新能力：
//   asg::show(scene);   // ← 相机/灯光/Esc/轨道/后端，全都有默认值
//
// ⚠️ 它**不是**新的渲染抽象：仍返回 `Viewer`/`View` 的既有语义，任何一步都能用
// `QuickstartOptions` 关掉，退回读者自己组装（见下）。
// ---------------------------------------------------------------------------

#include <asg/app/close_handler.h>
#include <asg/app/trackball.h>
#include <asg/app/view.h>
#include <asg/app/viewer.h>
#include <asg/backend/render_engine.h>
#include <asg/io/reader_writer.h>
#include <asg/maths/vec3.h>
#include <asg/export.h>
#include <asg/nodes/node.h>

#include <cstdint>
#include <functional>
#include <vector>

namespace asg
{

class Viewer;

struct QuickstartOptions
{
    // 渲染后端。默认 **Vulkan**（本工程跨端对拍的基准端）；能用 `-m gl` 等切回。
    RenderEngine::Backend backend = RenderEngine::Backend::Vulkan;

    // 相机：看向 `center`，`eye` 与 `center` 的中点决定距离。两者都用**世界坐标**。
    vec3 eye{1.6f, 1.2f, 2.6f};
    vec3 center{0.0f, 0.5f, 0.0f};
    vec3 up{0.0f, 1.0f, 0.0f};

    // 透视参数。`fov_degrees` 用**角度**（人手输入友好）；内部转弧度。
    // `aspect_ratio` 只是初始值：窗口缩放后由 `Camera::set_aspect_ratio` 自动跟随。
    float fov_degrees = 60.0f;
    float aspect_ratio = 16.0f / 9.0f;
    float near_z = 0.1f;
    float far_z = 100.0f;

    // 默认灯光（环境 0.25 + 一盏斜射有向光 1.1）。
    // 关掉 ⇒ 场景只有背景色（**给"自带灯光"的场景用**，避免双重照明）。
    bool add_default_lights = true;

    // 默认事件处理器：Esc 关闭 / 鼠标轨道。关掉 ⇒ 窗口**关不掉**（自己接处理器时用）。
    bool add_close_handler = true;
    bool add_trackball = true;

    // 追加的读插件（如 OSGB ReaderWriter）：show 会注入到 Viewer 的 DatabasePager 的
    // IoOptions，使分页瓦片能按扩展名分发到对应插件（库本体不依赖桥，由上层注册）。
    std::vector<ref_ptr<ReaderWriter>> reader_writers;

    // 是否每帧推进动画（写 `MatrixTransform::matrix`）。默认 **true**：
    // 带 `AnimationGroup` 的模型（glTF）打开就播；无动画的场景（OSGB 等）零影响。
    // 对拍 / 截图时置 false（动画必须固定时间点才可复现）。
    bool play_animations = true;

    // 每帧回调（可为空）：`show()` 会把它接到 `Viewer::set_frame_callback`。
    // 用途：运行时诊断统计（PagedLOD 已加载/待加载、in_flight、fps…）。
    // 见 `Viewer::set_frame_callback` 的约束（回调里不要改场景图）。
    std::function<void(Viewer&, std::uint64_t)> per_frame;
};

// 一行跑起来：建相机 → 挂灯光 → 开窗口 → 跑主循环，直到窗口关闭。
// 返回进程退出码（0 = 正常退出；1 = 场景为空）。
//
// 等价手写（想接更细的控制时照抄这段即可退回底层）：
//     auto camera = Camera::create();
//     camera->set_perspective(radians(60), 16.0f / 9.0f, 0.1f, 100.0f);
//     camera->set_look_at(eye, center, vec3{0, 1, 0});
//     auto view = View::create(camera, scene);
//     view->add_light(ambient); view->add_light(sun);
//     auto viewer = Viewer::create();
//     viewer->window_traits().backend = backend;
//     viewer->set_view(view);
//     viewer->add_event_handler(CloseHandler::create());
//     viewer->add_event_handler(Trackball::create(camera));
//     viewer->run();
// ⚠️ `ASG_API` 必需：跨 DLL 导出的自由函数（使用方在另一个 exe 里调用），漏掉会 `LNK2019`（实测）。
ASG_API int show(ref_ptr<Node> scene, const QuickstartOptions& options = {});

} // namespace asg
