// D5 验收示例：加载 glTF 模型（带 UV + 贴图 + 法线），Trackball 控制查看。
// 用 asg::read 经**库内原生** GltfReaderWriter 读模型（glTF 解析 + stb 解码贴图），
// 场景挂到 Viewer，Trackball/CloseHandler 接管交互。
//
// 用法：
//   model_viewer                          # 默认读 model_viewer_demo/box.gltf（同仓自带）
//   model_viewer -m d3d12 <model.gltf>    # 指定后端 + 模型路径
//   model_viewer -q [<model.gltf>]        # 四后端对比：D3D11/D3D12/OpenGL/Vulkan
//                                         # 各开一个窗口 2×2 拼排，共享场景与相机，
//                                         # 任一窗口操作视角联动，关闭任一窗口全部退出
//   model_viewer --threads N              # worker 线程数（E.1b，>0 创建 deferred
//                                         # contexts；OpenGL 忽略；--quad 下同值应用各端）
//   model_viewer --msaa 4                 # 4× MSAA（v6 V6.4，默认 1 = 关闭；只支持 1/4；
//                                         # 后端不支持时引擎回落并告警）。--quad 下同值应用各端。
//                                         # ⚠️ MSAA 修的是**几何边缘**锯齿 ⇒ 要看效果盯**模型轮廓边**
//                                         #    （斜边最明显）；贴图内部的摩尔纹不归它管（那是 mip 的事）。
//   model_viewer --stream 60              # v6 V6.3（M1）**肉眼载体**：每 60 帧往场景里追加 1 个
//                                         # 新资产（新几何 + 新贴图 ⇒ 缓存未命中 ⇒ 该帧真发生上行）。
//                                         # 窗口 ~60fps ⇒ 60 帧 ≈ 每秒 1 个。**本路径不产数字** ——
//                                         # p99 / 峰值只从 asg_verification/upload_stress 出
//                                         # （见 docs/planning/mt_upload.md §13）。仅单窗口路径生效
//                                         # （与 --quad 同用直接报错：四宫格会同时驱动 4 个引擎）。
//
// 资源：examples 构建时把**同仓** `model_viewer/assets/box.gltf` 拷到运行目录的 model_viewer_demo/。
// （该资产由 `.ai_scratch/gen_box_gltf.ps1` 程序化生成：24 顶点立方体 + 面法线 + 内嵌棋盘格贴图，
//   官方 glTF 校验器 0 error；要改它请改脚本重新生成。V5.2.4 定案：示例仓零跨仓资产依赖。）
// ⚠️ **桥出局（2026-10-12）**：本示例**只吃 glTF** —— 数据桥 `asg_data_bridge`（assimp，提供
//   obj/fbx/dae/… 多格式）已整体摘除待重构；`--env` 的 HDR 读入随之改走库内 `asg::read_hdr`。
// 相对路径按「**先 exe 目录、再 CWD**」解析 ⇒ 在任意工作目录下启动都能读到默认资产
// （同 asg_verification/scene_diff 的 build_toycar）。

#include <asg/app/camera.h>
#include <asg/app/close_handler.h>
#include <asg/app/trackball.h>
#include <asg/app/view.h>
#include <asg/app/viewer.h>
#include <asg/app/window.h>
#include <asg/backend/render_engine.h>
#include <asg/ui/frame_event.h>
#include <asg/io/file_system.h> // exe 目录兜底：executable_file_path / file_exists
#include <asg/io/logger.h>
#include <asg/io/options.h>
#include <asg/io/path.h>               // exe 目录兜底：Path / file_path
#include <asg/io/gltf_reader_writer.h> // v6「桥出局」：glTF 走原生读器插件
#include <asg/io/image_file.h>         // 桥出局：--env 的 HDR 读入改走库内公共 API
#include <asg/io/read.h>
#include <asg/core/array.h>
#include <asg/core/array2d.h>
#include <asg/core/inherit.h>
#include <asg/core/visitor.h>
#include <asg/maths/box.h>
#include <asg/maths/vec3.h>
#include <asg/maths/mat4.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/geometry_builder.h>
#include <asg/nodes/group.h>
#include <asg/nodes/matrix_transform.h>
#include <asg/nodes/node.h>
#include <asg/state/image.h>
#include <asg/state/light.h>
#include <asg/state/render_settings.h>

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <format>
#include <string>
#include <utility>
#include <vector>

