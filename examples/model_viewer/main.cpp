// D5 验收示例：加载真实 obj 模型（带 UV + 贴图），Trackball 控制查看。
// 用 pls::read 经 AssimpReaderWriter 读模型（assimp 导入 + stb 解码贴图），
// 场景挂到 Viewer，Trackball/CloseHandler 接管交互。
//
// 用法：
//   model_viewer                          # 默认读 female02/female02.obj（同目录 mtl+贴图）
//   model_viewer -m d3d12 <model.obj>     # 指定后端 + 模型路径
//   model_viewer -q [<model.obj>]         # 四后端对比：D3D11/D3D12/OpenGL/Vulkan
//                                         # 各开一个窗口 2×2 拼排，共享场景与相机，
//                                         # 任一窗口操作视角联动，关闭任一窗口全部退出
//   model_viewer --threads N              # worker 线程数（E.1b，>0 创建 deferred
//                                         # contexts；OpenGL 忽略；--quad 下同值应用各端）
//
// 资源：examples 构建时把 pls_data_bridge/resource/model/obj/female02/ 拷到运行目录。

#include <pls_data_bridge/assimp_reader_writer.h>
#include <pls_data_bridge/read_image.h> // v5 G3：--env 的 HDR 环境图解码（同 scene_diff）

#include <pls/app/camera.h>
#include <pls/app/close_handler.h>
#include <pls/app/trackball.h>
#include <pls/app/view.h>
#include <pls/app/viewer.h>
#include <pls/app/window.h>
#include <pls/backend/render_engine.h>
#include <pls/io/logger.h>
#include <pls/io/options.h>
#include <pls/io/read.h>
#include <pls/core/array.h>
#include <pls/maths/vec3.h>
#include <pls/maths/mat4.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>
#include <pls/nodes/matrix_transform.h>
#include <pls/nodes/node.h>
#include <pls/state/light.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <string>
#include <vector>

namespace
{

// E.4 默认光照：环境光 + 平行光（视图级 Light 列表，见 state/light.h）。模型自带
// assimp 法线（vn），渲染后应有明暗/高光；无法线几何由 backend 兜底 (0,1,0)。
void attach_default_lights(pls::View& view, const pls::ref_ptr<pls::Image>& environment = {},
                           float ambient_intensity = 0.1f)
{
    // 对比拉大：低环境光 + 高平行光 → 亮面更亮、暗面更暗（法线经 assimp 自动生成后
    // 人物各朝向面应有连续明暗）。
    auto ambient = pls::AmbientLight::create();
    ambient->color = pls::vec3{1.0f, 1.0f, 1.0f};
    // v5 G3：`intensity` **同时是 IBL 的强度旋钮**（见 state/light.h）。默认 0.1 保留上面那个
    // 演示意图；**用 `--env` 看 HDR 时建议配 `--env-intensity 1`** —— 0.1 会把环境压到 10%，
    // 几乎看不出环境反射（金属会显得很暗）。
    ambient->intensity = ambient_intensity;
    // v5 G3：环境图（IBL 的光源本体）—— 空 → backend 回退程序生成的渐变天空。
    ambient->environment_image = environment;

    auto sun = pls::DirectionalLight::create();
    sun->color = pls::vec3{1.0f, 0.97f, 0.9f};
    sun->intensity = 1.3f;
    sun->direction = pls::normalize(pls::vec3{0.45f, -1.0f, -0.35f});

    view.add_light(ambient);
    view.add_light(sun);
}

// ---------------------------------------------------------------------------
// 模型 AABB 收集（模型查看器通用）：递归收集所有 Geometry 顶点包围盒，用于按
// 真实尺寸自动适配相机（不归一化顶点数据，保持模型原始坐标）。
// ---------------------------------------------------------------------------

// 递归收集所有 Geometry 的**世界空间** AABB（沿 MatrixTransform 累乘局部矩阵，
// 与 backend collect_draw_items 同一语义）——否则含非单位变换（如 glTF 节点
// scale=1e-4）的模型会用错误包围球摆相机导致空屏。mn/mx 由调用方初始化。
bool collect_bounds_rec(const pls::Node& node, const pls::mat4& world, pls::vec3& mn, pls::vec3& mx)
{
    bool found = false;
    if (const auto* geometry = dynamic_cast<const pls::Geometry*>(&node))
    {
        const auto* vertices = dynamic_cast<const pls::Vec3Array*>(geometry->vertex_array.get());
        if (vertices)
        {
            for (const auto& v : *vertices)
            {
                const pls::vec3 w = world * v; // 齐次乘（含 scale/rotation/translation）
                mn = pls::vec3{std::min(mn.x, w.x), std::min(mn.y, w.y), std::min(mn.z, w.z)};
                mx = pls::vec3{std::max(mx.x, w.x), std::max(mx.y, w.y), std::max(mx.z, w.z)};
            }
            found = true;
        }
        return found;
    }
    if (const auto* mt = dynamic_cast<const pls::MatrixTransform*>(&node))
    {
        const pls::mat4 child_world = world * mt->matrix;
        for (const auto& child : mt->children())
        {
            found = collect_bounds_rec(*child, child_world, mn, mx) || found;
        }
        return found;
    }
    if (const auto* group = dynamic_cast<const pls::Group*>(&node))
    {
        for (const auto& child : group->children())
        {
            found = collect_bounds_rec(*child, world, mn, mx) || found;
        }
    }
    return found;
}

// 便捷入口：世界坐标从单位矩阵起步。
bool collect_bounds(const pls::Node& node, pls::vec3& mn, pls::vec3& mx)
{
    return collect_bounds_rec(node, pls::mat4{}, mn, mx);
}

} // namespace

