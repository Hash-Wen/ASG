#include <asg/app/quickstart.h>

#include <asg/app/camera.h>
#include <asg/core/ref_ptr.h>
#include <asg/io/logger.h>
#include <asg/state/light.h>

#include <utility>

namespace asg
{

int show(ref_ptr<Node> scene, const QuickstartOptions& options)
{
    if (scene == nullptr)
    {
        error("[quickstart] 场景为空 ⇒ 不启动窗口（多半是构造失败，先查上一条 err）");
        return 1;
    }

    auto camera = Camera::create();
    // 用户给的是**角度**，这里转弧度（`set_perspective` 收弧度）。
    constexpr float k_deg_to_rad = 3.14159265358979323846f / 180.0f;
    camera->set_perspective(options.fov_degrees * k_deg_to_rad, options.aspect_ratio, options.near_z,
                            options.far_z);
    camera->set_look_at(options.eye, options.center, options.up);

    auto view = View::create(camera, std::move(scene));

    if (options.add_default_lights)
    {
        // 与 `viewer`/`model_viewer` 的既有默认一致：环境 0.25（压住暗部、又让平行光是主光）
        // + 一盏斜射有向光 1.1（方向取"左上前方"，这样立方体的三面亮度可区分）。
        auto ambient = AmbientLight::create();
        ambient->color = vec3{1.0f, 1.0f, 1.0f};
        ambient->intensity = 0.25f;
        view->add_light(ambient);

        auto sun = DirectionalLight::create();
        sun->color = vec3{1.0f, 0.98f, 0.92f};
        sun->intensity = 1.1f;
        sun->direction = normalize(vec3{-0.4f, -1.0f, 0.3f});
        view->add_light(sun);
    }

    auto viewer = Viewer::create();
    viewer->window_traits().backend = options.backend;
    viewer->set_view(view);

    // 注入上层注册的读插件（如 OSGB ReaderWriter）到分页调度器，
    // 使 PagedLOD 瓦片能按扩展名分发到对应插件。
    for (const auto& reader_writer : options.reader_writers)
    {
        viewer->database_pager().options()->add(reader_writer);
    }

    // 这两个处理器是"**窗口基本可用**"的前提：少了 Esc 关不掉、少了 Trackball 转不动。
    // quickstart 的意义就是它们默认就在，而不是让每个新用户各踩一次。
    if (options.add_close_handler)
    {
        viewer->add_event_handler(CloseHandler::create());
    }
    if (options.add_trackball)
    {
        viewer->add_event_handler(Trackball::create(camera));
    }

    // 每帧动画推进（默认开；对拍 / 截图时关）。
    viewer->set_play_animations(options.play_animations);

    // 每帧回调（运行时诊断统计等）：上层给就给，没给就不装。
    if (options.per_frame)
    {
        viewer->set_frame_callback(options.per_frame);
    }

    viewer->run();
    return 0;
}

} // namespace asg
