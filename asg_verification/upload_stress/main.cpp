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
//                 [--size WxH] [--frame-timeline] [--release]
//                 [--expect clean=ok,zero-perturb=ok,keepalive=ok]
//
// 判据键：`clean=ok`（每帧都渲染成功）/ `injected=N`（注入总数相符）/
//         `zero-perturb=ok`（**仅 `--stream 0` 有意义**：预热后每帧 `upload_ms` 必须恒 0）/
//         `keepalive=ok`（**仅 `--release` 有意义**：见下）。
//
// v6 V6.3 M2（生命周期契约）的**悬垂用例**：`--release`（上游 release 模式，需 `--stream >= 1`）
// —— 每帧渲染后把注入资产的上游引用丢掉（缓存成为唯一持有者），并抽查"渲染后几何引用计数
// 严格增大" = 缓存确实持源对象强引用。缓存只存裸指针时这一条必红 ⇒ 判据有牙齿。
// 退出码：0 = 自判通过且 `--expect` 全符；1 = 自判失败（渲染失败 / 参数错 / 零扰动不成立 /
//         保活不成立）；2 = `--expect` 与实测不符。
// ---------------------------------------------------------------------------

// NOMINMAX / WIN32_LEAN_AND_MEAN：GLFW 头会引入 windows.h，其 min/max 宏会破坏
// std::min/std::max。**必须早于任何可能引入 windows.h 的头**（与 scene_diff 同款）。
#if defined(_WIN32)
#define NOMINMAX
#endif

#include <asg/config/argv_utf8.h> // v8：中文路径（argv 编码转换）
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include <asg/app/camera.h>
#include <asg/app/view.h>
#include <asg/backend/render_engine.h>
#include <asg/config/command_line.h>
#include <asg/config/settings.h>
#include <asg/core/array2d.h>
#include <asg/io/file_system.h> // exe 目录兜底：executable_file_path / file_exists（与 model_viewer 同款）
#include <asg/io/gltf_reader_writer.h> // `--model`：真实底场景走库内原生 glTF 读器
#include <asg/io/logger.h>
#include <asg/io/io_options.h>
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
#include <asg/state/render_settings.h>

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
    // v6 V6.3 M3a：CPU 准备的并行度（`--prep-workers N`；直接透传给 `RenderSettings::prep_workers`）。
    //   0 = 自动（默认，= 引擎解算的硬件并发数 − 1 上限 8）；1 = **串行基线**（A/B 对照用）；
    //   N = 强制 N。串行档不建池、不起线程 ⇒ 行为 = `M3a` 之前，是判据 `4` 的对照组。
    uint32_t prep_workers = 0;
    // v6 V6.3 M3b：分帧额度（`--budget N`；透传 `RenderSettings::upload_budget_per_frame`）。
    //   0 = 不限（默认，= 现状）；N = 每帧最多新建 N 个未命中资源，多出来的留到后续帧。
    // ⚠️ GL 路径**不支持**（显式忽略，见 `planning/mt_upload.md` §16）⇒ GL 上判据键用 `budget=ignored`。
    uint32_t budget = 0;
    // v6 V6.3 M2：**上游 release** 模式（悬垂用例）—— 每帧渲染后把注入资产的上游引用丢掉，
    // 于是"缓存成为唯一持有者"。M2 的保活契约要求缓存持源对象强引用，本模式把它变成可自判：
    // 渲染后抽查几何的引用计数必须**严格大于**渲染前（= 缓存确实拿住了一个强引用）。
    bool release = false;
    bool frame_timeline = false;
    // v6 V6.3 M3a：**收益判据的调度模式**（`--prep-bench`）。本进程当调度器：顺序启动两次自身
    //（`--prep-workers 1` = 串行档 / `0` = 自动档），各采 `upload_ms` 的 **p50**，比较后由
    // `--expect prep-speedup=<floor>` 判定。为什么这样实现见 `run_prep_bench_child()` 的注释。
    bool prep_bench = false;
    // v6 V6.3 M3b：**收益判据的调度模式**（`--budget-bench`）。同 `--prep-bench` 的套路 ——
    // 顺序跑两次自身（`--budget 0` = 不限档 / 本进程给的 `--budget N` = 限额档），
    // 比较 `upload_ms` 的 **peak**（`M3b` 要证明的正是"单帧尖刺被削平"）。
    bool budget_bench = false;
    std::vector<std::pair<std::string, std::string>> expect;
};

const char* backend_tag(asg::RenderEngine::Backend backend)
{
    using Backend = asg::RenderEngine::Backend;
    switch (backend)
    {
    case Backend::D3D12: return "d3d12";
    case Backend::OpenGL: return "gl";
    case Backend::Vulkan: return "vk";
    case Backend::WebGPU: return "webgpu";
    }
    return "?";
}

