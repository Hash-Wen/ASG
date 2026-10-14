// ---------------------------------------------------------------------------
// 资源上行"看得见"的载体（v6 `V6.3`「多线程资源上行」的 `M1` = **可观测性先行**）
//
// 为什么需要它（`docs/planning/mt_upload.md` §0.5）：并行上传**没有任何画面差异** ——
// 收益是"消除卡帧"。⇒ **不许用截图 / 像素对拍当判据**；判据只能是**时间线与记账**，
// 而"时间线"必须先有个能出数的地方。本工具就是那个地方。
//
// 定位（§5.2 方案 A；`U5` = `A+B` 已定向）：**唯一的"数字真源"** ——
//   · p99 / 峰值 / 均值等**所有数字**只从本工具出；
//   · `model_viewer --stream`（方案 B）只做**肉眼载体**，不产数字（§13）。
//   ⚠️ 两个载体各写一份"注入器"是**刻意**的：`asg_examples` 不能依赖 `asg_verification`，
//      共享代码无处安放；靠"B 不产数字"把两套口径的冲突消掉。
//
// 干什么：每帧往共享场景里**追加 N 个全新资产**（新几何 + 新贴图）—— 指针全新 ⇒ 缓存必然
// 未命中 ⇒ 该帧真发生"CPU 准备 + GPU 创建"。逐帧读回 `RenderEngine::last_upload_ms()`
// 与自测的 `frame_ms`，打 ASCII 时间线；退出时打统计。
//
// 口径（§5.1，**与库内计时逐字对齐**，见 `asg_scene_graph/src/backend/upload_stats.h`）：
//   `upload_ms` = 本帧花在 **CPU 准备**（顶点交错打包 / mip 链 box filter）
//               + **GPU 创建**（`CreateBuffer` / `CreateTexture`）上的墙钟；缓存命中计 0。
//   `frame_ms`  = 本帧墙钟（含读回）。
//   ⚠️ 离屏走 `render_to_image`：它**必须**每帧调用（离屏没有 Present 代劳 `FinishFrame`，
//      不调用会让 Vulkan 动态堆只增不减 ⇒ `Space in dynamic heap is exhausted`，见
//      `render_engine.cpp` 的注释）。代价是**每帧读回是常量底噪**（含一次 GPU 同步），
//      故默认把离屏尺寸压到 640×360 —— 常量底噪不改变尖峰信号，但别让它盖过尖峰。
//   ⚠️ 场景**只增不减**（注入的资产不回收）⇒ `frame_ms` 的基线会随运行缓慢上移；这是刻意
//      的（真实流式加载也这样），但读 `frame_ms` 时要记住这一点。`upload_ms` 不受影响。
//
// ⚠️ `--stream` 的单位是**每帧 N 个**，不是 §5.2 写的"每秒 N 个"：离屏无 vsync，
//    "每秒"不可复现 ⇒ 无法当判据。`model_viewer --stream`（有窗口、~60fps）那边
//    才用"每 N 帧 1 个"的近似语义。
//
// 用法：
//   upload_stress -m d3d11|d3d12|gl|vk [--stream N] [--frames M] [--warmup W]
//                 [--size WxH] [--frame-timeline] [--expect clean=ok,zero-perturb=ok]
//
// 判据键：`clean=ok`（每帧都渲染成功）/ `injected=N`（注入总数相符）/
//         `zero-perturb=ok`（**仅 `--stream 0` 有意义**：预热后每帧 `upload_ms` 必须恒 0）。
// 退出码：0 = 自判通过且 `--expect` 全符；1 = 自判失败（渲染失败 / 参数错 / 零扰动不成立）；
//         2 = `--expect` 与实测不符。
// ---------------------------------------------------------------------------

