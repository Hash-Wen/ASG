// M5 验收示例：三行核心逻辑出窗渲染。构建两个彩色三角形（位置不同 + 颜色不同），
// 经 Viewer 打通「开窗 → 场景图 → Camera/MVP → 渲染」的端到端链路。
// B3 相机交互：注册 CloseHandler（Esc 退出）+ Trackball（鼠标/键盘相机交互）。
// 点击关闭按钮或按 Esc 退出。
//
// 渲染后端可选（对齐 DG 官方 -m 参数约定，与 gl_minimal 一致）：
//   viewer                  # 默认 OpenGL
//   viewer -m d3d11
//   viewer -m d3d12
//   viewer -m gl
//   viewer -m vk
//
// MSAA（v6 V6.4，默认关闭）：
//   viewer -m d3d12 --msaa 4  # 4× 多采样（窗口路径：引擎自建多采样靶 + resolve 回后备缓冲）
//   ⚠️ 只支持 1 / 4 两档；后端不支持时引擎**回落并告警**，实际生效值打印在启动日志里
//      （`[render_engine] window msaa targets initialized ... (msaa 4x)`）。

#include <asg/app/camera.h>
#include <asg/app/close_handler.h>
#include <asg/app/trackball.h>
#include <asg/app/viewer.h>
#include <asg/backend/render_engine.h>
#include <asg/core/array.h>
#include <asg/maths/vec3.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/state/render_settings.h>

#include <cstdlib>
#include <cstring>

namespace
{

// 解析命令行后端参数（对齐官方 -m d3d11/d3d12/gl/vk）。默认 OpenGL。
asg::RenderEngine::Backend parse_backend(int argc, char* argv[])
{
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::strcmp(argv[i], "-m") == 0 || std::strcmp(argv[i], "--mode") == 0)
        {
            const char* mode = argv[i + 1];
            if (std::strcmp(mode, "d3d11") == 0)
            {
                return asg::RenderEngine::Backend::D3D11;
            }
            if (std::strcmp(mode, "d3d12") == 0)
            {
                return asg::RenderEngine::Backend::D3D12;
            }
            if (std::strcmp(mode, "vk") == 0 || std::strcmp(mode, "vulkan") == 0)
            {
                return asg::RenderEngine::Backend::Vulkan;
            }
            // "gl" 及其他一律回退 OpenGL
            return asg::RenderEngine::Backend::OpenGL;
        }
    }
    return asg::RenderEngine::Backend::OpenGL;
}

// 解析 `--msaa N`（对齐 `scene_diff --msaa`；默认 1 = 关闭）。非数字/缺值按默认处理。
uint32_t parse_msaa(int argc, char* argv[])
{
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::strcmp(argv[i], "--msaa") == 0)
        {
            const int value = std::atoi(argv[i + 1]);
            return value > 1 ? static_cast<uint32_t>(value) : 1u;
        }
    }
    return 1u;
}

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

} // namespace

int main(int argc, char* argv[])
{
    // 相机：反深度透视 + 观察原点（fov 60°，aspect 16:9 与默认窗口 1280x720 匹配）。
    // ⚠️ 这里的 aspect 只是**初始值**：窗口缩放后由 `Window` 调 `Camera::set_aspect_ratio` 自动跟随（2026-10-08）。
    auto camera = asg::Camera::create();
    camera->set_perspective(3.14159265f / 3.0f, 16.0f / 9.0f, 0.1f, 100.0f);
    camera->set_look_at(asg::vec3{0.0f, 0.0f, 2.0f}, asg::vec3{0.0f, 0.0f, 0.0f}, asg::vec3{0.0f, 1.0f, 0.0f});

    // 三行核心逻辑：创建 Viewer → 绑定视图 → 运行。渲染后端由命令行 -m 指定（默认 OpenGL）。
    auto viewer = asg::Viewer::create();
    viewer->window_traits().backend = parse_backend(argc, argv);
    // v6 V6.4 / V6.16（X6）：MSAA 走配置链的 `"render"` 段（`WindowTraits::render_settings`
    // 持 `ref_ptr<Settings>`）。链默认空 ⇒ 引擎回 `RenderSettings` 的成员默认值（1× = 零扰动）
    // ⇒ 只在显式要更高档位时才建链。
    if (const uint32_t msaa = parse_msaa(argc, argv); msaa > 1)
    {
        auto render_settings = asg::Settings::create();
        render_settings->set(asg::RenderSettings{.sample_count = msaa});
        viewer->window_traits().render_settings = render_settings;
    }
    viewer->set_view(camera, build_scene());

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