// 选项解析（`-m` / `--stream` / `--frames` / `--warmup` / `--size` / `--asset-tex` / `--prep-workers` /
// `--budget` / `--model` / `--expect` + 四个开关）已收口到库内 `config::CommandLine`
// （v6 `V6.16` `C3` 余项）：本工具不再自带 `parse_backend` / `find_option` / `has_flag`，读法见 `main`。
// ⚠️ 旧实现里 `find_option` 只认"选项 + 紧跟的值"、开关另写 `has_flag` 扫全表 —— 全套症状的源头就是
// "没有消费式解析"（见 `asg/config/command_line.h` 文件头）；`CommandLine` 的 `has()` 天然只管自己。

void print_usage()
{
    std::printf("usage: upload_stress -m d3d11|d3d12|gl|vk [--stream N] [--frames M] [--warmup W]\n"
                "                     [--size WxH] [--model FILE.gltf] [--asset-tex N]\n"
                "                     [--release] [--frame-timeline] [--budget-bench]\n"
                "                     [--budget N]\n"
                "                     [--expect clean=ok,injected=480,zero-perturb=ok,keepalive=ok,\n"
                "                               budget=ok,budget=ignored,deferred-at-least=N]\n"
                "\n"
                "  --stream N    每帧注入 N 个全新资产（新几何 + 新贴图；0 = 不注入 = 零扰动基线，默认 0）\n"
                "  --frames M    总帧数（默认 600）\n"
                "  --warmup W    前 W 帧不计入统计（默认 60）\n"
                "  --size WxH    离屏尺寸（默认 640x360；读回是常量底噪，故故意取小）\n"
                "  --model FILE  真实底场景（库内 glTF 读器；默认空 = 只用注入资产）。用来回答\n"
                "                \"同一把开关接到具体场景上会怎样\"；载入落在 --warmup 内，不破坏零扰动。\n"
                "  --asset-tex N 注入贴图边长（默认 64；对齐 upload_probe 的上行探针口径用 256）\n"
                "  --prep-workers N\n"
                "                CPU 准备的并行度（M3a；透传 RenderSettings::prep_workers）：\n"
                "                0 = 自动（默认，硬件并发数-1 上限 8）/ 1 = **串行基线**（A/B 对照）/ N = 强制 N\n"
                "  --budget N    分帧额度（M3b；透传 RenderSettings::upload_budget_per_frame）：每帧最多新建\n"
                "                N 个未命中资源（贴图 + 顶点缓冲），多出来的留到后续帧 —— 用来看单帧尖刺是否\n"
                "                被摊平。0 = 不限（默认，= 现状）。⚠️ GL 路径显式忽略该值（判据键 budget=ignored）\n"
                "  --release     上游 release 模式（悬垂用例；需 --stream >= 1）：每帧渲染后把注入资产的\n"
                "                上游引用丢掉，缓存成为唯一持有者；并抽查\"渲染后几何引用计数严格增大\"\n"
                "                = 缓存确实持源对象强引用（M2 保活契约）。判据键：keepalive=ok\n"
                "  --prep-bench  收益判据（v6 V6.3 M3a；需 --stream >= 1）：顺序跑两次自身（串行档 /\n"
                "                自动并行档各一次），比较 upload_ms 的 p50 并打印 speedup。两次是同一台机器\n"
                "                相邻执行，实测 p50 的 run-to-run 抖动 ±3%，远小于要判的 1.5x 差距。\n"
                "                判据键：prep-speedup=<下限>\n"
                "  --budget-bench 收益判据（v6 V6.3 M3b；需 --stream >= 1 且 --budget >= 1）：顺序跑两次自身\n"
                "                （不限档 --budget 0 / 限额档 = 本进程的 --budget N），比较 upload_ms 的 **p50**\n"
                "                （peak 抖动可达 4 倍，只打印不判）。判据键：budget-speedup=<下限>\n"
                "\n"
                "  判据键：budget=ok（额度生效：有资源被挡住且有 draw 因此被跳过；仅非 GL 端可能成立）/\n"
                "          budget=ignored（额度被后端显式忽略 = GL）/ deferred-at-least=N（被挡住的资源总数下限，\n"
                "          只统计 --warmup 之后的帧）/ budget-speedup=<下限>（见 --budget-bench）\n"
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

// 一档的采样结果（v6 V6.3 M3a）。
// 为什么要两个统计量：**现代三端**每帧都在准备新贴图（帧帧有上行）⇒ 收益落在 `p50`；
// **GL 端**走 `TextureBank`，只在 dirty 时重建**整个** array —— 绝大多数帧 `upload_ms ≈ 0`，
// p50 恒在 1.5 ms 附近，重建那一帧的 600 ms 只体现在 `peak`。⇒ 判据键分两个：
// `prep-speedup`（p50 比）/ `prep-speedup-peak`（peak 比）。
struct PrepBenchSample
{
    double p50 = -1.0;
    double peak = -1.0;
};

// ── v6 V6.3 M3a：`--prep-bench` 的子进程跑法 ─────────────────────────────────
// 起一个自身的子进程跑**一档**（串行 / 自动并行），回读它的 `upload_ms` **p50**。
//
// 为什么用"再起子进程"而不是"同进程跑两遍"：后者要把 main 里
// `场景 + 视图 + 引擎 + 主循环 + 统计` 整段（~250 行，且与判据变量耦合）抽成函数；而子进程
// 每条都是一次**干净**的设备 + 空缓存运行（不继承上一档的几何/贴图/SRB 缓存 —— 那会让第二档
// 的数字失去可比性），代价只是几十毫秒的进程启动。两次相邻执行 ⇒ 环境噪声基本共模。
//
// 命令行组装：原样转发**本进程收到的参数**，但**剔除**
//   - `--prep-bench` / `--budget-bench`（防递归）、
//   - `--expect`（判据由父进程做；且子进程不认 `prep-speedup` / `budget-peak-speedup` 键）、
//   - `--prep-workers` / `--budget`（档位由本函数经 `override_args` 指定）。
// 子进程固定带 `--expect clean=ok`：渲染失败必须在子进程里就红，否则 p50 会来自残缺样本。
//
// ⚠️ **转发的是 `main` 开头的快照**（`forwarded_args`），**不是** `argv`：`config::CommandLine`
// 是**消费式**的（命中的选项已被移出 `argv`）⇒ 拿消费后的 `argv` 转发等于"什么都不转发"，
// 子进程报告缺 `-m`、直接 `print_usage` 退出（`C3` 收口时实测踩到，见 `gpu_upload_stress_prep_*`）。
//
// 返回 = 该档的 p50 / peak（ms）；子进程失败 / 采不到样本 ⇒ 负值（调用方判红）。
// ⚠️ 本函数被**两个**判据共用（`M3a` 的 `--prep-bench` 与 `M3b` 的 `--budget-bench`）——
// 差异只在"由谁指定档位"：前者换 `--prep-workers`，后者换 `--budget`。故档位以 `override_args`
// 传入、并把两族选项都从命令行里剔除（否则父进程的 `--budget` 会被带进 `--prep-bench` 的子进程，
// 反之亦然 —— 两个判据的口径会互相污染）。
PrepBenchSample run_bench_child(const std::vector<std::string>& forwarded_args, const char* tag,
                                const char* label, const std::string& override_args)
{
    std::string cmd = "\"" + asg::executable_file_path().string() + "\"";
    for (size_t i = 0; i < forwarded_args.size(); ++i)
    {
        const std::string arg = forwarded_args[i];
        if (arg == "--prep-bench" || arg == "--budget-bench")
        {
            continue;
        }
        if (arg == "--prep-workers" || arg == "--budget" || arg == "--expect")
        {
            ++i; // 连带跳过它的值
            continue;
        }
        cmd += " ";
        cmd += arg;
    }
    cmd += " " + override_args;
    cmd += " --expect clean=ok";

    asg::info("[upload_stress][{}] {} child: {}", tag, label, override_args);
    FILE* pipe = _popen(cmd.c_str(), "r");
    if (pipe == nullptr)
    {
        asg::error("[upload_stress][{}] {}: failed to spawn child ('{}')", tag, label, cmd);
        return PrepBenchSample{};
    }

    static const std::string k_p50_key = "upload_ms: p50=";
    static const std::string k_peak_key = "peak=";
    PrepBenchSample sample;
    char buffer[4096];
    while (std::fgets(buffer, sizeof(buffer), pipe) != nullptr)
    {
        const std::string line(buffer);
        const size_t at = line.find(k_p50_key);
        if (at != std::string::npos)
        {
            sample.p50 = std::atof(line.c_str() + at + k_p50_key.size());
            const size_t peak_at = line.find(k_peak_key, at);
            if (peak_at != std::string::npos)
            {
                sample.peak = std::atof(line.c_str() + peak_at + k_peak_key.size());
            }
        }
        // 原样转发子进程输出：门禁失败时 `--output-on-failure` 要能看到两档的完整日志。
        std::fputs(buffer, stdout);
    }
    const int rc = _pclose(pipe);
    if (rc != 0)
    {
        asg::error("[upload_stress][{}] {}: child ({}) 退出码 {}", tag, label, override_args, rc);
        return PrepBenchSample{};
    }
    if (sample.p50 <= 0.0 || sample.peak <= 0.0)
    {
        asg::error("[upload_stress][{}] {}: child ({}) 没采到 upload_ms 样本（--stream >= 1 才有上行）",
                   tag, label, override_args);
        return PrepBenchSample{};
    }
    return sample;
}

// 取中位（就地排序）。
// 为什么是"中位"而不是"平均"：平均会被单次离群值拉偏（GL 的 per-run peak 在 403~660 ms 之间摆动），
// 中位只要求大多数轮次正常 —— 而这正是偶发红的成因（一对倒霉样本撞在一起）。
double median_of(std::vector<double>& values)
{
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

// **交错跑两档 + 各取中位**（`M3a` 的 GL `peak` 判据实测偶发红 ⇒ 这是它的处置，见
// `planning/mt_upload.md` §16.5）。为什么**交错**（A,B,A,B,A,B）而不只是"各跑 N 轮再比"：
// 两档是**先后**测的，机器状态若在测量窗口之间漂移（热降频 / 他进程），比值就被直接污染 ——
// 交错让漂移摊到两档上、再被中位吃掉。⚠️ **不是**下调阈值：下调只会把判据变成摆设（同 p99 的教训）。
std::pair<PrepBenchSample, PrepBenchSample> run_bench_child_pair(const std::vector<std::string>& forwarded_args,
                                                                 const char* tag, const char* label,
                                                                 const std::string& args_a,
                                                                 const std::string& args_b, int rounds)
{
    std::vector<double> a_p50s;
    std::vector<double> a_peaks;
    std::vector<double> b_p50s;
    std::vector<double> b_peaks;
    for (int i = 0; i < rounds; ++i)
    {
        const PrepBenchSample a = run_bench_child(forwarded_args, tag, label, args_a);
        if (a.p50 <= 0.0)
        {
            return {PrepBenchSample{}, PrepBenchSample{}}; // 任一轮失败 ⇒ 整体判红
        }
        const PrepBenchSample b = run_bench_child(forwarded_args, tag, label, args_b);
        if (b.p50 <= 0.0)
        {
            return {PrepBenchSample{}, PrepBenchSample{}};
        }
        a_p50s.push_back(a.p50);
        a_peaks.push_back(a.peak);
        b_p50s.push_back(b.p50);
        b_peaks.push_back(b.peak);
    }
    return {PrepBenchSample{median_of(a_p50s), median_of(a_peaks)},
            PrepBenchSample{median_of(b_p50s), median_of(b_peaks)}};
}

// （单档取中位的入口不需要单独留着：bench 判据一律用上面的**交错**版 —— 少一条没人走的路径。）

} // namespace

int main(int argc, char** argv)
{
    // Windows 上 argv 是系统 ANSI（中文即 GBK）⇒ 中文路径会在此处损坏；转 UTF-8 才能读。
    asg::config::ArgvUtf8 utf8_args(argc, argv);
    argc = utf8_args.argc();
    argv = utf8_args.argv();
    // ⚠️ **必须在建 `CommandLine` 之前快照原始参数**：`--prep-bench` / `--budget-bench` 要**原样
    // 转发**本进程的命令行给子进程，而 `CommandLine` 是消费式（读过的选项已从 `argv` 移除）⇒
    // 消费后转发等于什么都不转发，子进程会因缺 `-m` 直接打用法退出。
    const std::vector<std::string> forwarded_args(argv + 1, argv + argc);

    // 命令行（消费式；v6 `V6.16` `C3` 余项）：**先读完所有选项**（本工具无位置参数）。
    // 逐项 fallback 一律取 `Options` 的**成员现值** ⇒ "没给这项" = "保持默认"，与旧 `find_option`
    // 的"命中才覆盖"同口径；差异只在**给了但非法**时：旧 `atoi` 静默给 0，现在 `warn` + 保持现值。
    asg::CommandLine command_line(&argc, argv);

    // `-m` 是**必填**（旧实现缺了就打用法），且 token 认不出**必须报错退出** —— 这里不用
    // "默认后端"兜：静默回落会让"跑错后端"看起来像"跑通了"。
    const auto backend_value = command_line.value({"-m", "--mode"});
    if (!backend_value)
    {
        print_usage();
        return 1;
    }
    const auto backend = asg::backend_from_name(*backend_value);
    if (!backend)
    {
        asg::error("[upload_stress] unknown backend '{}' (d3d11/d3d12/gl/vk)", *backend_value);
        return 1;
    }

    Options opts;
    opts.backend = *backend;
    opts.stream = static_cast<int>(std::max(command_line.value(opts.stream, {"--stream"}), std::int64_t{0}));
    opts.frames = static_cast<int>(std::max(command_line.value(opts.frames, {"--frames"}), std::int64_t{2}));
    opts.warmup = static_cast<int>(std::max(command_line.value(opts.warmup, {"--warmup"}), std::int64_t{0}));
    if (const auto value = command_line.value({"--size"}))
    {
        int w = 0;
        int h = 0;
        if (std::sscanf(value->c_str(), "%dx%d", &w, &h) == 2 && w > 0 && h > 0)
        {
            opts.width = w;
            opts.height = h;
        }
        else
        {
            asg::error("[upload_stress] --size expects WxH (got '{}')", *value);
            return 1;
        }
    }
    if (const auto value = command_line.value({"--asset-tex"}))
    {
        const int tex = std::atoi(value->c_str());
        if (tex < 8 || tex > 2048)
        {
            asg::error("[upload_stress] --asset-tex expects 8..2048 (got '{}')", *value);
            return 1;
        }
        opts.asset_tex = static_cast<uint32_t>(tex);
    }
    if (const auto value = command_line.value({"--prep-workers"}))
    {
        const int workers = std::atoi(value->c_str());
        if (workers < 0 || workers > 64)
        {
            asg::error("[upload_stress] --prep-workers expects 0..64 (got '{}')", *value);
            return 1;
        }
        opts.prep_workers = static_cast<uint32_t>(workers);
    }
    if (const auto value = command_line.value({"--budget"}))
    {
        const int budget = std::atoi(value->c_str());
        if (budget < 0 || budget > 4096)
        {
            asg::error("[upload_stress] --budget expects 0..4096 (got '{}')", *value);
            return 1;
        }
        opts.budget = static_cast<uint32_t>(budget);
    }
    if (const auto value = command_line.value({"--model"}))
    {
        opts.model = *value;
    }
    opts.release = command_line.has({"--release"});
    opts.frame_timeline = command_line.has({"--frame-timeline"});
    opts.prep_bench = command_line.has({"--prep-bench"});
    opts.budget_bench = command_line.has({"--budget-bench"});
    if (const auto value = command_line.value({"--expect"}))
    {
        const std::string all(*value);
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
    if (opts.release && opts.stream <= 0)
    {
        asg::error("[upload_stress] --release 需要 --stream >= 1（没有上游资产可释放，判据不成立）");
        return 1;
    }

    const char* tag = backend_tag(opts.backend);

    // ── `--prep-bench`（v6 V6.3 M3a 收益判据）：本进程只当**调度器**，跑完两档就返回 ──────────
    // 判据键 `prep-speedup=<下限>`：比值 = 串行档 p50 / 自动并行档 p50。
    // 为什么用 p50 而不是 p99：实测本机 p99 在**串行档自己**就从 1.7 跳到 8.9 ms（5 倍噪声），
    // 而 p50 的 run-to-run 抖动只有 ±3% —— 判据必须用能稳定复现的那个统计量。
    // ⚠️ **判 `peak` 时两档交替各跑 3 轮取中位**（`C87`）：GL 判的是 `peak`，而 per-run peak 在
    // 403~660 ms 之间摆动，单轮跑出过偶发红（0.961x，2026-10-14）⇒ 见 `run_bench_child_pair`。
    // 判 `p50`（现代三端，抖动 ±3%）不设额外轮数。
    if (opts.prep_bench)
    {
        if (opts.stream <= 0)
        {
            asg::error("[upload_stress] --prep-bench 需要 --stream >= 1（没有上行就没有可比的 upload_ms）");
            return 1;
        }
        if (opts.release)
        {
            asg::error("[upload_stress] --prep-bench 与 --release 互斥（后者每帧换场景，统计口径不同）");
            return 1;
        }
        // 轮数按**判哪个统计量**定（见上面的说明）：判 `peak`（GL）才需要多轮取中位；判 `p50` 的档
        // 实测 run-to-run 抖动只有 ±3% ⇒ 1 轮足够，不必为此多付 2/3 的门禁时间。
        const bool judges_peak =
            std::any_of(opts.expect.begin(), opts.expect.end(),
                        [](const std::pair<std::string, std::string>& one) {
                            return one.first == "prep-speedup-peak";
                        });
        const int k_prep_bench_rounds = judges_peak ? 3 : 1;
        const auto [serial, parallel] = run_bench_child_pair(forwarded_args, tag, "prep-bench", "--prep-workers 1",
                                                             "--prep-workers 0", k_prep_bench_rounds);
        if (serial.p50 <= 0.0 || parallel.p50 <= 0.0)
        {
            return 1;
        }
        const double speedup = serial.p50 / parallel.p50;
        const double speedup_peak = serial.peak / parallel.peak;
        asg::info("[upload_stress][{}] prep-bench: p50 {:.3f} -> {:.3f} ms ({:.3f}x) / peak {:.3f} -> {:.3f} ms "
                  "({:.3f}x) [交替各 {} 轮取中位]",
                  tag, serial.p50, parallel.p50, speedup, serial.peak, parallel.peak, speedup_peak,
                  k_prep_bench_rounds);

        // 判据：只认 `prep-speedup`（p50 比）与 `prep-speedup-peak`（peak 比）两个键 —— 现代三端
        // 判前者、GL 判后者；其余键走非 bench 模式的自判（见下方 `--expect` 段）。
        bool bench_ok = true;
        bool any_key = false;
        for (const auto& [key, value] : opts.expect)
        {
            double actual = 0.0;
            if (key == "prep-speedup")
            {
                actual = speedup;
            }
            else if (key == "prep-speedup-peak")
            {
                actual = speedup_peak;
            }
            else
            {
                continue;
            }
            any_key = true;
            const bool matched = actual >= std::atof(value.c_str());
            asg::info("[upload_stress][{}] --expect {}={} (actual {:.3f}x) -> {}", tag, key, value, actual,
                      matched ? "matched" : "UNMATCHED");
            bench_ok = bench_ok && matched;
        }
        if (!any_key)
        {
            // 没给判据键就不是门禁（只是想看点数字）⇒ 不当失败，但日志里说清。
            asg::info("[upload_stress][{}] prep-bench: 未给 prep-speedup / prep-speedup-peak 判据键，仅打印数字",
                      tag);
        }
        return bench_ok ? 0 : 2;
    }

    // ── `--budget-bench`（v6 V6.3 M3b 收益判据）：本进程只当**调度器**，跑完两档就返回 ──────────
    // 判据键 `budget-speedup=<下限>`：比值 = **不限档**（`--budget 0`）的 `upload_ms` **p50** /
    // **限额档**（本进程给的 `--budget N`）的 p50。
    //
    // ⚠️ 判 **p50** 而**不**判 peak —— 这是本项开工时实测撞回来的一条（与 `M3a` 对 `p99` 的结论同源）：
    // peak 是"一帧的极值"，run-to-run 抖动可达 **4 倍**（实测同参数三次：1.515x / 2.754x / 6.223x
    // @`--budget 2`），拿它当门槛只会得到一条偶发红的判据。而 p50 稳定在 **4~6x**（不限档 ~6.4~7.0 ms
    // → 限额档 ~1.1~1.6 ms，抖动 ±10%）：`--stream 20` 下帧帧都有上行，限额档把它**确定性地**除以
    // 约 `N` 倍，故 p50 才是"额度确实在摊"的稳定刻度。⇒ peak / 时间线只作**记录**（§5.3 `4` 的
    // "尖刺被削平"由人读时间线看形状），机器判的是 p50。
    if (opts.budget_bench)
    {
        if (opts.stream <= 0)
        {
            asg::error("[upload_stress] --budget-bench 需要 --stream >= 1（没有上行就没有可比的 upload_ms）");
            return 1;
        }
        if (opts.budget == 0)
        {
            asg::error("[upload_stress] --budget-bench 需要 --budget N（N >= 1）：限额档 = 本进程的参数");
            return 1;
        }
        if (opts.release)
        {
            asg::error("[upload_stress] --budget-bench 与 --release 互斥（后者每帧换场景，统计口径不同）");
            return 1;
        }
        const PrepBenchSample unlimited = run_bench_child(forwarded_args, tag, "budget-bench", "--budget 0");
        if (unlimited.peak <= 0.0)
        {
            return 1;
        }
        const PrepBenchSample limited =
            run_bench_child(forwarded_args, tag, "budget-bench", "--budget " + std::to_string(opts.budget));
        if (limited.peak <= 0.0)
        {
            return 1;
        }
        const double speedup = unlimited.p50 / limited.p50;
        const double peak_speedup = unlimited.peak / limited.peak;
        asg::info("[upload_stress][{}] budget-bench: p50 {:.3f} -> {:.3f} ms ({:.3f}x) / "
                  "peak {:.3f} -> {:.3f} ms ({:.3f}x，仅记录不判，见本段的抖动说明)",
                  tag, unlimited.p50, limited.p50, speedup, unlimited.peak, limited.peak, peak_speedup);

        bool bench_ok = true;
        bool any_key = false;
        for (const auto& [key, value] : opts.expect)
        {
            if (key != "budget-speedup")
            {
                continue;
            }
            any_key = true;
            const bool matched = speedup >= std::atof(value.c_str());
            asg::info("[upload_stress][{}] --expect {}={} (actual {:.3f}x) -> {}", tag, key, value, speedup,
                      matched ? "matched" : "UNMATCHED");
            bench_ok = bench_ok && matched;
        }
        if (!any_key)
        {
            asg::info("[upload_stress][{}] budget-bench: 未给 budget-speedup 判据键，仅打印数字", tag);
        }
        return bench_ok ? 0 : 2;
    }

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
        auto read_options = asg::IoOptions::create(asg::GltfReaderWriter::create());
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

    // ── 相机：两模式共用（`--release` 每帧换新 scene/view，但相机复用）────────────────
    // 固定相机（本工具不看画面、只看计时；但摆位要罩住注入区域，让场景更接近真实负载）。
    auto camera = asg::Camera::create();
    camera->set_perspective(1.0471976f, static_cast<float>(opts.width) / static_cast<float>(opts.height), 0.1f,
                            200.0f);
    camera->set_look_at(asg::vec3{0.0f, 2.4f, 8.0f}, asg::vec3{0.0f, 1.0f, 0.0f}, asg::vec3{0.0f, 1.0f, 0.0f});

    // ── 场景：一个 Group 当根，注入的资产（与可选的 `--model` 底场景）挂在它下面 ────
    // 非 `--release`：**一个场景持续累积**（"场景只增不减"的既有口径，见文件头）。
    // `--release`：每帧在循环内换新顶层场景 ⇒ 旧场景随局部引用释放 ⇒ **上游 release**
    //（`Group` 没有 remove_child API，换新是当前唯一能"丢上游"的方式）。
    asg::ref_ptr<asg::Group> scene;
    asg::ref_ptr<asg::View> view;
    if (!opts.release)
    {
        scene = asg::Group::create();
        if (base_model)
        {
            scene->add_child(base_model);
        }
        view = asg::View::create(camera, scene);
        attach_lights(*view);
    }

    // ── 引擎：同一时刻只活一个（GL 上多引擎常驻本就不受支持，见
    //    troubleshooting/gl_backend.md §8.14；本工具本就是单引擎）──────────────────
    asg::RenderEngine engine(opts.backend);
    // v6 V6.16（X6）：设置走配置链的 `"render"` 段（`Settings::set` = 整段替换该层）。
    auto render_settings = asg::Settings::create();
    render_settings->set(asg::RenderSettings{
        .prep_workers = static_cast<uint32_t>(opts.prep_workers), // 未传 = 0 = 自动（M3a 的收益默认生效）
        .upload_budget_per_frame = static_cast<uint32_t>(opts.budget), // 未传 = 0 = 不限（M3b 的零扰动基线）
    });
    if (!engine.initialize_offscreen(opts.width, opts.height, window_handle_of(gl_window), /*num_worker_threads=*/0,
                                    render_settings))
    {
        asg::error("[upload_stress] {} initialize_offscreen({}x{}) failed", tag, opts.width, opts.height);
        if (gl_window != nullptr)
        {
            glfwDestroyWindow(gl_window);
            glfwTerminate();
        }
        return 1;
    }

    asg::info("[upload_stress][{}] frames={} warmup={} stream={} size={}x{} asset_tex={} prep_workers={} "
              "budget={} model={}",
              tag, opts.frames, opts.warmup, opts.stream, opts.width, opts.height, opts.asset_tex,
              opts.prep_workers == 0 ? -1 : static_cast<int>(opts.prep_workers), opts.budget,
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
    uint32_t keepalive_probes = 0;     // `--release`：抽查次数（缓存保活判据的分母）
    uint32_t keepalive_failures = 0;   // `--release`：保活不成立的次数
    double upload_peak = 0.0;
    double frame_peak = 0.0;
    // v6 V6.3 M3b：分帧额度的两个累计量（只统计 `--warmup` 之后的帧，口径与 upload_ms 一致）。
    uint64_t deferred_total = 0;      // 被额度挡住、留到后续帧的资源数（贴图 + 顶点缓冲）
    uint64_t skipped_total = 0;       // 被跳过的 draw 数
    uint32_t frames_with_deferred = 0; // 有资源被挡住的帧数（"摊到了多少帧"）

    for (int frame = 0; frame < opts.frames; ++frame)
    {
        // `--release`：换新顶层场景 ⇒ 上一帧资产的上游引用在此释放（缓存成为唯一持有者）。
        asg::ref_ptr<asg::Geometry> probe; // 本帧抽查对象（本地持有 ⇒ 既是"上游持有"也能读引用计数）
        if (opts.release)
        {
            scene = asg::Group::create();
            if (base_model)
            {
                scene->add_child(base_model);
            }
            view = asg::View::create(camera, scene);
            attach_lights(*view);
        }

        // 注入发生在**渲染之前** ⇒ 新资产在本帧的预热/遍历里被创建（正是要测的那一帧）。
        for (int i = 0; i < opts.stream; ++i)
        {
            asg::ref_ptr<asg::Geometry> geometry = make_asset_geometry(injected, opts.asset_tex);
            scene->add_child(geometry);
            if (opts.release && i == 0)
            {
                probe = geometry; // 抽查对象（本地引用使"上游"确实持有它）
            }
            ++injected;
        }
        // 渲染前的引用计数：此刻持有者 = 本地 `probe` + 场景（`geometry` 局部引用已随循环体结束释放）。
        const size_t probe_refs_before = probe ? probe->reference_count() : 0;

        const auto frame_start = std::chrono::steady_clock::now();
        asg::ref_ptr<asg::Image> image = engine.render_to_image(view);
        const double frame_ms =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - frame_start).count();
        const double upload_ms = engine.last_upload_ms();
        // v6 V6.3 M3b：本帧被分帧额度挡住的资源数 / 被跳过的 draw 数（口径与 upload_ms 同帧边界）。
        const uint64_t deferred = engine.last_deferred_uploads();
        const uint64_t skipped = engine.last_skipped_draws();

        if (!image)
        {
            ++render_failures;
        }

        // `--release` 保活抽查（v6 V6.3 M2）：渲染把几何喂进缓存 ⇒ 缓存必须**持源对象强引用**
        // ⇒ 计数严格增大（多出来的那个引用就是缓存拿的）。不增 = 缓存只存裸指针 = 悬垂风险，
        // 这里直接判失败（自判，不靠 `--expect`）。
        if (opts.release && probe)
        {
            ++keepalive_probes;
            const size_t probe_refs_after = probe->reference_count();
            if (probe_refs_after <= probe_refs_before)
            {
                ++keepalive_failures;
                asg::error("[upload_stress][{}] 保活不成立（frame {}）：渲染后 Geometry 引用计数未增 "
                           "({} -> {}) —— 缓存未持源对象强引用，上游 release 后即悬垂",
                           tag, frame, probe_refs_before, probe_refs_after);
            }
            probe.reset(); // 丢掉抽查引用；场景引用在下一帧换场景时释放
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
            deferred_total += deferred;
            skipped_total += skipped;
            if (deferred != 0)
            {
                ++frames_with_deferred;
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
    if (opts.release)
    {
        // 上游 release 模式：released = 每帧注入的资产都在下次换场景时被上游释放（= injected）。
        asg::info("[upload_stress][{}] release: released={} keepalive_probes={} keepalive_failures={}", tag,
                  injected, keepalive_probes, keepalive_failures);
    }
    asg::info("[upload_stress][{}] upload_ms: p50={:.3f} p99={:.3f} peak={:.3f} mean={:.3f} frames_with_upload={}",
              tag, upload_p50, upload_p99, upload_peak, count > 0.0 ? upload_sum / count : 0.0,
              nonzero_after_warmup);
    asg::info("[upload_stress][{}] frame_ms : p50={:.3f} p99={:.3f} peak={:.3f} mean={:.3f}", tag, frame_p50,
              frame_p99, frame_peak, count > 0.0 ? frame_sum / count : 0.0);
    // v6 V6.3 M3b：分帧额度的读数（**不是**性能数字，而是"额度咬没咬住"的判据量）。
    asg::info("[upload_stress][{}] budget: per_frame={} deferred_total={} skipped_total={} "
              "frames_with_deferred={}",
              tag, opts.budget, deferred_total, skipped_total, frames_with_deferred);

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
    // `--release` 的**保活契约**也自判（v6 V6.3 M2）：它是本模式的"构造性"结论 ——
    // 缓存若不持源对象，抽查必然先失败。0 次抽查 = 判据根本没跑（参数错），也红。
    if (opts.release && (keepalive_probes == 0 || keepalive_failures != 0))
    {
        asg::error("[upload_stress][{}] --release 保活自判失败：probes={} failures={}", tag, keepalive_probes,
                   keepalive_failures);
        self_ok = false;
    }
    // v6 V6.3 M3b：**额度必然咬住**的情形也自判（不靠 `--expect`）—— 额度小于"每帧新增资源数"时
    // 必然有资源被挡住，一个都没有 = 额度根本没接上（"设了没反应"是最难发现的那类失效）。
    // 每帧新增资源数 = 2 × `--stream`（每个注入资产 = 1 张贴图 + 1 个顶点缓冲）。
    // ⚠️ GL 端**显式忽略**额度（见 `planning/mt_upload.md` §16）⇒ 只对非 GL 端自判。
    const uint32_t per_frame_new_resources = static_cast<uint32_t>(2 * opts.stream);
    if (opts.budget != 0 && opts.stream > 0 && opts.backend != asg::RenderEngine::Backend::OpenGL &&
        opts.budget < per_frame_new_resources && deferred_total == 0)
    {
        asg::error("[upload_stress][{}] 分帧额度未生效：--budget {} < 每帧新增资源数 {}，却没有任何资源"
                   "被挡住（deferred_total=0）",
                   tag, opts.budget, per_frame_new_resources);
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
        else if (key == "keepalive")
        {
            // 只对 `--release` 有意义（v6 V6.3 M2）：没有上游释放时本判据不成立 ⇒ 报不符。
            // 与 `zero-perturb` 同一套路 —— 这条的元断言就是"不带 --release 时必须 UNMATCHED"。
            matched = (value == "ok") && opts.release && keepalive_probes > 0 && keepalive_failures == 0;
        }
        else if (key == "budget")
        {
            // v6 V6.3 M3b：分帧额度。两个取值**互斥**（各端只可能命中一个）⇒ 天然自带反证：
            // 非 GL 端 `budget=ignored` 必 UNMATCHED，GL 端 `budget=ok` 必 UNMATCHED，
            // `--budget 0`（不限）时两个都 UNMATCHED —— 判据不会退化成"随手跑跑就绿"。
            //   `ok`      = 额度生效：确实有资源被挡住，且确实有 draw 因此被跳过；
            //   `ignored` = 额度被后端**显式忽略**（GL 路径；理由见 `planning/mt_upload.md` §16）。
            if (value == "ok")
            {
                matched = opts.budget != 0 && deferred_total > 0 && skipped_total > 0;
            }
            else if (value == "ignored")
            {
                matched = opts.budget != 0 && deferred_total == 0 && skipped_total == 0;
            }
        }
        else if (key == "deferred-at-least")
        {
            // 量化牙：被挡住的资源总数不得少于给定下限（`0` 下限没有意义 ⇒ 等于没断言，故要求 > 0）。
            const unsigned long long floor = std::strtoull(value.c_str(), nullptr, 10);
            matched = floor > 0 && deferred_total >= static_cast<uint64_t>(floor);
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
