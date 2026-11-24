// M5 验收示例：三行核心逻辑出窗渲染。构建两个彩色三角形（位置不同 + 颜色不同），
// 经 Viewer 打通「开窗 → 场景图 → Camera/MVP → 渲染」的端到端链路。
// B3 相机交互：注册 CloseHandler（Esc 退出）+ Trackball（鼠标/键盘相机交互）。
// 点击关闭按钮或按 Esc 退出。
//
// 渲染后端可选（对齐 DG 官方 -m 参数约定，与 gl_minimal 一致）：
//   viewer                  # 默认 OpenGL
//   viewer -m d3d12
//   viewer -m gl
//   viewer -m vk
//   viewer -m webgpu       # v8：DG 的 WebGPU 后端（Windows 上 Dawn→D3D12）
//
// MSAA（v6 V6.4，默认关闭）：
//   viewer -m d3d12 --msaa 4  # 4× 多采样（窗口路径：引擎自建多采样靶 + resolve 回后备缓冲）
//   ⚠️ 只支持 1 / 4 两档；后端不支持时引擎**回落并告警**，实际生效值打印在启动日志里
//      （`[render_engine] window msaa targets initialized ... (msaa 4x)`）。

#include <asg/app/camera.h>
#include <asg/app/close_handler.h>
#include <asg/app/trackball.h>
#include <asg/app/view.h>
#include <asg/app/viewer.h>
#include <asg/backend/render_engine.h>
#include <asg/config/argv_utf8.h> // v8：中文路径（argv 编码转换）
#include <asg/config/command_line.h>
#include <asg/core/array.h>
#include <asg/maths/vec3.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/geometry_builder.h>
#include <asg/nodes/group.h>
#include <asg/nodes/matrix_transform.h>
#include <asg/state/light.h>
#include <asg/state/material.h>
#include <asg/state/render_settings.h>

#include <cstdint>
#include <string>