// NOMINMAX / WIN32_LEAN_AND_MEAN：GLFW 头会引入 windows.h，其 min/max 宏会破坏
// std::min/std::max。**必须早于任何可能引入 windows.h 的头**（与 scene_diff 同款）。
#if defined(_WIN32)
#define NOMINMAX
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include <asg/app/camera.h>
#include <asg/app/view.h>
#include <asg/backend/render_engine.h>
#include <asg/core/array2d.h>
#include <asg/io/file_system.h> // exe 目录兜底：executable_file_path / file_exists（与 model_viewer 同款）
#include <asg/io/gltf_reader_writer.h> // `--model`：真实底场景走库内原生 glTF 读器
#include <asg/io/logger.h>
#include <asg/io/options.h>
#include <asg/io/path.h>
#include <asg/io/read.h>
#include <asg/maths/box.h>
#include <asg/maths/vec3.h>
#include <asg/maths/vec4.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/geometry_builder.h>
#include <asg/nodes/group.h>
#include <asg/state/image.h>
#include <asg/state/light.h>

#include <GLFW/glfw3.h>
#if defined(_WIN32)
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#endif

namespace
{

// 时间线粒度：`upload_ms` 超过它就画 `#`。取 0.01ms 是"明确非零"的量级 ——
// 零扰动判据要求 `--stream 0` 时**逐帧精确为 0**，故 0.01 足够把两者分开。
constexpr double k_upload_visible_ms = 0.01;

// 注入资产的规模：正方体半边长 / 贴图边长（后者可被 `--asset-tex N` 覆盖）。
// 默认 64 是"尽量小但要真实"—— 让"一次上行"落在可观测区间，不是压爆内存。要对齐
// `upload_probe` 的**上行探针口径**（256² RGBA8 + 全 mip 链）就传 `--asset-tex 256`。
// ⚠️ 仍留一处口径差：探针的几何是 **128KB 顶点缓冲**，本工具的注入几何只是 24 顶点正方体
//（见 `docs/verification/upload_probe.md`）⇒ 两者**不可逐项对照**，只可各自做"前后对比"。
constexpr float k_asset_half_size = 0.35f;
constexpr uint32_t k_default_asset_tex_size = 64;

// ASCII 时间线：一行多少帧（前缀 = 该行首帧的帧号）。
constexpr size_t k_line_chars = 80;

struct Options
{
    asg::RenderEngine::Backend backend = asg::RenderEngine::Backend::Vulkan;
    int stream = 0;   // 每帧注入的新资产数（0 = 不注入 = 零扰动基线）
    int frames = 600; // 总帧数
    int warmup = 60;  // 前 N 帧不计入统计（含首帧惰性初始化 / PSO 建立 / IBL 烘焙）
    int width = 640;
    int height = 360;
    uint32_t asset_tex = k_default_asset_tex_size; // 注入贴图边长（`--asset-tex N`）
    std::string model;                             // `--model <gltf>`：真实底场景（默认空 = 只用注入资产）
    bool frame_timeline = false;
    std::vector<std::pair<std::string, std::string>> expect;
};

const char* backend_tag(asg::RenderEngine::Backend backend)
{
    using Backend = asg::RenderEngine::Backend;
    switch (backend)
    {
    case Backend::D3D11: return "d3d11";
    case Backend::D3D12: return "d3d12";
    case Backend::OpenGL: return "gl";
    case Backend::Vulkan: return "vk";
    }
    return "?";
}

bool parse_backend(const char* value, asg::RenderEngine::Backend& out)
{
    using Backend = asg::RenderEngine::Backend;
    if (std::strcmp(value, "d3d11") == 0) { out = Backend::D3D11; return true; }
    if (std::strcmp(value, "d3d12") == 0) { out = Backend::D3D12; return true; }
    if (std::strcmp(value, "gl") == 0) { out = Backend::OpenGL; return true; }
    if (std::strcmp(value, "vk") == 0) { out = Backend::Vulkan; return true; }
    return false;
}

// 取"选项 + 紧跟的值"。**不能用来判"开关型选项"** —— 末位开关会取不到（见 has_flag）。
const char* find_option(int argc, char** argv, const char* name)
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

// 开关型选项的存在性判断（扫描全部 argv）。
bool has_flag(int argc, char** argv, const char* name)
{
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], name) == 0)
        {
            return true;
        }
    }
    return false;
}

