#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <asg/backend/compute_pass.h>
#include <asg/config/settings.h>
#include <asg/export.h>
#include <asg/nodes/node.h>
#include <asg/state/image.h>

namespace asg
{

class View;

// ---------------------------------------------------------------------------
// 用户 shader（`Material::shader` 指定的自定义着色程序）在某条渲染路径上的落地状态。
//
// 存在意义：**"生效"与"回退内置"必须可区分**——用户 shader 被契约校验或后端能力拒绝时，
// 渲染会静默回退内置材质：画面照旧"正常"、退出码也是成功，人眼只能靠日志分辨，**机器分辨不了**。
// 本查询把这件事变成可判定（v4 F.4 收尾；消费方见 tools/scene_diff 的 `--expect`）。
// ---------------------------------------------------------------------------
enum class UserShaderState
{
    NotRequested, // 该 shader 名从未被本路径请求过（场景里没用到它）
    Active,       // 已成功建立 PSO，确实在用
    Rejected,     // 被契约校验或后端能力拒绝，已回退内置
};

// ---------------------------------------------------------------------------
// RenderEngine
//
// 封装 Diligent Engine 的渲染后端：创建设备/交换链、清屏并呈现一帧、处理窗口
// 尺寸变化。支持在 D3D11 / D3D12 / OpenGL / Vulkan 后端间切换。
//
// 采用 PIMPL 封装 Diligent 类型，公共接口不暴露 Diligent 头文件，使用方只需
// 传入原生窗口句柄。窗口创建（GLFW 等）由调用方负责，本类只接收窗口句柄。
//
// 渲染链路：render_frame 接收 ref_ptr<View>（对齐 VSG vsg::View 模型，View 内含
// Camera + 场景）。MVP 由内部 RecordTraversal 从 View 的 Camera 提取，调用方无需
// 再手动计算投影×视图矩阵。
// ---------------------------------------------------------------------------
class ASG_API RenderEngine
{
public:
    // 可选渲染后端。
    //
    // ⚠️ **`D3D11` 已于 2026-11-23 移除**（`backlog.md` 同日条）：
    //   DG 的 D3D11 后端对 **structured buffer** 不支持动态 offset
    //   （`ShaderVariableManagerD3D11.hpp:131` → `UNSUPPORTED`），是"per-draw 数据必须挤
    //   256 B cbuffer 槽"这条约束的根源。移除后四端（D3D12 / Vulkan / OpenGL / WebGPU）
    //   均支持 per-draw SSBO，`DrawItem` 可迁出 cbuffer。
    // v8（2026-11-23）：新增 **`WebGPU`**（DG 的 WebGPU 后端，Windows 上走 Dawn→D3D12）。
    // 它能补上 D3D11 移除后的"多后端"叙事，并提供浏览器（Emscripten）/ macOS（Dawn→Metal）出口。
    // ⚠️ 能力缺口（DG `EngineFactoryWebGPU.cpp:360-408`）：`BindlessResources` /
    // `ShaderResourceRuntimeArrays` / **`MultithreadedResourceCreation`** 均 DISABLED
    // ⇒ worker 并行录制不可用（`NumDeferredContexts` 保守传 0），资源须主线程建。
    enum class Backend
    {
        D3D12,
        OpenGL,
        Vulkan,
        WebGPU,
    };

    // 创建指定后端的引擎实例，默认 Vulkan。
    explicit RenderEngine(Backend backend = Backend::Vulkan);
    ~RenderEngine();

    RenderEngine(const RenderEngine&) = delete;
    RenderEngine& operator=(const RenderEngine&) = delete;

    // 用原生窗口句柄（Windows 下为 HWND）初始化设备与交换链。返回是否成功。
    // vsync 控制 Present 的 SyncInterval（true = 等垂直同步锁帧，false = 立即呈现）。
    // num_worker_threads > 0 时创建对应数量的 deferred context（E.1b，供并行录制；
    // OpenGL 后端不支持 deferred context，内部忽略该值）。
    // settings（v6 V6.16 `X6`）：引擎级渲染设置的**配置链**（`Settings` 的 `"render"` 段 =
    // `state::RenderSettings`；段名登记于 `config/block_names.h`）。
    // ⚠️ 链在**构造期读一次**（口径 = 构造快照，`decisions.md` `D106` 的 `A2`）：改配置 =
    // 重建引擎；显式再调一次 apply 的入口等出现消费者再加（设计页 §5「明确不做」清单）。
    // 链为空 / 链上没有 `"render"` 段 ⇒ 用 `RenderSettings` 的**成员默认值**（1× / 自动 worker /
    // 不限额度）⇒ **零扰动是构造性的**：既有调用方一行不改也是原行为。
    // 窗口路径的 MSAA 走"自建多采样靶 + 帧内 resolve 回后备缓冲"（DG 交换链无采样字段）；
    // 落不到的档位由能力协商回落并 `warn`，实际值可经 `sample_count()` 读回。
    // `shader_dir`（v7 `C21`）：shader 根目录（**直接含 .hlsl 的目录**）；空 = 内置查找顺序
    // （exe 同目录 `shaders/` → cwd `shaders/`）。非空时等价于先调 `asg::set_shader_root()`。
    // ⚠️ 原 `ASG_SHADER_PATH` 环境变量**已删除** —— 改用它，或直接调自由函数。
    bool initialize(void* native_window_handle, int width, int height, bool vsync = true,
                    uint32_t num_worker_threads = 0, ref_ptr<const Settings> settings = {},
                    std::string shader_dir = {});