namespace
{

// 解析命令行后端参数（-m d3d11/d3d12/gl/vk）。默认 D3D12。
pls::RenderEngine::Backend parse_backend(int argc, char* argv[])
{
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::strcmp(argv[i], "-m") == 0 || std::strcmp(argv[i], "--mode") == 0)
        {
            const char* mode = argv[i + 1];
            if (std::strcmp(mode, "d3d11") == 0) return pls::RenderEngine::Backend::D3D11;
            if (std::strcmp(mode, "d3d12") == 0) return pls::RenderEngine::Backend::D3D12;
            if (std::strcmp(mode, "vk") == 0 || std::strcmp(mode, "vulkan") == 0)
                return pls::RenderEngine::Backend::Vulkan;
            if (std::strcmp(mode, "gl") == 0) return pls::RenderEngine::Backend::OpenGL;
        }
    }
    return pls::RenderEngine::Backend::Vulkan;
}

// 取命令行最后一个非选项参数作为模型路径（跳过各选项及其值）。
const char* parse_model(int argc, char* argv[])
{
    const char* result = nullptr;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "-m") == 0 || std::strcmp(argv[i], "--mode") == 0)
        {
            ++i; // 跳过 -m/--mode 的值（如 d3d12）
            continue;
        }
        if (std::strcmp(argv[i], "-q") == 0 || std::strcmp(argv[i], "--quad") == 0)
        {
            continue; // --quad 无参数
        }
        if (std::strcmp(argv[i], "--threads") == 0)
        {
            ++i; // 跳过 --threads 的值
            continue;
        }
        // ⚠️ v5 G3：`--env` / `--env-intensity` 都带值，必须一并跳过 —— 否则 `--env` 的**值**
        //（.hdr 路径）会被当成"最后一个非选项参数"= 模型路径，静默把模型换成 hdr。
        if (std::strcmp(argv[i], "--env") == 0 || std::strcmp(argv[i], "--env-intensity") == 0)
        {
            ++i;
            continue;
        }
        result = argv[i]; // 非选项参数视为模型路径（取最后一个）
    }
    return result;
}

// 是否请求四后端对比模式（--quad / -q）。
bool parse_quad(int argc, char* argv[])
{
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--quad") == 0 || std::strcmp(argv[i], "-q") == 0)
        {
            return true;
        }
    }
    return false;
}