void print_usage()
{
    std::printf("usage: upload_stress -m d3d11|d3d12|gl|vk [--stream N] [--frames M] [--warmup W]\n"
                "                     [--size WxH] [--model FILE.gltf] [--asset-tex N]\n"
                "                     [--frame-timeline]\n"
                "                     [--expect clean=ok,injected=480,zero-perturb=ok]\n"
                "\n"
                "  --stream N    每帧注入 N 个全新资产（新几何 + 新贴图；0 = 不注入 = 零扰动基线，默认 0）\n"
                "  --frames M    总帧数（默认 600）\n"
                "  --warmup W    前 W 帧不计入统计（默认 60）\n"
                "  --size WxH    离屏尺寸（默认 640x360；读回是常量底噪，故故意取小）\n"
                "  --model FILE  真实底场景（库内 glTF 读器；默认空 = 只用注入资产）。用来回答\n"
                "                \"同一把开关接到具体场景上会怎样\"；载入落在 --warmup 内，不破坏零扰动。\n"
                "  --asset-tex N 注入贴图边长（默认 64；对齐 upload_probe 的上行探针口径用 256）\n"
                "\n"
                "  退出码：0 = 自判通过且 --expect 全符；1 = 自判失败或参数/资产出错；2 = --expect 不符。\n");
}

// GL 后端必须有 GL context：用隐藏的 GLFW 窗口提供 HWND（DG 自己建 context）。
// 与 scene_diff / msaa_probe 同款（DG 无"无窗口建 GL 设备"API）。
GLFWwindow* create_hidden_window()
{
#if defined(_WIN32)
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* window = glfwCreateWindow(1, 1, "upload_stress-gl", nullptr, nullptr);
    if (window == nullptr)
    {
        asg::error("[upload_stress] failed to create hidden GLFW window (needed by OpenGL backend)");
    }
    return window;
#else
    asg::error("[upload_stress] OpenGL backend offscreen needs a native window; not implemented here");
    return nullptr;
#endif
}

#if defined(_WIN32)
void* window_handle_of(GLFWwindow* window)
{
    return window != nullptr ? static_cast<void*>(glfwGetWin32Window(window)) : nullptr;
}
#else
void* window_handle_of(GLFWwindow*)
{
    return nullptr;
}
#endif

// 注入用贴图：每张都**新建**（新像素数组 ⇒ 新 `Image*` ⇒ 缓存必然未命中）。
// 颜色按 id 变化只为可读性（本工具**不看画面**，颜色不影响计时）。
asg::ref_ptr<asg::Image> make_asset_image(uint32_t id, uint32_t tex_size)
{
    auto pixels = asg::Array2D<asg::ubvec4>::create(tex_size, tex_size);
    auto* dst = pixels->data();
    const auto r = static_cast<std::uint8_t>((id * 37u) % 200u);
    const auto g = static_cast<std::uint8_t>((id * 61u) % 220u);
    const auto b = static_cast<std::uint8_t>((id * 97u) % 190u);
    for (uint32_t y = 0; y < tex_size; ++y)
    {
        for (uint32_t x = 0; x < tex_size; ++x)
        {
            // 8 像素一格的两色棋盘：像素本身有结构（不是纯色），mip 链的 box filter 才有真实
            // 工作量 —— 纯色会让"CPU 准备"这一段偏轻。
            const bool on = ((x / 8) + (y / 8)) % 2 == 0;
            dst[static_cast<size_t>(y) * tex_size + x] =
                on ? asg::ubvec4{static_cast<std::uint8_t>(128 + r / 2), g, b, 255}
                   : asg::ubvec4{r, static_cast<std::uint8_t>(128 + g / 2), 255, 255};
        }
    }
    // format 沿用库内程序化纹理的口径（37 = VK_FORMAT_R8G8B8A8_UNORM，见 render_engine.cpp）。
    auto image = asg::Image::create(pixels);
    image->format = 37;
    return image;
}