    // F.1 离屏渲染模式：不创建（也不使用）窗口交换链，渲染到内部离屏目标，读回见
    // render_to_image。用于自动对拍基建（tools/scene_diff）。
    // GL 后端受 DG 限制（OpenGL 无「无窗口创建设备/上下文」API，见 EngineFactoryOpenGL.h
    // 的 CreateDeviceAndSwapChainGL），必须传原生窗口句柄以取得 GL context；其余后端忽略
    // 该参数（可传 nullptr）。
    // settings 语义同 `initialize`（配置链的 `"render"` 段；空链 = 块内默认值）。
    // `shader_dir` 语义同 `initialize`（v7 `C21`）。
    bool initialize_offscreen(int width, int height, void* native_window_handle_for_gl = nullptr,
                              uint32_t num_worker_threads = 0, ref_ptr<const Settings> settings = {},
                              std::string shader_dir = {});

    // 离屏渲染一帧并读回像素：返回 RGBA8（sRGB 编码字节）的 asg::Image，不 Present。
    // 非离屏模式 / 渲染失败 / 读回失败返回空 ref_ptr。
    ref_ptr<Image> render_to_image(const ref_ptr<View>& view);

    // 是否处于离屏渲染模式（initialize_offscreen 成功后为 true）。
    [[nodiscard]] bool is_offscreen() const noexcept;

    // **实际生效**的 MSAA 采样数（v6 V6.4 能力协商后；未初始化时为 1）。
    // 存在的理由：请求值与实际值可能不同（后端不支持 ⇒ 回落），而"回落"若只体现为一条日志，
    // 消费方（对拍工具）就无法判定自己拿到的到底是不是 4× ⇒ 只能人眼看日志。
    [[nodiscard]] uint32_t sample_count() const noexcept;

    // 最近一次 render_frame / render_to_image 期间的**上行耗时**（毫秒；v6 `V6.3` 的 `M1`）。
    // 口径 = 该帧**确实发生上行**的那部分墙钟：CPU 准备（顶点交错打包、mip 链 box filter）
    // + GPU 创建（CreateBuffer / CreateTexture）；缓存命中（无上行）计 0。
    // 存在的理由：`ASG_BENCH` 只给"30 帧均值"，而"上传到底卡不卡主线程"要看**逐帧尖峰**
    // ⇒ 必须有可逐帧读回的值，否则这条能力无法验收（同 `sample_count()` 的理由）。
    // ⚠️ 进程级累加（见 `src/backend/upload_stats.h`）：多引擎实例会混在一起。
    [[nodiscard]] double last_upload_ms() const noexcept;

    // 最近一次渲染期间**被分帧额度挡住**（本帧不建、留到后续帧）的未命中资源数（v6 `V6.3` `M3b`）。
    // 口径 = 贴图 + 顶点缓冲（索引缓冲不计数，见 `RenderSettings::upload_budget_per_frame`）；
    // 额度 `0`（不限，默认）时恒 0 —— 即"额度确实咬住了"这件事**可机器判定**，不必靠肉眼看帧时间。
    [[nodiscard]] uint64_t last_deferred_uploads() const noexcept;

    // 最近一次渲染期间**被跳过**的 draw 数（同上）：资源本帧未就绪（被额度挡住）或无顶点数据。
    // 存在的理由：几何没有兜底 —— 分帧生效时"这一帧少画了几个"是**预期**行为，把它变成可读数字，
    // 就不必用"画面少东西"来判断（那样既不可重复、也无法进门禁）。
    [[nodiscard]] uint64_t last_skipped_draws() const noexcept;