namespace
{

// 命令行解析（`-m` / `--msaa`）已收口到库内 `config::CommandLine`（v6 `V6.16` `C3` 余项）：
// 本示例不再自带 `parse_backend` / `parse_msaa`，读法见 `main` 开头。

// 构建场景：两个彩色三角形（C1 分离数组：位置/颜色各一个 vec3 数组），位置与
// 颜色各不相同，验证「多 Geometry 各归其位」。
asg::ref_ptr<asg::Node> build_scene()
{
    auto left_vertex = asg::Vec3Array::create({
        asg::vec3{-0.6f, -0.4f, 0.0f},
        asg::vec3{-0.2f, -0.4f, 0.0f},
        asg::vec3{-0.4f, 0.4f, 0.0f},
    });
    auto left_color = asg::Vec3Array::create({
        asg::vec3{1.0f, 0.0f, 0.0f},
        asg::vec3{0.0f, 1.0f, 0.0f},
        asg::vec3{0.0f, 0.0f, 1.0f},
    });

    auto right_vertex = asg::Vec3Array::create({
        asg::vec3{0.2f, -0.4f, 0.0f},
        asg::vec3{0.6f, -0.4f, 0.0f},
        asg::vec3{0.4f, 0.4f, 0.0f},
    });
    auto right_color = asg::Vec3Array::create({
        asg::vec3{1.0f, 1.0f, 0.0f},
        asg::vec3{0.0f, 1.0f, 1.0f},
        asg::vec3{1.0f, 0.0f, 1.0f},
    });

    auto root = asg::Group::create();
    auto left_geom = asg::Geometry::create();
    left_geom->vertex_array = left_vertex;
    left_geom->color_array = left_color;
    root->add_child(left_geom);

    auto right_geom = asg::Geometry::create();
    right_geom->vertex_array = right_vertex;
    right_geom->color_array = right_color;
    root->add_child(right_geom);
    return root;
}

// ---------------------------------------------------------------------------
// 阴影演示场景（v7）：一块**地板** + 一个**立方体** + 一盏**斜射有向光**
// ---------------------------------------------------------------------------
// 为什么要单独一个交互场景：阴影最需要"转着看" —— 用轨道相机绕着走一圈，
// 影子位置/方向/软硬对不对**立刻可辨**；离屏固定机位 PNG 只能看一个角度，
// 容易把"投影偏了"误判成"看着还行"。
//
// 几何刻意取最简单的两种（平面 + 立方体）：影子是**清晰的方块**，
// 形状可预测 ⇒ 任何偏移/缩放/方向错误都肉眼可见。
asg::ref_ptr<asg::Node> build_shadow_scene()
{
    auto root = asg::Group::create();

    // 地板：8×8 四边形，法线 +Y（朝上受光）。双面 ⇒ 相机转到下方也看得见。
    auto floor_vertices = asg::Vec3Array::create({asg::vec3{-4.0f, 0.0f, -4.0f},
                                                  asg::vec3{4.0f, 0.0f, -4.0f},
                                                  asg::vec3{4.0f, 0.0f, 4.0f},
                                                  asg::vec3{-4.0f, 0.0f, 4.0f}});
    auto floor_normals = asg::Vec3Array::create(4u);
    for (auto& normal : *floor_normals)
    {
        normal = asg::vec3{0.0f, 1.0f, 0.0f};
    }
    auto floor_uv = asg::Vec2Array::create({asg::vec2{0.0f, 0.0f}, asg::vec2{1.0f, 0.0f},
                                            asg::vec2{1.0f, 1.0f}, asg::vec2{0.0f, 1.0f}});
    // 绕序取反序 ⇒ 几何法线朝 +Y（与上面折入的着色法线一致）
    auto floor_indices = asg::UShortArray::create({0u, 2u, 1u, 0u, 3u, 2u});

    auto floor = asg::Geometry::create();
    floor->vertex_array = floor_vertices;
    floor->normal_array = floor_normals;
    floor->tex_coord_array = floor_uv;
    floor->indices = floor_indices;
    auto floor_material = asg::Material::create();
    floor_material->base_color_factor = asg::vec4{0.82f, 0.82f, 0.82f, 1.0f};
    floor_material->metallic_factor = 0.0f; // 电介质：漫反射为主，影子对比清楚
    floor_material->double_sided = true;
    floor->material = floor_material;
    root->add_child(floor);

    // 立方体：抬到 y = 1.0 ⇒ 影子落在地板上、离本体有一段距离（光斜射）
    auto box = asg::create_box();
    auto box_material = asg::Material::create();
    box_material->base_color_factor = asg::vec4{0.90f, 0.45f, 0.30f, 1.0f};
    box_material->metallic_factor = 0.0f;
    box->material = box_material;
    auto box_transform =
        asg::MatrixTransform::create(asg::translate(asg::vec3{0.0f, 0.5f, 0.0f}) *
                                     asg::scale(asg::vec3{1.0f, 1.0f, 1.0f}));
    box_transform->add_child(box);
    root->add_child(box_transform);

    return root;
}

} // namespace