// 注入用几何：把位置**烘进包围盒**（而不是套 MatrixTransform）—— 少一层节点，让"每帧新增
// 资产"的成本集中在几何/纹理上行本身，而不是场景图变换。
asg::ref_ptr<asg::Geometry> make_asset_geometry(uint32_t id, uint32_t tex_size)
{
    const auto radius = 2.4f + 0.35f * static_cast<float>(id % 5);
    const float angle = static_cast<float>(id % 32) * 0.19634954f; // 2π/32
    const float y = 0.45f + 0.55f * static_cast<float>((id / 32) % 4);
    const asg::vec3 center{radius * std::cos(angle), y, radius * std::sin(angle)};
    const asg::vec3 half{k_asset_half_size, k_asset_half_size, k_asset_half_size};

    auto geometry = asg::create_box(asg::box{center - half, center + half});
    // 走 Geometry 的隐式材质（image/sampler）：material 留空 ⇒ backend 回退到 image/sampler
    //（见 nodes/geometry.h 注释）。这样"新贴图"就是新 `Image*`，缓存键必然未命中。
    geometry->image = make_asset_image(id, tex_size);
    return geometry;
}

void attach_lights(asg::View& view)
{
    auto ambient = asg::AmbientLight::create();
    ambient->color = asg::vec3{1.0f, 1.0f, 1.0f};
    ambient->intensity = 0.25f;

    auto sun = asg::DirectionalLight::create();
    sun->color = asg::vec3{1.0f, 0.98f, 0.92f};
    sun->intensity = 1.1f;
    sun->direction = asg::normalize(asg::vec3{-0.4f, -1.0f, 0.3f});

    view.add_light(ambient);
    view.add_light(sun);
}

// 升序样本的 q 分位（q ∈ [0,1]）。样本量小（≤ 帧数），直接排序取即可。
double percentile(const std::vector<double>& sorted, double q)
{
    if (sorted.empty())
    {
        return 0.0;
    }
    const size_t index = static_cast<size_t>(q * static_cast<double>(sorted.size() - 1) + 0.5);
    return sorted[std::min(index, sorted.size() - 1)];
}

} // namespace

