// D5 验收示例：加载 glTF 模型（带 UV + 贴图 + 法线），Trackball 控制查看。
// 用 asg::read 经**库内原生** GltfReaderWriter 读模型（glTF 解析 + stb 解码贴图），
// 场景挂到 Viewer，Trackball/CloseHandler 接管交互。
//
// 用法：
//   model_viewer                          # 默认读 model_viewer_demo/box.gltf（同仓自带）
//   model_viewer -m d3d12 <model.gltf>    # 指定后端 + 模型路径
//   model_viewer -q [<model.gltf>]        # 四后端对比：D3D12/OpenGL/Vulkan/WebGPU（2×2 拼排）
//                                         # 各开一个窗口 2×2 拼排，共享场景与相机，
//                                         # 任一窗口操作视角联动，关闭任一窗口全部退出
//   model_viewer --threads N              # worker 线程数（E.1b，>0 创建 deferred
//                                         # contexts；OpenGL 忽略；--quad 下同值应用各端）
//   model_viewer --msaa 4                 # 4× MSAA（v6 V6.4，默认 1 = 关闭；只支持 1/4；
//                                         # 后端不支持时引擎回落并告警）。--quad 下同值应用各端。
//                                         # ⚠️ MSAA 修的是**几何边缘**锯齿 ⇒ 要看效果盯**模型轮廓边**
//                                         #    （斜边最明显）；贴图内部的摩尔纹不归它管（那是 mip 的事）。
//
// 资源：examples 构建时把**同仓** `model_viewer/assets/box.gltf` 拷到运行目录的 model_viewer_demo/。
// （该资产由 `.ai_scratch/gen_box_gltf.ps1` 程序化生成：24 顶点立方体 + 面法线 + 内嵌棋盘格贴图，
//   官方 glTF 校验器 0 error；要改它请改脚本重新生成。V5.2.4 定案：示例仓零跨仓资产依赖。）
// ⚠️ **桥出局（2026-10-12）**：本示例**只吃 glTF** —— 数据桥 `asg_data_bridge`（assimp，提供
//   obj/fbx/dae/… 多格式）已整体摘除待重构；`--env` 的 HDR 读入随之改走库内 `asg::read_hdr`。
// 相对路径按「**先 exe 目录、再 CWD**」解析 ⇒ 在任意工作目录下启动都能读到默认资产
// （同 asg_verification/scene_diff 的 build_toycar）。

#include <asg/animation/animation_player.h> // v7 `V7.5`：动画求值
#include <asg/app/camera.h>
#include <asg/app/close_handler.h>
#include <asg/app/trackball.h>
#include <asg/app/view.h>
#include <asg/app/viewer.h>
#include <asg/app/window.h>
#include <asg/backend/render_engine.h>
#include <asg/config/argv_utf8.h> // v8：中文路径（argv 编码转换）
#include <asg/config/command_line.h>
#include <asg/ui/frame_event.h>
#include <asg/io/file_system.h> // exe 目录兜底：executable_file_path / file_exists
#include <asg/io/logger.h>
#include <asg/io/io_options.h>
#include <asg/io/path.h>               // exe 目录兜底：Path / file_path
#include <asg/db/model.h>              // v7 `C25`：非 glTF（.obj）走数据桥（assimp）
#include <asg/io/gltf_reader_writer.h> // glTF 走库内原生读器（不走桥）
#include <asg/io/image_file.h>         // 桥出局：--env 的 HDR 读入改走库内公共 API
#include <asg/io/read.h>
#include <asg/core/array.h>
#include <asg/maths/vec3.h>
#include <asg/maths/mat4.h>
#include <asg/maths/transform.h> // 实例化节点包围盒：translate / rotate / scale
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/nodes/instancing_node.h> // 读侧双轨产出（EXT_mesh_gpu_instancing）
#include <asg/nodes/matrix_transform.h>
#include <asg/nodes/node.h>
#include <asg/state/image.h>
#include <asg/state/light.h>
#include <asg/state/render_settings.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <cctype>
#include <string>
#include <utility>
#include <vector>