// --threads N：worker 线程数（默认 0 = 单线程现状）。
int parse_threads(int argc, char* argv[])
{
    int result = 0;
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::strcmp(argv[i], "--threads") == 0)
        {
            result = std::atoi(argv[i + 1]);
        }
    }
    return std::max(result, 0);
}

// 取 `--name value` 形式的选项值（无则 nullptr）。与 tools/scene_diff 的 find_option 同语义。
const char* find_option(int argc, char* argv[], const char* name)
{
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::strcmp(argv[i], name) == 0)
        {
            return argv[i + 1];
        }
    }
    return nullptr;
}

// --quad：单进程开 4 个后端窗口（D3D11/D3D12/OpenGL/Vulkan）2×2 拼排，共享同一
// 场景与相机——任选一个窗口用轨道球/键盘操作 → 四个后端视角同步联动，逐帧对比
// 跨后端渲染一致性（如 GL 竖纹类差异一眼可见）。任一窗口关闭（X / Esc）即全部退出。
// 依赖 Window::set_position 的外框坐标拼排语义（与 traits.x/y 的客户区坐标不同）。
// v5 G3：四个窗口**共享同一个环境图 `ref_ptr`**（`--env`）—— 与"共享同一 View"同理，光照必须
// 完全一致，否则四屏对比的就不是"后端差异"而是"光照差异"了。各自的 RenderEngine 会**各烘一次**
// IBL（4 × 200~500ms 启动开销，首帧一次性）。
int run_quad(const pls::ref_ptr<pls::Camera>& camera, const pls::ref_ptr<pls::Node>& scene,
             int worker_threads, const pls::ref_ptr<pls::Image>& environment, float env_intensity)
{
    struct WindowSlot
    {
        pls::RenderEngine::Backend backend;
        const char* title;
    };
    const WindowSlot slots[] = {
        {pls::RenderEngine::Backend::D3D11, "D3D11"},
        {pls::RenderEngine::Backend::D3D12, "D3D12"},
        {pls::RenderEngine::Backend::OpenGL, "OpenGL"},
        {pls::RenderEngine::Backend::Vulkan, "Vulkan"},
    };

    // 每窗口运行态：标题栏每 0.5s 刷新各自 fps（对齐 Viewer::run 的单窗行为）。
    struct QuadWindow
    {
        pls::ref_ptr<pls::Window> window;
        std::string base_title;
        pls::time_point last_report;
        std::uint32_t frame_count = 0;
    };

    // 四个窗口共享同一 View（相机 + 场景 + E.4 默认灯），Trackball 改 camera → 四端联动。
    // v5 G3：`--env` / `--env-intensity` 在此同样生效（四窗共用同一个环境图指针）。
    auto view = pls::View::create(camera, scene);
    attach_default_lights(*view, environment, env_intensity);

    // 2×2 网格拼排（外框坐标）。pitch 按「内容尺寸 + 系统装饰 + 间隙」估算，
    // 面向常见 1920×1080 桌面；像素级偏差不影响对比用途。
    constexpr int k_cols = 2;
    constexpr int k_content_w = 880;
    constexpr int k_content_h = 440;
    constexpr int k_pitch_x = 920; // ≈ 内容宽 + 左右边框 + 间隙
    constexpr int k_pitch_y = 496; // ≈ 内容高 + 标题栏/边框 + 间隙
    constexpr int k_origin_x = 8;
    constexpr int k_origin_y = 8;

    std::vector<QuadWindow> windows;
    windows.reserve(4);
    for (size_t i = 0; i < 4; ++i)
    {
        const std::string base_title = std::string("model_viewer [") + slots[i].title + "]";
        pls::WindowTraits traits;
        traits.width = k_content_w;
        traits.height = k_content_h;
        traits.backend = slots[i].backend;
        traits.title = base_title;
        traits.num_worker_threads = worker_threads; // E.1b：OpenGL 后端内部忽略

        auto win = pls::Window::create(traits);
        if (!win || !win->valid())
        {
            pls::error("[quad] backend {} unavailable, skipped", slots[i].title);
            continue;
        }
        const int col = static_cast<int>(i % k_cols);
        const int row = static_cast<int>(i / k_cols);
        win->set_position(k_origin_x + col * k_pitch_x, k_origin_y + row * k_pitch_y);

        QuadWindow qw;
        qw.window = std::move(win);
        qw.base_title = base_title;
        qw.last_report = pls::clock::now();
        windows.push_back(std::move(qw));
    }
    if (windows.empty())
    {
        pls::error("[quad] no backend window created");
        return 1;
    }

    // 事件处理器：CloseHandler（Esc 关产生事件的窗口）+ Trackball（共享相机）。
    auto close_handler = pls::CloseHandler::create();
    auto trackball = pls::Trackball::create(camera);
    pls::EventHandlers handlers;
    handlers.push_back(close_handler);
    handlers.push_back(trackball);

    // 多窗口循环（对齐 Viewer::run 单窗语义）：每帧各窗 poll_events 把各自缓冲事件
    // 并入统一列表 → 分发给所有处理器；渲染所有窗口；任一窗口关闭则全部退出。
    while (true)
    {
        pls::UIEvents events;
        for (auto& qw : windows)
        {
            qw.window->poll_events(events);
        }
        for (auto& event : events)
        {
            for (auto& handler : handlers)
            {
                event->accept(*handler);
                if (event->handled_)
                {
                    break;
                }
            }
        }

        bool should_quit = false;
        for (auto& qw : windows)
        {
            if (qw.window->should_close())
            {
                should_quit = true;
                break;
            }
        }
        if (should_quit)
        {
            break;
        }

        // 渲染所有窗口，并按窗口各自统计 fps（每 0.5s 刷到对应标题栏）。
        for (auto& qw : windows)
        {
            qw.window->render_frame(view);
            ++qw.frame_count;
            const auto now = pls::clock::now();
            const auto elapsed = std::chrono::duration_cast<std::chrono::duration<double>>(now - qw.last_report);
            if (elapsed.count() >= 0.5)
            {
                const double fps = static_cast<double>(qw.frame_count) / elapsed.count();
                qw.window->set_title(std::format("{} fps={:.1f}", qw.base_title, fps));
                qw.last_report = now;
                qw.frame_count = 0;
            }
        }
    }
    return 0;
}

} // namespace