    // 最近一次渲染期间**提交**的 draw 调用数（v6 `V6.5` 步 2）。
    // 口径 = 该帧**实际下发**的 `DrawIndexed` / `Draw` 次数：一个 `InstancingNode` 的 N 个实例 =
    // **1**（逐实例 TRS 走实例率顶点槽），而"展开成 N 个 `MatrixTransform`" = **N**。
    // 为什么必须可读：实例化的收益是**结构性**的 —— 画面正确性判据（四端对拍）**证明不了**它
    //（把逐实例 TRS 折进顶点再提交 N 次，画面同样正确）⇒ 这个数字是"实例化真的存在"唯一可机器
    // 判定的形式（`planning/instancing.md` §7-1）。
    [[nodiscard]] uint64_t last_draw_calls() const noexcept;

    // v7 `V7.1`：注册**帧内 compute pass**（`render_frame` 在 graphics 录制之前按序 dispatch）。
    // 传空 = 清空。pass 的 group count 由 `ComputePass::set_dispatch_size` 预先设定。
    void set_compute_passes(std::vector<ref_ptr<ComputePass>> passes);

    // 最近一次渲染期间提交的 **compute dispatch** 数（v7 `V7.1`；口径同 `last_draw_calls` —— 能力
    // 存在性的可判定形式：画面正确性证明不了"这帧真的派发了 compute"）。
    [[nodiscard]] uint64_t last_compute_dispatches() const noexcept;

    // 实际可用的 deferred context 数量（== num_worker_threads，OpenGL 恒为 0）。
    [[nodiscard]] uint32_t num_deferred_contexts() const noexcept;

    // 指定用户 shader（文件名，相对 shaders/）在当前渲染路径上的落地状态。
    // 未初始化 / 内部遍历器缺失时返回 NotRequested（见 UserShaderState 注释）。
    [[nodiscard]] UserShaderState user_shader_state(const std::string& shader_file) const;

    // 渲染一帧：遍历 view 的场景收集几何顶点，从 view 的 Camera 提取 MVP 并绘制呈现。
    // view 为空时无操作（不初始化/清屏/Flush，见 RecordTraversal::record 注释）。
    // MVP 按 Diligent 的 NDC 约定构造（Y 向上），不做翻转。
    // **返回本帧是否真的提交了内容**（false = 未初始化 / 空 view / 拿不到渲染目标）。
    // 用途：窗口据此决定"要不要显示"（`Window::render_frame`）—— 显示一块**没画过内容**的窗口
    // 就是"白屏一闪"，这是 2026-09-15 修的那条。
    [[nodiscard]] bool render_frame(const ref_ptr<View>& view);

    // v7 `V7.1`：创建 compute pass（shader 在 `shaders/` 下；契约 = `Stage::compute`）。
    // 返回空 ⇒ 未初始化 / 加载或 PSO 失败。派发由调用方显式 `ComputePass::dispatch()` 驱动。
    ref_ptr<ComputePass> create_compute_pass(const std::string& shader_file);

    // 处理交换链尺寸变化（窗口 resize 时调用）。
    void resize(int width, int height);

    // 是否已成功初始化。
    [[nodiscard]] bool is_initialized() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// ---------------------------------------------------------------------------
// 后端 token → 枚举（v6 `V6.16` `C3` 余项收口）：`-m d3d11 / d3d12 / gl|opengl / vk|vulkan` 的
// **唯一真源**（对齐 DiligentEngine 官方 sample 的 `-m` 约定）。此前这段映射在每个示例/工具里各抄
// 一份，且默认值、别名集合、错误处理三方面互不一致（`parse_backend` 三份逐字相同 + 5 种变体）。
//
// 两个入口，按调用方要**宽容**还是**fail-closed**选：
//   · 本重载：认不出 ⇒ `std::nullopt`（**不告警、不猜**）—— 供"认不出就报错退出"的调用方
//     （`scene_diff` / `upload_stress` 的 `-m` 是硬参数）自己出错误消息；
//   · 下一个重载：认不出 ⇒ `warn` + `fallback` —— 供"有明确默认后端"的示例。
// 空串两边都当"调用方没给 `-m`"处理（`nullopt` / 直接 `fallback`，不告警）。
// 配套的解析入口 = `config::CommandLine`（`asg/config/command_line.h`）。
// ---------------------------------------------------------------------------
[[nodiscard]] ASG_API std::optional<RenderEngine::Backend> backend_from_name(std::string_view name);

[[nodiscard]] ASG_API RenderEngine::Backend backend_from_name(std::string_view name, RenderEngine::Backend fallback);

} // namespace asg