namespace
{
// v7 `V7.5`：动画状态（`main` 读入、渲染循环消费）。
// 用文件级变量是为了不把 `AnimationSet` 穿过既有的 `run` 签名。
} // namespace (前向)

// v7 `V7.5`：播放控制（简化版 AnimationManager）。动画本身**在场景图里**（`AnimationGroup`），
// 这里只保存播放状态（模式 / 速度 / 已推进到的时刻）与上一帧时刻。
asg::AnimationManager g_anim_manager;
bool g_anim_bound = false;
asg::time_point g_anim_last{};

namespace
{

// E.4 默认光照：环境光 + 平行光（视图级 Light 列表，见 state/light.h）。模型自带
// glTF 法线（NORMAL 属性），渲染后应有明暗/高光；无法线几何由 backend 兜底 (0,1,0)。
void attach_default_lights(asg::View& view, const asg::ref_ptr<asg::Image>& environment = {},
                           float ambient_intensity = 1.0f)
{
    // 环境光 + 平行光。v8（2026-11-10）起默认环境强度 1.0（原 0.1）：
    // 0.1 会让只靠镜面反射的金属/玻璃（DamagedHelmet 面罩）几乎全黑 —— 那不是 PBR 的问题，
    // 而是环境项被压到 10%。需要"拉明暗对比"时用 `--env-intensity 0.2` 之类显式指定。
    auto ambient = asg::AmbientLight::create();
    ambient->color = asg::vec3{1.0f, 1.0f, 1.0f};
    // v5 G3：`intensity` **同时是 IBL 的强度旋钮**（见 state/light.h），与烘焙约定同尺度：
    // 均匀白环境烘出的 irradiance = 1.0 ⇒ intensity = 1.0 时"环境原值直用"。
    ambient->intensity = ambient_intensity;
    // v5 G3：环境图（IBL 的光源本体）—— 空 → backend 回退程序生成的渐变天空。
    ambient->environment_image = environment;

    auto sun = asg::DirectionalLight::create();
    sun->color = asg::vec3{1.0f, 0.97f, 0.9f};
    sun->intensity = 1.3f;
    sun->direction = asg::normalize(asg::vec3{0.45f, -1.0f, -0.35f});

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
bool collect_bounds_rec(const asg::Node& node, const asg::mat4& world, asg::vec3& mn, asg::vec3& mx)
{
    bool found = false;
    if (const auto* geometry = dynamic_cast<const asg::Geometry*>(&node))
    {
        const auto* vertices = dynamic_cast<const asg::Vec3Array*>(geometry->vertex_array.get());
        if (vertices)
        {
            for (const auto& v : *vertices)
            {
                const asg::vec3 w = world * v; // 齐次乘（含 scale/rotation/translation）
                mn = asg::vec3{std::min(mn.x, w.x), std::min(mn.y, w.y), std::min(mn.z, w.z)};
                mx = asg::vec3{std::max(mx.x, w.x), std::max(mx.y, w.y), std::max(mx.z, w.z)};
            }
            found = true;
        }
        return found;
    }
    if (const auto* mt = dynamic_cast<const asg::MatrixTransform*>(&node))
    {
        const asg::mat4 child_world = world * mt->matrix;
        for (const auto& child : mt->children())
        {
            found = collect_bounds_rec(*child, child_world, mn, mx) || found;
        }
        return found;
    }
    // 实例化（读侧双轨产出）：逐实例 `T·R·S` 都贡献包围盒（与展开成 N 个 MT 一致），否则实例铺开的
    // 范围会被漏掉、相机取景过窄。
    if (const auto* instancing = dynamic_cast<const asg::InstancingNode*>(&node))
    {
        const std::uint32_t count = instancing->instance_count();
        for (std::uint32_t i = 0; i < count; ++i)
        {
            const asg::vec3 t =
                instancing->translations ? (*instancing->translations)[i] : asg::vec3{0.0f, 0.0f, 0.0f};
            const asg::vec3 s = instancing->scales ? (*instancing->scales)[i] : asg::vec3{1.0f, 1.0f, 1.0f};
            asg::quat r(0.0f, 0.0f, 0.0f, 1.0f);
            if (instancing->rotations)
            {
                const asg::vec4 q = (*instancing->rotations)[i];
                const float n = asg::length(asg::quat(q.x, q.y, q.z, q.w));
                if (n == 1.0f)
                {
                    r = asg::quat(q.x, q.y, q.z, q.w);
                }
                else if (n != 0.0f)
                {
                    r = asg::quat(q.x / n, q.y / n, q.z / n, q.w / n);
                }
            }
            const asg::mat4 child_world = world * (asg::translate(t) * asg::rotate(r) * asg::scale(s));
            for (const auto& child : instancing->children())
            {
                found = collect_bounds_rec(*child, child_world, mn, mx) || found;
            }
        }
        return found;
    }
    if (const auto* group = dynamic_cast<const asg::Group*>(&node))
    {
        for (const auto& child : group->children())
        {
            found = collect_bounds_rec(*child, world, mn, mx) || found;
        }
    }
    return found;
}

// 便捷入口：世界坐标从单位矩阵起步。
bool collect_bounds(const asg::Node& node, asg::vec3& mn, asg::vec3& mx)
{
    return collect_bounds_rec(node, asg::mat4{}, mn, mx);
}

} // namespace
namespace
{

// 命令行解析（`-m` / `--threads` / `--msaa` / `--env` / `-q` / 模型路径）已收口到库内
// `config::CommandLine`（v6 `V6.16` `C3` 余项）：本示例不再自带 `parse_backend` / `parse_model` /
// `k_value_options` 表 / `parse_quad` / `parse_threads` / `parse_msaa` / `find_option`，读法见 `main` 开头。
// ⚠️ 那份 `k_value_options` 表当年是为"跳过带值选项以便找模型路径"而生（注释记着"漏登记 ⇒ 选项静默
// 失效"的两次踩坑）—— 消费式解析从根上消除了这类表：**读过的参数直接从 argv 里消失**。

// 以下样板已全部删除（`k_value_options` 表 / `parse_model` / `parse_quad` / `parse_threads` /
// `parse_msaa` / `find_option`）：统一改由 `config::CommandLine` 在 `main` 开头一次读完。

// --quad：单进程开 3 个后端窗口（D3D12/OpenGL/Vulkan）2×2 拼排，共享同一
// 场景与相机——任选一个窗口用轨道球/键盘操作 → 四个后端视角同步联动，逐帧对比
// 跨后端渲染一致性（如 GL 竖纹类差异一眼可见）。任一窗口关闭（X / Esc）即全部退出。
// 依赖 Window::set_position 的外框坐标拼排语义（与 traits.x/y 的客户区坐标不同）。
// v5 G3：四个窗口**共享同一个环境图 `ref_ptr`**（`--env`）—— 与"共享同一 View"同理，光照必须
// 完全一致，否则四屏对比的就不是"后端差异"而是"光照差异"了。各自的 RenderEngine 会**各烘一次**
// IBL（4 × 200~500ms 启动开销，首帧一次性）。
int run_quad(const asg::ref_ptr<asg::Camera>& camera, const asg::ref_ptr<asg::Node>& scene, int worker_threads,
             uint32_t msaa, const asg::ref_ptr<asg::Image>& environment, float env_intensity)
{
    struct WindowSlot
    {
        asg::RenderEngine::Backend backend;
        const char* title;
    };
    // v8：D3D11 已移除（`backlog.md` 2026-11-23），WebGPU 已接入 ⇒ **四端** 2×2 拼排
    //（左上 D3D12 / 右上 OpenGL / 左下 Vulkan / 右下 WebGPU）。
    const WindowSlot slots[] = {
        {asg::RenderEngine::Backend::D3D12, "D3D12"},
        {asg::RenderEngine::Backend::OpenGL, "OpenGL"},
        {asg::RenderEngine::Backend::Vulkan, "Vulkan"},
        {asg::RenderEngine::Backend::WebGPU, "WebGPU"},
    };

    // 每窗口运行态：标题栏每 0.5s 刷新各自 fps（对齐 Viewer::run 的单窗行为）。
    struct QuadWindow
    {
        asg::ref_ptr<asg::Window> window;
        std::string base_title;
        asg::time_point last_report;
        std::uint32_t frame_count = 0;
    };

    // 四个窗口共享同一 View（相机 + 场景 + E.4 默认灯），Trackball 改 camera → 四端联动。
    // v5 G3：`--env` / `--env-intensity` 在此同样生效（四窗共用同一个环境图指针）。
    auto view = asg::View::create(camera, scene);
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
    windows.reserve(std::size(slots));
    // ⚠️ 用 `std::size(slots)` 而非硬编码 4：砍掉 D3D11 后槽位是 3 个，
    //    残留的 `i < 4` 会 `slots[3]` **越界读**（实测表现为三窗全不起来、日志只有一行 AABB）。
    for (size_t i = 0; i < std::size(slots); ++i)
    {
        const std::string base_title = std::string("model_viewer [") + slots[i].title + "]";
        asg::WindowTraits traits;
        traits.width = k_content_w;
        traits.height = k_content_h;
        traits.backend = slots[i].backend;
        traits.title = base_title;
        traits.num_worker_threads = worker_threads; // E.1b：OpenGL 后端内部忽略
        // v6 V6.4 / V6.16（X6）：MSAA 走配置链的 `"render"` 段（链空 = 块内默认值 = 1× ⇒ 零扰动）。
        if (msaa > 1)
        {
            auto render_settings = asg::Settings::create();
            render_settings->set(asg::RenderSettings{.sample_count = msaa});
            traits.render_settings = render_settings;
        }

        auto win = asg::Window::create(traits);
        if (!win || !win->valid())
        {
            asg::error("[quad] backend {} unavailable, skipped", slots[i].title);
            continue;
        }
        const int col = static_cast<int>(i % k_cols);
        const int row = static_cast<int>(i / k_cols);
        win->set_position(k_origin_x + col * k_pitch_x, k_origin_y + row * k_pitch_y);

        QuadWindow qw;
        qw.window = std::move(win);
        qw.base_title = base_title;
        qw.last_report = asg::clock::now();
        windows.push_back(std::move(qw));
    }
    if (windows.empty())
    {
        asg::error("[quad] no backend window created");
        return 1;
    }

    // 事件处理器：CloseHandler（Esc 关产生事件的窗口）+ Trackball（共享相机）。
    auto close_handler = asg::CloseHandler::create();
    auto trackball = asg::Trackball::create(camera);
    asg::EventHandlers handlers;
    handlers.push_back(close_handler);
    handlers.push_back(trackball);

    // 多窗口循环（对齐 Viewer::run 单窗语义）：每帧先放入 **FrameEvent**（惯性 throw /
    // 视点缓动的驱动源），再各窗 poll_events 把各自缓冲事件并入统一列表 → 分发给所有
    // 处理器；渲染所有窗口；任一窗口关闭则全部退出。
    std::uint64_t frame_index = 0;
    while (true)
    {
        asg::UIEvents events;
        events.push_back(asg::FrameEvent::create(asg::clock::now(), ++frame_index));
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

        // v7 `V7.5`：按墙钟推进播放状态（模式由 `g_playback.mode` 决定，默认 REPEAT）。
        // `tick_animation` = 推进时间 + 求值写回场景图（每帧从静止姿态重算，不累积）。
        //
        // ⚠️ **这段是示例层的临时实现，不是目标形态**（2026-11-05 记）：
        //   · 框架层已有同名能力 —— `Viewer::run()` 每帧 `AnimationManager::tick`
        //     （`QuickstartOptions::play_animations` 控制），走 `asg::show` 的场景不需要自己写；
        //   · 本示例用不上它，因为 `model_viewer` 是**多窗口 + 多模型**，自己驱动主循环而不是调
        //     `Viewer::run()`，`g_anim_manager` 也只能做成文件级全局；
        //   · **目标形态（用户定的方向，待 viewer 优化时实现）**：把 `AnimationManager` 提成
        //     `Viewer` 的**成员实例**（一个 viewer 进程一份，而不是每帧栈上新建或示例级全局），
        //     由 `Viewer` 统一 tick、统一 play/stop/切 clip —— 届时这里整体删除。
        //   ⇒ 在那之前**先保持现状**（能播、行为正确），只是不要把它当成「标准用法」抄走。
        if (g_anim_bound)
        {
            const auto now = asg::clock::now();
            const double dt_seconds =
                std::chrono::duration_cast<std::chrono::duration<double>>(now - g_anim_last).count();
            g_anim_last = now;
            g_anim_manager.tick(static_cast<float>(dt_seconds));
        }

        // 渲染所有窗口，并按窗口各自统计 fps（每 0.5s 刷到对应标题栏）。
        for (auto& qw : windows)
        {
            qw.window->render_frame(view);
            ++qw.frame_count;
            const auto now = asg::clock::now();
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
    // Windows 上 `argv` 是系统 ANSI（中文即 GBK）⇒ 中文路径会在此处损坏；
    // 转 UTF-8 后再交给 `CommandLine` / `Path`（见 argv_utf8.h 的说明）。
    asg::config::ArgvUtf8 utf8_args(argc, argv);
    argc = utf8_args.argc();
    argv = utf8_args.argv();
    // 命令行（消费式；v6 `V6.16` `C3` 余项）：**先读完所有选项**，最后才取位置参数
    // （`positionals()` 的语义，见 `asg/config/command_line.h` 文件头）。
    asg::CommandLine command_line(&argc, argv);
    // `-m d3d12|gl|vk|webgpu`（默认 Vulkan = 本示例的既有口径）。
    const auto backend = asg::backend_from_name(command_line.value("vk", {"-m", "--mode"}),
                                                asg::RenderEngine::Backend::Vulkan);
    // `--threads N`：worker 线程数（E.1b；默认 0 = 单线程现状，负值按 0）。
    const std::int64_t threads_value = command_line.value(0, {"--threads"});
    const int worker_threads = static_cast<int>(threads_value > 0 ? threads_value : 0);
    // `--msaa N`：采样数（v6 V6.4；默认 1 = 关闭）。只支持 1 / 4（对齐 `viewer` / `scene_diff`）：
    // 其余值按 1 处理 —— 真正的"后端支不支持"由引擎的能力协商决定（不支持则回落并告警，
    // 生效值打印在启动日志里）。
    const uint32_t msaa = (command_line.value(1, {"--msaa"}) == 4) ? 4u : 1u;
    // `--env PATH`（HDR 环境图，等距柱状 2:1）+ `--env-intensity N`（v5 G3）。
    const auto env_path = command_line.value({"--env"});
    const auto env_intensity_text = command_line.value({"--env-intensity"});
    // `-q` / `--quad`：四后端 2×2 对比模式（flag，无值）。
    const bool quad = command_line.has({"-q", "--quad"});
    // 模型路径 = **最后一个位置参数**（与旧 `parse_model` 的"取最后一个非选项参数"同口径）。
    const auto positionals = command_line.positionals();
    const char* model_path = positionals.empty() ? nullptr : positionals.back();
    if (!model_path)
    {
        model_path = "model_viewer_demo/box.gltf"; // 默认模型（CMake 拷到运行目录子目录）
    }

    // 资产随 exe 部署（CMake POST_BUILD 拷到 `$<TARGET_FILE_DIR>/model_viewer_demo/`）：相对路径
    // **先按可执行文件目录解析**（与 asg_verification/scene_diff 的 build_toycar 同一手法）。
    // 否则从任意工作目录（IDE / 双击 / CI）启动都会 `Unable to open file`（README 的既有告警）；
    // 绝对路径、或已在 CWD 命中的路径保持原样交给 asg::read。
    asg::Path model_file(model_path);
    const asg::Path exe_candidate = asg::file_path(asg::executable_file_path()) / asg::Path(model_path);
    if (asg::file_exists(exe_candidate))
    {
        model_file = exe_candidate;
    }

    // 加载模型：**按格式分派**（v7 `C25`）——
    //   `.gltf/.glb` → ASG 原生 `GltfReaderWriter`（库内，viewer 与库内测试同一条读路径）；
    //   其余（`.obj` 起步）→ **数据桥** `asg::db::read_model`（assimp，独立动态库）。
    asg::ref_ptr<asg::Node> scene;
    std::string suffix = model_file.string();
    const auto dot = suffix.find_last_of('.');
    suffix = dot == std::string::npos ? std::string{} : suffix.substr(dot);
    for (auto& ch : suffix)
    {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }

    if (suffix == ".obj")
    {
        // `--obj-flip-uv 0` = 不翻转 V（默认翻转：OBJ 的 vt 原点在左下，glTF 在左上）。
        const bool flip_uv = command_line.value(std::int64_t{1}, {"--obj-flip-uv"}) != 0;
        // 调试：`--obj-mesh N` 只导入第 N 个网格（逐网格排查"哪个是真几何"）。
        const auto only_mesh = static_cast<int>(command_line.value(std::int64_t{-1}, {"--obj-mesh"}));
        scene = asg::db::read_model(model_file, flip_uv, only_mesh);
        if (!scene)
        {
            asg::error("[model_viewer] failed to import '{}' via data bridge", model_file.string());
            return 1;
        }
    }
    else
    {
        // v7 `V7.5`：动画**随模型**（读器把 `AnimationGroup` 挂进场景图，对齐 vsg::AnimationGroup）
        // ⇒ 这里不再需要侧通道，也不存在"二次读取写进另一份场景图"的坑。
        asg::ref_ptr<asg::Object> loaded = asg::read_gltf(model_file, {});
        if (loaded == nullptr)
        {
            asg::error("[model_viewer] failed to load '{}'", model_file.string());
            return 1;
        }
        scene = loaded.cast<asg::Node>();

        // 播放：从场景探测时长；默认 REPEAT（对齐 VSG 的 `Animation::Mode`）。
        if (scene != nullptr)
        {
            g_anim_manager.bind(*scene);
            g_anim_bound = g_anim_manager.track_count() > 0u;
            if (g_anim_bound)
            {
                g_anim_last = asg::clock::now();
                asg::info("[model_viewer] 动画：{} 条轨（每组一条，REPEAT 循环播放）", g_anim_manager.track_count());
            }
        }
        if (!scene)
        {
            asg::error("[model_viewer] '{}' did not produce a scene node", model_file.string());
            return 1;
        }
    }

    // 收集模型 AABB（只读，不改顶点数据）：按真实尺寸显示，相机据此自动适配。
    asg::vec3 mn{1e9f, 1e9f, 1e9f};
    asg::vec3 mx{-1e9f, -1e9f, -1e9f};
    if (!collect_bounds(*scene, mn, mx))
    {
        asg::error("[model_viewer] '{}' has no vertex data", model_file.string());
        return 1;
    }

    // 模型包围球：中心 + 半对角线半径，任意朝向都能完整包住 AABB。
    const asg::vec3 center = (mn + mx) * 0.5f;
    const asg::vec3 size = mx - mn;
    const float radius = asg::length(size) * 0.5f;

    // 相机视野：垂直 60°，aspect 与默认窗口 1280x720 匹配。
    // ⚠️ `k_aspect` 只是**初始值**：窗口缩放后由 `Window` 自动跟随重算（2026-10-08，见 camera.h）。
    constexpr float k_fov_y = 3.14159265f / 3.0f;
    constexpr float k_aspect = 16.0f / 9.0f;

    // 观察距离：让包围球完整进入视野（垂直方向约束，留 1.2 余量）。
    const float dist = radius / std::tan(k_fov_y * 0.5f) * 1.2f;

    // 观察方向：从 +x,+y,+z 方向略侧视以显立体，eye 按 dist 落位。
    const asg::vec3 eye = center + asg::normalize(asg::vec3{0.6f, 0.4f, 1.0f}) * dist;

    // near/far **按"允许的缩放范围"预留**，而不是贴着初始观察距离取。
    // ⚠️ 曾经的量法 `near=(dist-radius)*5%` / `far=dist+2*radius` 只在"不缩放"时成立：滚轮
    // 缩放只改 `eye`、**从不更新投影**（`Trackball::zoom` —— 与 VSG 一致，VSG 把 near/far
    // 完全交给消费方，`vsg/app/ProjectionMatrix.h` 里它们就是静态字段）。实测初始
    // `dist=1.80 / radius=0.87`（即 `far=3.53`）下：拉远约 **4~5 格**（每格 10%）模型远端开始
    // 被切、约 **9~10 格整个模型消失**；拉近约 **7 格** `eye` 进入模型内部被近平面剖开（看着
    // 像"翻过来"）。⇒ 引擎走**反深度投影**（`GREATER` + 清 0.0，见 backend 的 PSO 注释）⇒
    // 大 near/far 比值**不牺牲精度**，直接给足余量，任意缩放都不再被裁。
    const float z_near = std::max(radius * 0.01f, 1e-4f);
    const float z_far = radius * 1000.0f;

    asg::info("[model_viewer] model AABB center=({:.2f},{:.2f},{:.2f}) size=({:.2f},{:.2f},{:.2f}) radius={:.2f} dist={:.2f} near={:.4f} far={:.1f}",
              center.x, center.y, center.z, size.x, size.y, size.z, radius, dist, z_near, z_far);

    auto camera = asg::Camera::create();
    camera->set_perspective(k_fov_y, k_aspect, z_near, z_far);
    camera->set_look_at(eye, center, asg::vec3{0.0f, 1.0f, 0.0f});

    // v5 G3：`--env PATH`（HDR 环境图，**等距柱状 2:1**）+ `--env-intensity N`（解析见 `main` 开头）。
    // 环境图挂在环境光上，由 backend 首帧烘焙成 IBL 三张图（换图自动重烘）。加载失败不判失败：
    // 退化为程序生成的渐变天空（画面仍可用）。
    asg::ref_ptr<asg::Image> environment;
    // v8（2026-11-10）：默认环境强度 **0.1 → 1.0**。
    // 0.1 是 v5 时代为了"低环境光 + 高平行光、拉大明暗对比"定的演示意图；但自研 IBL 之后，
    // 0.1 会把环境压到 10%，金属/玻璃材质（只靠镜面反射）几乎全黑（DamagedHelmet 面罩即典型）。
    // 1.0 = 环境按烘焙原值使用，与"均匀白环境 = 1.0"的烘焙约定同尺度。
    float env_intensity = 1.0f;
    if (env_path)
    {
        environment = asg::read_hdr(asg::Path{*env_path});
        if (environment)
        {
            asg::info("[model_viewer] environment '{}' loaded ({}x{})", *env_path, environment->width(),
                      environment->height());
        }
        else
        {
            asg::warn("[model_viewer] --env '{}' could not be loaded; using procedural sky", *env_path);
        }
    }
    if (env_intensity_text)
    {
        env_intensity = static_cast<float>(std::strtod(env_intensity_text->c_str(), nullptr));
    }

    // --quad：四后端 2×2 对比模式（不建 Viewer，直接多窗口共享场景/相机循环）。
    if (quad)
    {
        return run_quad(camera, scene, worker_threads, msaa, environment, env_intensity);
    }

    // Viewer：渲染后端由 -m 指定（默认 Vulkan = 本示例既有口径）。View 显式创建以挂 E.4 默认灯。
    auto viewer = asg::Viewer::create();
    viewer->window_traits().backend = backend;
    viewer->window_traits().num_worker_threads = worker_threads;
    // v6 V6.4 / V6.16（X6）：`--msaa N` 走配置链的 `"render"` 段（链空 = 块内默认值 = 1×）。
    if (msaa > 1)
    {
        auto render_settings = asg::Settings::create();
        render_settings->set(asg::RenderSettings{.sample_count = msaa});
        viewer->window_traits().render_settings = render_settings;
    }
    auto view = asg::View::create(camera, scene);
    // v5 G3：`--env` / `--env-intensity` 在此生效（四端同一条 IBL 路径）。
    attach_default_lights(*view, environment, env_intensity);
    viewer->set_view(view);

    viewer->add_event_handler(asg::CloseHandler::create());
    viewer->add_event_handler(asg::Trackball::create(camera));

    viewer->run();
    return 0;
}