namespace
{

// E.4 默认光照：环境光 + 平行光（视图级 Light 列表，见 state/light.h）。模型自带
// glTF 法线（NORMAL 属性），渲染后应有明暗/高光；无法线几何由 backend 兜底 (0,1,0)。
void attach_default_lights(asg::View& view, const asg::ref_ptr<asg::Image>& environment = {},
                           float ambient_intensity = 0.1f)
{
    // 对比拉大：低环境光 + 高平行光 → 亮面更亮、暗面更暗（法线随模型导入后
    // 各朝向面应有连续明暗）。
    auto ambient = asg::AmbientLight::create();
    ambient->color = asg::vec3{1.0f, 1.0f, 1.0f};
    // v5 G3：`intensity` **同时是 IBL 的强度旋钮**（见 state/light.h）。默认 0.1 保留上面那个
    // 演示意图；**用 `--env` 看 HDR 时建议配 `--env-intensity 1`** —— 0.1 会把环境压到 10%，
    // 几乎看不出环境反射（金属会显得很暗）。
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

// 解析命令行后端参数（-m d3d11/d3d12/gl/vk）。默认 D3D12。
asg::RenderEngine::Backend parse_backend(int argc, char* argv[])
{
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::strcmp(argv[i], "-m") == 0 || std::strcmp(argv[i], "--mode") == 0)
        {
            const char* mode = argv[i + 1];
            if (std::strcmp(mode, "d3d11") == 0) return asg::RenderEngine::Backend::D3D11;
            if (std::strcmp(mode, "d3d12") == 0) return asg::RenderEngine::Backend::D3D12;
            if (std::strcmp(mode, "vk") == 0 || std::strcmp(mode, "vulkan") == 0)
                return asg::RenderEngine::Backend::Vulkan;
            if (std::strcmp(mode, "gl") == 0) return asg::RenderEngine::Backend::OpenGL;
        }
    }
    return asg::RenderEngine::Backend::Vulkan;
}

// ⚠️ **带值选项一律登记在此** —— 漏登记 ⇒ 它的**值**会被当成"最后一个非选项参数" = 模型路径
//（症状：`--stream 60` 静默失效，然后报 `failed to load '60'`）。这个坑已经踩过两次
//（v5 G3 的 `--env`、v6 `V6.4` 的 `--msaa` / `V6.3` `M1` 的 `--stream`）⇒ 改成查表，
// 新增带值选项**只改这一处**。`-q` / `--quad` 无值，不在此列。
constexpr const char* k_value_options[] = {
    "-m",     "--mode",     "--threads", "--msaa",
    "--env",  "--env-intensity", "--stream",
};