int main(int argc, char* argv[])
{
    // Windows 上 `argv` 是系统 ANSI（中文即 GBK）⇒ 中文路径会在此处损坏；
    // 转 UTF-8 后再交给 `CommandLine` / `Path`（见 argv_utf8.h 的说明）。
    asg::config::ArgvUtf8 utf8_args(argc, argv);
    argc = utf8_args.argc();
    argv = utf8_args.argv();
    // 命令行（消费式；v6 `V6.16` `C3` 余项）：**先读完所有选项**，最后才取位置参数
    // （`positionals()` 的语义，见 `asg/config/command_line.h` 文件头）。
    asg::CommandLine command_line(&argc, argv);
    // `-m d3d12|gl|vk|webgpu`（默认 OpenGL = 本示例的既有口径）。
    const auto backend = asg::backend_from_name(command_line.value("gl", {"-m", "--mode"}),
                                                asg::RenderEngine::Backend::OpenGL);
    const std::int64_t msaa_value = command_line.value(1, {"--msaa"});
    const uint32_t msaa = msaa_value > 1 ? static_cast<uint32_t>(msaa_value) : 1u;
    // `--scene shadow`：立方体 + 地板 + 斜射光的**实时阴影**演示（可鼠标轨道旋转）。
    const std::string scene_name = command_line.value("triangles", {"--scene"});
    const bool shadow_demo = (scene_name == "shadow");
    // 阴影档位：阴影场景**默认就开**（2048），其它场景默认关闭（0 = 零扰动）。
    const std::int64_t shadow_value =
        command_line.value(shadow_demo ? 2048 : 0, {"--shadow-map"});

    // 相机：反深度透视 + 观察原点（fov 60°，aspect 16:9 与默认窗口 1280x720 匹配）。
    // ⚠️ 这里的 aspect 只是**初始值**：窗口缩放后由 `Window` 调 `Camera::set_aspect_ratio` 自动跟随（2026-10-08）。
    auto camera = asg::Camera::create();
    camera->set_perspective(3.14159265f / 3.0f, 16.0f / 9.0f, 0.1f, 100.0f);
    if (shadow_demo)
    {
        // 斜上方看：影子和立方体**同时**入画，便于判断投影方向与长度。
        camera->set_look_at(asg::vec3{3.2f, 2.6f, 4.2f}, asg::vec3{0.0f, 0.7f, 0.0f},
                            asg::vec3{0.0f, 1.0f, 0.0f});
    }
    else
    {
        camera->set_look_at(asg::vec3{0.0f, 0.0f, 2.0f}, asg::vec3{0.0f, 0.0f, 0.0f},
                            asg::vec3{0.0f, 1.0f, 0.0f});
    }

    // 三行核心逻辑：创建 Viewer → 绑定视图 → 运行。渲染后端由命令行 -m 指定（默认 OpenGL）。
    auto viewer = asg::Viewer::create();
    viewer->window_traits().backend = backend;
    // v6 V6.4 / V6.16（X6）：MSAA 走配置链的 `"render"` 段（`WindowTraits::render_settings`
    // 持 `ref_ptr<Settings>`）。链默认空 ⇒ 引擎回 `RenderSettings` 的成员默认值（1× = 零扰动）
    // ⇒ 只在显式要更高档位时才建链。
    if (msaa > 1 || shadow_value > 0)
    {
        auto render_settings = asg::Settings::create();
        // ⚠️ 指定初始化器必须按**成员声明顺序**（`sample_count` < `shadow_map_size` < `gpu_cull`）。
        render_settings->set(asg::RenderSettings{.sample_count = msaa,
                                                 .shadow_map_size = static_cast<uint32_t>(
                                                     shadow_value > 0 ? shadow_value : 0),
                                                 .gpu_cull = false});
        viewer->window_traits().render_settings = render_settings;
    }

    if (shadow_demo)
    {
        // 用 `View` 版入口：需要挂灯（灯是场景图节点，`add_light` 只是把它挂成 View 的子节点）。
        auto view = asg::View::create(camera, build_shadow_scene());

        // 环境光压到 0.15：影子区域只剩环境照明 ⇒ 影子**可见但不过黑**（纯黑会让贴图细节全丢）。
        auto ambient = asg::AmbientLight::create();
        ambient->color = asg::vec3{1.0f, 1.0f, 1.0f};
        ambient->intensity = 0.15f;
        view->add_light(ambient);

        auto sun = asg::DirectionalLight::create();
        sun->color = asg::vec3{1.0f, 0.97f, 0.92f};
        sun->intensity = 1.2f;
        sun->direction = asg::normalize(asg::vec3{0.45f, -1.0f, 0.35f});
        sun->cast_shadow = true; // v7 阴影：只有有向光会被消费
        view->add_light(sun);

        viewer->set_view(view);
    }
    else
    {
        viewer->set_view(camera, build_scene());
    }

    // B3：注册事件处理器——CloseHandler 接管 Esc 关闭，Trackball 接管相机交互。
    // 控制（2026-10-08 按 VSG 对齐，见 CHANGELOG C37 / decisions.md D58、D59）：
    //   鼠标：左键拖拽旋转 / 中键拖拽平移 / 右键拖拽缩放 / 滚轮缩放（指针需在窗内）；
    //   键盘：a d 左右转、w s 俯仰、q e 滚转、o i 前后、←→↑↓ 平移（**需先在窗内单击一次**）；
    //   空格：缓动回启动视角（其他视点键可用 add_key_viewpoint 注册）。
    viewer->add_event_handler(asg::CloseHandler::create());
    viewer->add_event_handler(asg::Trackball::create(camera));

    viewer->run();

    return 0;
}