int main(int argc, char* argv[])
{
    const char* model_path = parse_model(argc, argv);
    if (!model_path)
    {
        model_path = "female02/female02.obj"; // 默认模型（CMake 拷到运行目录）
    }

    // 加载模型：Options 挂 assimp 插件，pls::read 按扩展名分发。
    auto options = pls::Options::create(pls_data_bridge::AssimpReaderWriter::create());
    auto result = pls::read(model_path, options);
    if (!result.is_ok())
    {
        pls::error("[model_viewer] failed to load '{}': {}", model_path, result.status().to_string());
        return 1;
    }
    // result.value() 是 ref_ptr<Object>，向下转型为 Node。
    auto scene = result.value().cast<pls::Node>();
    if (!scene)
    {
        pls::error("[model_viewer] '{}' did not produce a scene node", model_path);
        return 1;
    }

    // 收集模型 AABB（只读，不改顶点数据）：按真实尺寸显示，相机据此自动适配。
    pls::vec3 mn{1e9f, 1e9f, 1e9f};
    pls::vec3 mx{-1e9f, -1e9f, -1e9f};
    if (!collect_bounds(*scene, mn, mx))
    {
        pls::error("[model_viewer] '{}' has no vertex data", model_path);
        return 1;
    }

    // 模型包围球：中心 + 半对角线半径，任意朝向都能完整包住 AABB。
    const pls::vec3 center = (mn + mx) * 0.5f;
    const pls::vec3 size = mx - mn;
    const float radius = pls::length(size) * 0.5f;

    // 相机视野：垂直 60°，aspect 与默认窗口 1280x720 匹配。
    constexpr float k_fov_y = 3.14159265f / 3.0f;
    constexpr float k_aspect = 16.0f / 9.0f;

    // 观察距离：让包围球完整进入视野（垂直方向约束，留 1.2 余量）。
    const float dist = radius / std::tan(k_fov_y * 0.5f) * 1.2f;

    // 观察方向：从 +x,+y,+z 方向略侧视以显立体，eye 按 dist 落位。
    const pls::vec3 eye = center + pls::normalize(pls::vec3{0.6f, 0.4f, 1.0f}) * dist;

    // near/far 按模型尺度适配：过大模型不被远平面裁剪；near 若取 dist - radius 会
    // 恰好顶在初始视点到球面前点处，滚轮一放大相机往前移就被近平面削掉。故按
    // (dist - radius) 的 5% 取（≈1.08r*5%≈5.4%半径，已允许贴近模型观察；反深度
    // 投影下该近远比值精度足够），并以 0.1% 半径兜底避免模型过小时 near 过小。
    const float z_near = std::max((dist - radius) * 0.05f, radius * 0.001f);
    const float z_far = dist + radius * 2.0f;

    pls::info("[model_viewer] model AABB center=({:.2f},{:.2f},{:.2f}) size=({:.2f},{:.2f},{:.2f}) radius={:.2f} dist={:.2f}",
              center.x, center.y, center.z, size.x, size.y, size.z, radius, dist);

    auto camera = pls::Camera::create();
    camera->set_perspective(k_fov_y, k_aspect, z_near, z_far);
    camera->set_look_at(eye, center, pls::vec3{0.0f, 1.0f, 0.0f});

    // E.1b：worker 线程数（--threads N，默认 0 = 单线程现状）。
    const int worker_threads = parse_threads(argc, argv);

    // v5 G3：`--env PATH`（HDR 环境图，**等距柱状 2:1**）+ `--env-intensity N`。
    // 环境图挂在环境光上，由 backend 首帧烘焙成 IBL 三张图（换图自动重烘）。加载失败不判失败：
    // 退化为程序生成的渐变天空（画面仍可用）。
    pls::ref_ptr<pls::Image> environment;
    float env_intensity = 0.1f; // 与 attach_default_lights 的既定默认一致（不带 --env 时画面不变）
    if (const char* value = find_option(argc, argv, "--env"))
    {
        environment = pls_data_bridge::read_hdr(pls::Path{value});
        if (environment)
        {
            pls::info("[model_viewer] environment '{}' loaded ({}x{})", value, environment->width(),
                      environment->height());
        }
        else
        {
            pls::warn("[model_viewer] --env '{}' could not be loaded; using procedural sky", value);
        }
    }
    if (const char* value = find_option(argc, argv, "--env-intensity"))
    {
        env_intensity = static_cast<float>(std::strtod(value, nullptr));
    }

    // --quad：四后端 2×2 对比模式（不建 Viewer，直接多窗口共享场景/相机循环）。
    if (parse_quad(argc, argv))
    {
        return run_quad(camera, scene, worker_threads, environment, env_intensity);
    }

    // Viewer：渲染后端由 -m 指定（默认 D3D12）。View 显式创建以挂 E.4 默认灯。
    auto viewer = pls::Viewer::create();
    viewer->window_traits().backend = parse_backend(argc, argv);
    viewer->window_traits().num_worker_threads = worker_threads;
    auto view = pls::View::create(camera, scene);
    // v5 G3：`--env` / `--env-intensity` 在此生效（四端同一条 IBL 路径）。
    attach_default_lights(*view, environment, env_intensity);
    viewer->set_view(view);

    viewer->add_event_handler(pls::CloseHandler::create());
    viewer->add_event_handler(pls::Trackball::create(camera));

    viewer->run();
    return 0;
}