// 取命令行最后一个非选项参数作为模型路径（跳过各选项及其值）。
const char* parse_model(int argc, char* argv[])
{
    const char* result = nullptr;
    for (int i = 1; i < argc; ++i)
    {
        bool takes_value = false;
        for (const char* name : k_value_options)
        {
            if (std::strcmp(argv[i], name) == 0)
            {
                takes_value = true;
                break;
            }
        }
        if (takes_value)
        {
            ++i; // 连它的值一起跳过（如 `-m d3d12` / `--stream 60` / `--env sky.hdr`）
            continue;
        }
        if (std::strcmp(argv[i], "-q") == 0 || std::strcmp(argv[i], "--quad") == 0)
        {
            continue; // --quad 无参数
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

// --msaa N：采样数（v6 V6.4；默认 1 = 关闭）。只支持 1 / 4（对齐 `viewer` / `scene_diff`）：
// 其余值按 1 处理 —— 真正的"后端支不支持"由引擎的能力协商决定（不支持则回落并告警，
// 生效值打印在启动日志里）。
uint32_t parse_msaa(int argc, char* argv[])
{
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::strcmp(argv[i], "--msaa") == 0)
        {
            const int value = std::atoi(argv[i + 1]);
            return (value == 4) ? 4u : 1u;
        }
    }
    return 1u;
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
int run_quad(const asg::ref_ptr<asg::Camera>& camera, const asg::ref_ptr<asg::Node>& scene, int worker_threads,
             uint32_t msaa, const asg::ref_ptr<asg::Image>& environment, float env_intensity)
{
    struct WindowSlot
    {
        asg::RenderEngine::Backend backend;
        const char* title;
    };
    const WindowSlot slots[] = {
        {asg::RenderEngine::Backend::D3D11, "D3D11"},
        {asg::RenderEngine::Backend::D3D12, "D3D12"},
        {asg::RenderEngine::Backend::OpenGL, "OpenGL"},
        {asg::RenderEngine::Backend::Vulkan, "Vulkan"},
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
    windows.reserve(4);
    for (size_t i = 0; i < 4; ++i)
    {
        const std::string base_title = std::string("model_viewer [") + slots[i].title + "]";
        asg::WindowTraits traits;
        traits.width = k_content_w;
        traits.height = k_content_h;
        traits.backend = slots[i].backend;
        traits.title = base_title;
        traits.num_worker_threads = worker_threads; // E.1b：OpenGL 后端内部忽略
        traits.render_settings.sample_count = msaa; // v6 V6.4：四端同值（各自协商回落）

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

// ---------------------------------------------------------------------------
// v6 V6.3 M1（**方案 B = 肉眼载体**）：每 N 帧往共享场景里追加一个新资产。
//
// 定位（`docs/planning/mt_upload.md` §13）：本路径**不产数字** —— p99 / 峰值等只从
// `asg_verification/upload_stress`（方案 A = 数字真源）出；这里只回答"肉眼能不能看出在
// 流式加载"。⇒ 两份注入器**各写一份是刻意的**（示例仓不能依赖验证仓，共享代码无处安放）。
//
// 为什么挂在 FrameEvent 上：`Viewer::run()` 是**阻塞循环**，外部没有"每帧钩子"；而 FrameEvent
// 正是 asg 为"按帧推进"提供的唯一入口（Trackball 的惯性 / 视点缓动就靠它）。
// ⚠️ 本处理器**绝不置位 `handled`**：FrameEvent 还要喂给 Trackball 推进惯性，置位会短路掉
//    后续处理器 ⇒ 相机手感直接退化（一个"加个演示"的动作弄坏手感，是最典型的自伤）。
// ⚠️ 注入发生在 `handle_events` 阶段、**早于**本帧的场景遍历 ⇒ 新节点会在**本帧**被收集并
//    上行（这正是"能看见一次卡顿"的原因，也是本载体的意义）。
// ---------------------------------------------------------------------------
asg::ref_ptr<asg::Geometry> make_stream_asset(std::uint32_t id)
{
    const auto radius = 1.6f + 0.6f * static_cast<float>(id % 4);
    const float angle = static_cast<float>(id % 16) * 0.39269908f; // 2π/16
    const float y = 0.3f + 0.7f * static_cast<float>((id / 16) % 3);
    const asg::vec3 center{radius * std::cos(angle), y, radius * std::sin(angle)};
    const asg::vec3 half{0.3f, 0.3f, 0.3f};

    auto geometry = asg::create_box(asg::box{center - half, center + half});

    // 新贴图（新像素数组 ⇒ 新 `Image*` ⇒ 缓存必然未命中）。两色棋盘 + 随 id 变的色调
    // —— 目的是**肉眼一眼能看见**"又长出来一个"。
    constexpr std::uint32_t k_tex = 128;
    auto pixels = asg::Array2D<asg::ubvec4>::create(k_tex, k_tex);
    auto* dst = pixels->data();
    const auto r = static_cast<std::uint8_t>((id * 53u) % 200u);
    const auto g = static_cast<std::uint8_t>((id * 89u) % 220u);
    const auto b = static_cast<std::uint8_t>((id * 131u) % 190u);
    for (std::uint32_t py = 0; py < k_tex; ++py)
    {
        for (std::uint32_t px = 0; px < k_tex; ++px)
        {
            const bool on = ((px / 16) + (py / 16)) % 2 == 0;
            dst[static_cast<size_t>(py) * k_tex + px] =
                on ? asg::ubvec4{r, g, b, 255} : asg::ubvec4{255, 255, 255, 255};
        }
    }
    // format 沿用库内程序化纹理的口径（37 = VK_FORMAT_R8G8B8A8_UNORM）。
    auto image = asg::Image::create(pixels);
    image->format = 37;
    geometry->image = image;
    return geometry;
}

class StreamInjector : public asg::Inherit<asg::Visitor, StreamInjector>
{
public:
    StreamInjector(asg::ref_ptr<asg::Group> scene, int frames_per_asset)
        : scene_(std::move(scene)), frames_per_asset_(frames_per_asset)
    {
    }

    static asg::ref_ptr<StreamInjector> create(asg::ref_ptr<asg::Group> scene, int frames_per_asset)
    {
        return asg::ref_ptr<StreamInjector>(new StreamInjector(std::move(scene), frames_per_asset));
    }

    void apply(asg::FrameEvent& event) override
    {
        if (frames_per_asset_ <= 0 || !scene_)
        {
            return;
        }
        if (event.frame_count_ % static_cast<std::uint64_t>(frames_per_asset_) != 0)
        {
            return;
        }
        scene_->add_child(make_stream_asset(injected_));
        ++injected_;
        // 每 10 个留一条日志：让"确实在流式加载"可查（本载体不产数字，只留痕迹）。
        if (injected_ % 10u == 0u)
        {
            asg::info("[model_viewer] --stream: 已注入 {} 个新资产（每 {} 帧 1 个）", injected_,
                      frames_per_asset_);
        }
    }

    const char* class_name() const noexcept override { return "StreamInjector"; }

protected:
    ~StreamInjector() override = default;

private:
    asg::ref_ptr<asg::Group> scene_;
    int frames_per_asset_ = 0;
    std::uint32_t injected_ = 0;
};

} // namespace

int main(int argc, char* argv[])
{
    const char* model_path = parse_model(argc, argv);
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

    // 加载模型：只挂库内原生 **glTF** 读器（`GltfReaderWriter`）⇒ viewer 与库内测试**同一条读路径**。
    // 桥出局（2026-10-12）：数据桥（assimp，obj/fbx 等非 glTF 格式）已整体摘除。
    auto options = asg::Options::create(asg::GltfReaderWriter::create());
    auto result = asg::read(model_file, options);
    if (!result.is_ok())
    {
        asg::error("[model_viewer] failed to load '{}': {}", model_file.string(), result.status().to_string());
        return 1;
    }
    // result.value() 是 ref_ptr<Object>，向下转型为 Node。
    auto scene = result.value().cast<asg::Node>();
    if (!scene)
    {
        asg::error("[model_viewer] '{}' did not produce a scene node", model_file.string());
        return 1;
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

    // near/far 按模型尺度适配：过大模型不被远平面裁剪；near 若取 dist - radius 会
    // 恰好顶在初始视点到球面前点处，滚轮一放大相机往前移就被近平面削掉。故按
    // (dist - radius) 的 5% 取（≈1.08r*5%≈5.4%半径，已允许贴近模型观察；反深度
    // 投影下该近远比值精度足够），并以 0.1% 半径兜底避免模型过小时 near 过小。
    const float z_near = std::max((dist - radius) * 0.05f, radius * 0.001f);
    const float z_far = dist + radius * 2.0f;

    asg::info("[model_viewer] model AABB center=({:.2f},{:.2f},{:.2f}) size=({:.2f},{:.2f},{:.2f}) radius={:.2f} dist={:.2f}",
              center.x, center.y, center.z, size.x, size.y, size.z, radius, dist);

    auto camera = asg::Camera::create();
    camera->set_perspective(k_fov_y, k_aspect, z_near, z_far);
    camera->set_look_at(eye, center, asg::vec3{0.0f, 1.0f, 0.0f});

    // E.1b：worker 线程数（--threads N，默认 0 = 单线程现状）。
    const int worker_threads = parse_threads(argc, argv);
    // v6 V6.4：MSAA 采样数（--msaa N，默认 1 = 关闭）。
    const uint32_t msaa = parse_msaa(argc, argv);

    // v5 G3：`--env PATH`（HDR 环境图，**等距柱状 2:1**）+ `--env-intensity N`。
    // 环境图挂在环境光上，由 backend 首帧烘焙成 IBL 三张图（换图自动重烘）。加载失败不判失败：
    // 退化为程序生成的渐变天空（画面仍可用）。
    asg::ref_ptr<asg::Image> environment;
    float env_intensity = 0.1f; // 与 attach_default_lights 的既定默认一致（不带 --env 时画面不变）
    if (const char* value = find_option(argc, argv, "--env"))
    {
        environment = asg::read_hdr(asg::Path{value});
        if (environment)
        {
            asg::info("[model_viewer] environment '{}' loaded ({}x{})", value, environment->width(),
                      environment->height());
        }
        else
        {
            asg::warn("[model_viewer] --env '{}' could not be loaded; using procedural sky", value);
        }
    }
    if (const char* value = find_option(argc, argv, "--env-intensity"))
    {
        env_intensity = static_cast<float>(std::strtod(value, nullptr));
    }

    // v6 V6.3 M1（方案 B）：`--stream N` = 每 N 帧注入 1 个新资产（窗口 ~60fps ⇒ N=60 ≈ 每秒 1 个）。
    // ⚠️ 刻意**不用**"每秒 N 个"当单位：窗口帧率受 vsync / 负载影响，"每秒"不可复现；
    //    数字侧（upload_stress）那边离屏无 vsync，更没有"每秒"可言 ⇒ 两边统一用**帧数**。
    int stream_every_frames = 0;
    if (const char* value = find_option(argc, argv, "--stream"))
    {
        stream_every_frames = std::max(0, std::atoi(value));
    }

    // --quad：四后端 2×2 对比模式（不建 Viewer，直接多窗口共享场景/相机循环）。
    if (parse_quad(argc, argv))
    {
        // `--stream` 只在单窗口路径生效：四宫格会**同时**驱动 4 个引擎，而 GL 上多引擎常驻
        // 本就不受支持（troubleshooting/gl_backend.md §8.14）⇒ 显式报错，不静默忽略
        //（静默忽略会让人以为"流式加载没效果"，排查方向直接跑偏）。
        if (stream_every_frames > 0)
        {
            asg::error("[model_viewer] --stream 与 --quad 不能同时使用：本载体只在单窗口路径生效，"
                       "四宫格会同时驱动 4 个引擎（GL 上多引擎常驻不受支持）。见 "
                       "docs/planning/mt_upload.md §13");
            return 1;
        }
        return run_quad(camera, scene, worker_threads, msaa, environment, env_intensity);
    }

    // v6 V6.3 M1（方案 B）第一步：注入器只能往**容器**里 `add_child` ⇒ 模型根不是 `Group` 时
    // 先包一层。单 mesh 的 glTF（默认 `box.gltf` 就是）读出来直接是 `Geometry`，而 `Geometry`
    // 不持有子节点 ⇒ 不包的话 `--stream` 只能被静默忽略（已实际踩到）。
    // `Group` 自身无渲染状态 ⇒ 包一层**不改画面**（等价于恒等变换，与 `Transform` 的既有用法同）。
    if (stream_every_frames > 0 && dynamic_cast<asg::Group*>(scene.get()) == nullptr)
    {
        auto wrapper = asg::Group::create();
        wrapper->add_child(scene);
        scene = wrapper;
    }

    // Viewer：渲染后端由 -m 指定（默认 D3D12）。View 显式创建以挂 E.4 默认灯。
    auto viewer = asg::Viewer::create();
    viewer->window_traits().backend = parse_backend(argc, argv);
    viewer->window_traits().num_worker_threads = worker_threads;
    viewer->window_traits().render_settings.sample_count = msaa; // v6 V6.4（`--msaa N`）
    auto view = asg::View::create(camera, scene);
    // v5 G3：`--env` / `--env-intensity` 在此生效（四端同一条 IBL 路径）。
    attach_default_lights(*view, environment, env_intensity);
    viewer->set_view(view);

    viewer->add_event_handler(asg::CloseHandler::create());
    viewer->add_event_handler(asg::Trackball::create(camera));

    // v6 V6.3 M1（方案 B：肉眼载体）—— 数字只从 `asg_verification/upload_stress` 出。
    if (stream_every_frames > 0)
    {
        // ⚠️ 走到这里 `scene` **必是** `Group`（上面已按需包了一层）⇒ 用 `assert` 钉住这条
        // 不变量，而不是再写一个"静默忽略"的 else —— 静默忽略正是上面那个坑难查的原因。
        auto* root_group = dynamic_cast<asg::Group*>(scene.get());
        assert(root_group != nullptr);
        viewer->add_event_handler(
            StreamInjector::create(asg::ref_ptr<asg::Group>(root_group), stream_every_frames));
        asg::info("[model_viewer] --stream {}：每 {} 帧注入 1 个新资产（新几何 + 新贴图）",
                  stream_every_frames, stream_every_frames);
    }

    viewer->run();
    return 0;
}