int main(int argc, char** argv)
{
    Options opts;
    const char* backend_value = find_option(argc, argv, "-m");
    if (backend_value == nullptr)
    {
        backend_value = find_option(argc, argv, "--mode");
    }
    if (backend_value == nullptr)
    {
        print_usage();
        return 1;
    }
    if (!parse_backend(backend_value, opts.backend))
    {
        asg::error("[upload_stress] unknown backend '{}' (d3d11/d3d12/gl/vk)", backend_value);
        return 1;
    }
    if (const char* value = find_option(argc, argv, "--stream")) { opts.stream = std::max(0, std::atoi(value)); }
    if (const char* value = find_option(argc, argv, "--frames")) { opts.frames = std::max(2, std::atoi(value)); }
    if (const char* value = find_option(argc, argv, "--warmup")) { opts.warmup = std::max(0, std::atoi(value)); }
    if (const char* value = find_option(argc, argv, "--size"))
    {
        int w = 0;
        int h = 0;
        if (std::sscanf(value, "%dx%d", &w, &h) == 2 && w > 0 && h > 0)
        {
            opts.width = w;
            opts.height = h;
        }
        else
        {
            asg::error("[upload_stress] --size expects WxH (got '{}')", value);
            return 1;
        }
    }
    if (const char* value = find_option(argc, argv, "--asset-tex"))
    {
        const int tex = std::atoi(value);
        if (tex < 8 || tex > 2048)
        {
            asg::error("[upload_stress] --asset-tex expects 8..2048 (got '{}')", value);
            return 1;
        }
        opts.asset_tex = static_cast<uint32_t>(tex);
    }
    if (const char* value = find_option(argc, argv, "--model"))
    {
        opts.model = value;
    }
    opts.frame_timeline = has_flag(argc, argv, "--frame-timeline");
    if (const char* value = find_option(argc, argv, "--expect"))
    {
        const std::string all(value);
        size_t begin = 0;
        for (;;)
        {
            const size_t comma = all.find(',', begin);
            const std::string item = all.substr(begin, comma == std::string::npos ? std::string::npos : comma - begin);
            const size_t eq = item.find('=');
            if (eq != std::string::npos && eq > 0)
            {
                opts.expect.emplace_back(item.substr(0, eq), item.substr(eq + 1));
            }
            if (comma == std::string::npos)
            {
                break;
            }
            begin = comma + 1;
        }
    }
    if (opts.warmup >= opts.frames)
    {
        asg::error("[upload_stress] --warmup({}) must be < --frames({})", opts.warmup, opts.frames);
        return 1;
    }

    const char* tag = backend_tag(opts.backend);

    // `--model`：可选的真实底场景（**默认关** = 只用注入资产）。
    // 为什么要有这一维：空 Group 的基线最干净，但**不具代表性**；"同一把开关接到具体场景上会
    // 怎样"需要真实资产当底（资产见 `asg_verification/assets/{ToyCar,FlightHelmet}`）。
    // ⚠️ 载入发生在第 0 帧、落在 `--warmup` 内 ⇒ **不破坏零扰动判据**（`--stream 0` 预热后仍恒 0）。
    // 放在这里（GLFW 之前）是为了失败时直接返回、不必回收隐藏窗口。
    asg::ref_ptr<asg::Node> base_model;
    if (!opts.model.empty())
    {
        asg::Path model_file(opts.model);
        const asg::Path exe_candidate = asg::file_path(asg::executable_file_path()) / asg::Path(opts.model);
        if (asg::file_exists(exe_candidate))
        {
            model_file = exe_candidate; // 相对路径先按 exe 目录解析（与 model_viewer 同款）
        }
        auto read_options = asg::Options::create(asg::GltfReaderWriter::create());
        auto result = asg::read(model_file, read_options);
        if (!result.is_ok())
        {
            asg::error("[upload_stress] --model '{}' failed to load: {}", model_file.string(),
                       result.status().to_string());
            return 1; // 失败即退出：静默降级成"空场景"会让后面的数字悄悄失去意义
        }
        base_model = result.value().cast<asg::Node>();
        if (!base_model)
        {
            asg::error("[upload_stress] --model '{}' did not produce a scene node", model_file.string());
            return 1;
        }
    }

    // GL 需要 GL context：glfwInit + 隐藏窗口必须在建引擎之前。
    const bool need_gl = opts.backend == asg::RenderEngine::Backend::OpenGL;
    GLFWwindow* gl_window = nullptr;
    if (need_gl)
    {
        if (glfwInit() != GLFW_TRUE)
        {
            asg::error("[upload_stress] glfwInit failed; OpenGL backend unavailable");
            return 1;
        }
        gl_window = create_hidden_window();
        if (gl_window == nullptr)
        {
            glfwTerminate();
            return 1;
        }
    }

    // ── 场景：一个 Group 当根，注入的资产（与可选的 `--model` 底场景）挂在它下面 ────
    auto scene = asg::Group::create();
    if (base_model)
    {
        scene->add_child(base_model);
    }

    // 固定相机（本工具不看画面、只看计时；但摆位要罩住注入区域，让场景更接近真实负载）。
    auto camera = asg::Camera::create();
    camera->set_perspective(1.0471976f, static_cast<float>(opts.width) / static_cast<float>(opts.height), 0.1f,
                            200.0f);
    camera->set_look_at(asg::vec3{0.0f, 2.4f, 8.0f}, asg::vec3{0.0f, 1.0f, 0.0f}, asg::vec3{0.0f, 1.0f, 0.0f});

    auto view = asg::View::create(camera, scene);
    attach_lights(*view);

    // ── 引擎：同一时刻只活一个（GL 上多引擎常驻本就不受支持，见
    //    troubleshooting/gl_backend.md §8.14；本工具本就是单引擎）──────────────────
    asg::RenderEngine engine(opts.backend);
    if (!engine.initialize_offscreen(opts.width, opts.height, window_handle_of(gl_window)))
    {
        asg::error("[upload_stress] {} initialize_offscreen({}x{}) failed", tag, opts.width, opts.height);
        if (gl_window != nullptr)
        {
            glfwDestroyWindow(gl_window);
            glfwTerminate();
        }
        return 1;
    }

    asg::info("[upload_stress][{}] frames={} warmup={} stream={} size={}x{} asset_tex={} model={}", tag,
              opts.frames, opts.warmup, opts.stream, opts.width, opts.height, opts.asset_tex,
              base_model ? opts.model : "-");

    // ── 主循环 ─────────────────────────────────────────────────────────────────
    std::vector<double> upload_samples;
    std::vector<double> frame_samples;
    upload_samples.reserve(static_cast<size_t>(opts.frames - opts.warmup));
    frame_samples.reserve(static_cast<size_t>(opts.frames - opts.warmup));

    std::string upload_line;
    uint32_t injected = 0;
    uint32_t render_failures = 0;
    uint32_t nonzero_after_warmup = 0; // 零扰动判据的反例计数
    double upload_peak = 0.0;
    double frame_peak = 0.0;

    for (int frame = 0; frame < opts.frames; ++frame)
    {
        // 注入发生在**渲染之前** ⇒ 新资产在本帧的预热/遍历里被创建（正是要测的那一帧）。
        for (int i = 0; i < opts.stream; ++i)
        {
            scene->add_child(make_asset_geometry(injected, opts.asset_tex));
            ++injected;
        }

        const auto frame_start = std::chrono::steady_clock::now();
        asg::ref_ptr<asg::Image> image = engine.render_to_image(view);
        const double frame_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - frame_start).count();
        const double upload_ms = engine.last_upload_ms();

        if (!image)
        {
            ++render_failures;
        }

        if (frame >= opts.warmup)
        {
            upload_samples.push_back(upload_ms);
            frame_samples.push_back(frame_ms);
            upload_peak = std::max(upload_peak, upload_ms);
            frame_peak = std::max(frame_peak, frame_ms);
            if (upload_ms != 0.0)
            {
                ++nonzero_after_warmup;
            }
            upload_line.push_back(upload_ms >= k_upload_visible_ms ? '#' : '.');
        }
    }

    if (gl_window != nullptr)
    {
        glfwDestroyWindow(gl_window);
        glfwTerminate();
    }

    // ── 统计与时间线 ───────────────────────────────────────────────────────────
    const auto count = static_cast<double>(upload_samples.size());
    double upload_sum = 0.0;
    double frame_sum = 0.0;
    for (const double value : upload_samples) { upload_sum += value; }
    for (const double value : frame_samples) { frame_sum += value; }

    std::vector<double> upload_sorted = upload_samples;
    std::sort(upload_sorted.begin(), upload_sorted.end());
    std::vector<double> frame_sorted = frame_samples;
    std::sort(frame_sorted.begin(), frame_sorted.end());

    const double upload_p50 = percentile(upload_sorted, 0.50);
    const double upload_p99 = percentile(upload_sorted, 0.99);
    const double frame_p50 = percentile(frame_sorted, 0.50);
    const double frame_p99 = percentile(frame_sorted, 0.99);

    asg::info("[upload_stress][{}] injected={} render_failures={} samples={}", tag, injected, render_failures,
              upload_samples.size());
    asg::info("[upload_stress][{}] upload_ms: p50={:.3f} p99={:.3f} peak={:.3f} mean={:.3f} frames_with_upload={}",
              tag, upload_p50, upload_p99, upload_peak, count > 0.0 ? upload_sum / count : 0.0,
              nonzero_after_warmup);
    asg::info("[upload_stress][{}] frame_ms : p50={:.3f} p99={:.3f} peak={:.3f} mean={:.3f}", tag, frame_p50,
              frame_p99, frame_peak, count > 0.0 ? frame_sum / count : 0.0);

    // 时间线（主视图 = upload_ms；副视图 = frame_ms，阈值取 p50 的 1.25 倍）。
    // 存在的理由（§5.1 判据 2）：数字表看不出"尖峰是被摊平的还是被挪走了"，时间线能一眼看出
    // 形状变化（`####` 变成 `#.#.#` 才算"分帧生效"）。
    asg::info("[upload_stress][{}] 时间线 upload_ms（1 字符/帧，# = >= {:.3f}ms）:", tag, k_upload_visible_ms);
    for (size_t i = 0; i < upload_line.size(); i += k_line_chars)
    {
        asg::info("[upload_stress] upload {:04d} {}", static_cast<int>(opts.warmup + i),
                  upload_line.substr(i, k_line_chars));
    }
    if (opts.frame_timeline && !frame_samples.empty())
    {
        const double frame_threshold = std::max(frame_p50 * 1.25, 0.001);
        asg::info("[upload_stress][{}] 时间线 frame_ms（# = >= {:.3f}ms，即 p50 的 1.25 倍）:", tag,
                  frame_threshold);
        for (size_t i = 0; i < frame_samples.size(); i += k_line_chars)
        {
            std::string line;
            const size_t stop = std::min(i + k_line_chars, frame_samples.size());
            for (size_t k = i; k < stop; ++k)
            {
                line.push_back(frame_samples[k] >= frame_threshold ? '#' : '.');
            }
            asg::info("[upload_stress] frame  {:04d} {}", static_cast<int>(opts.warmup + i), line);
        }
    }

    // ── 自判 + `--expect` ──────────────────────────────────────────────────────
    // 自判（不依赖 `--expect`）：渲染必须全程成功；**零扰动**也自判 —— 它是本工具唯一的
    // "构造性"结论（没有新资产就没有上行 ⇒ `upload_ms` 必须恒 0）。不为 0 说明计时口径错了，
    // 而不是"性能问题"，这种错必须红，不能靠 `--expect` 才被发现。
    bool self_ok = render_failures == 0;
    if (opts.stream == 0 && nonzero_after_warmup != 0)
    {
        asg::error("[upload_stress][{}] 零扰动不成立：--stream 0 却有 {} 帧 upload_ms != 0（计时口径错？）", tag,
                   nonzero_after_warmup);
        self_ok = false;
    }
    if (!self_ok)
    {
        return 1;
    }

    bool expect_ok = true;
    for (const auto& [key, value] : opts.expect)
    {
        bool matched = false;
        if (key == "clean")
        {
            matched = (value == "ok") && (render_failures == 0);
        }
        else if (key == "injected")
        {
            matched = (std::atoi(value.c_str()) == static_cast<int>(injected));
        }
        else if (key == "zero-perturb")
        {
            // 只对 `--stream 0` 有意义：`--stream > 0` 时这条判据本身不成立 ⇒ 报不符
            //（否则会变成"随手加个 --stream 也能过"的假绿）。
            matched = (value == "ok") && (opts.stream == 0) && (nonzero_after_warmup == 0);
        }
        else
        {
            asg::error("[upload_stress] unknown --expect key '{}'", key);
            matched = false;
        }

        asg::info("[upload_stress][{}] --expect {}={} -> {}", tag, key, value, matched ? "matched" : "UNMATCHED");
        if (!matched)
        {
            expect_ok = false;
        }
    }

    if (!opts.expect.empty() && !expect_ok)
    {
        return 2;
    }
    asg::info("[upload_stress][{}] pass", tag);
    return 0;
}
