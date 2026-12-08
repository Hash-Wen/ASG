// F.1 对拍基建：四端离屏渲染同一场景 → 出 PNG → 两步像素对拍（一切以 VK 为基准）。
//
// 用法：
//   scene_diff [--scene toycar|materials|transform|custom|customvs|t1|t1base|t1mr|lights|grid
//              |alphamask|alphamask0|alphaopaque]   ← v6 批次 1 半透明 MASK 三联对照
//              |alphablend|alphablend1|alphablendbase] ← 步骤 2 BLEND（混合 + 透明队列）
//              |backface|backfacebase] ← v6 V6.6 剔除判别（开放面片 A/B，配 --expect-replica differ）
//              |instanced|instancedbase] ← v6 V6.5 步 2 实例化（实例化档 vs 展开档，逐位对拍）
//              [--model PATH] [--env PATH] [--env-intensity N] [--grid N] [--size WxH] [--out DIR]
//              [--backends vk,d3d12,gl[,webgpu]] [--threads N] [--msaa N] [--require-cross-over PCT]
//              [--modern-tol N] [--gl-tol N]
//              [--gl-over PCT] [--max-blob PCT] [--min-content PCT] [--repeat N] [--bench]
//              [--expect-draws N] ← §7-1 结构判据：主视图**本帧提交的 draw 调用数**必须 = N
//                                   （实例化档 = 1、展开档 = N；默认 0 = 不检查）
//              [--views N] [--view-list i,j] [--inject-blob BACKEND:WxH]
//              [--params r,g,b,a] [--shader FILE]
//              [--expect active|rejected] [--expect-replica match|differ]
//
//   **视角三档**（2026-09-15；设计意图 = 日常迭代要快，排查靠人眼，机器判据只在需要时全开）：
//     简单（默认，快）：`--views 1` —— 只比「正面」（= 场景自带机位 = 历史单视角）⇒ 多数问题能出；
//     严格（门禁用）：  `--views 3` —— 绕焦点水平环 3 个方位（0°/120°/240°），每方位各跑一轮完整四端对拍；
//                        **ctest 的 gpu 用例内部写死它**（**单一真源 = `asg_verification/CMakeLists.txt`
//                        的 `_sd_gate_views`**）⇒ 门禁强度不随默认值变化而降低。
//                        （2026-10-13 由 6 降到 3：省一半时间；取舍依据见 CMakeLists 该处注释。）
//     定向复查：        `--views 3 --view-list 1` —— 只在那一个方位上比。日志会打「方位编号(偏航角)」，
//                        落盘图名 `_v1` 与角度一一对应 ⇒ **人眼在某侧视角看到异常后的机器确认**。
//
//   `--env PATH`：HDR 环境图（**等距柱状 2:1**，`.hdr`）→ 作 IBL 的环境来源（v5 G3）。
//   挂在场景的环境光上；`AmbientLight::intensity/color` 同时是 IBL 的强度/色调旋钮。省略则用
//   backend 程序生成的渐变天空。
//   `--env-intensity N`：覆盖环境强度（默认 0.2 = 对拍场景的既定值）。看 HDR 效果建议 1。
//
//   `--model PATH`：换掉 `toycar` / `t1mr` 的模型（默认内置 ToyCar）。**只吃 glTF**
//   （`.gltf` / `.glb`，走库内原生 `GltfReaderWriter`）—— 数据桥（assimp，提供 obj/fbx/… 多格式）
//   已"出局"待重构。**内嵌贴图**（glTF 的 bufferView / GLB）已支持。
//
// 判定（容差分档，见 docs/planning/roadmap_v4.md §3 MD6，2026-09-11 实测校准）：
//   ① 现代三端同源档：VK / D3D11 / D3D12 共享同一提交路径 → **逐像素严格**（超限像素占比 0，
//      等价于 max ≤ --modern-tol，默认 3/255）；
//   ② 跨实现档：GL（attribute 折入 + 双 TextureArray + 无 mip）vs VK（per-draw 槽 + 独立 mip 纹理）
//      → 判定「超限像素占比 ≤ --gl-over（默认 2%）」：两条路径的浮点顺序不同，几何**边缘**
//      像素必然落在不同三角形覆盖上（max 可以是 255），但占比极小、视觉无感。
//   ③ **成片度**（①②之后**再压一条**，2026-09-15）：超限像素的**最大连通块**占全图比例
//      ≤ `--max-blob`（默认 0.10%）—— 防「**局部剧烈**缺陷被面积稀释」（实测：GL 不剔除背面 ⇒
//      人物头发发黑，占比仅 0.2~0.5% 却肉眼一眼可见）。校准数据与"幅度维度为何不可用"（**已被
//      实测证伪**）见 `k_big_amplitude` 上方注释与 `docs/verification/backends_diff.md`。
//
// 判 FAIL 时自动打印**差异分布图**（16×9 格 + bbox）：差异落在轮廓 / 纹理内部 / 孤立簇，往往比数值
// 更快指向成因（定位用；人眼复核仍看落盘 PNG）。
// 跨端判定在**同一次运行内互比**（VK 为基准）；跨端 golden 图不入库（受驱动/硬件影响）。
//
// `--scene t1` 额外启用**阶段③ T1 复刻对照**：同一次运行内每后端各渲「T1 复刻材质」与「内置材质」
// 两版（同几何/相机/灯光），逐后端按 `exact` 档互比 —— 用于判定 T1 的 `asg_*()` ABI 语义零偏差
// （见 docs/planning/t1_contract_abi.md §6 T1-P1 的比较对象②）。
//
// `--repeat N`：重复渲染同一帧（只保留最后一帧对拍），配合 ASG_BENCH=1 量测每帧 CPU 提交耗时。
// ⚠️ Vulkan **离屏**下重复帧不触发帧完成回收，DG 动态堆（默认 8MB）会累积耗尽 → 该模式下
//    请用 D3D12 量吞吐（或减小 N）。
//
// 退出码：0 = 全部通过；1 = 渲染失败或对拍超限。
//
// 离屏渲染依赖 asg::RenderEngine::initialize_offscreen（窗口 / 离屏目标解耦，backend 域）。
// GL 后端受 DG 限制（无「无窗口创建设备」API），须借一个隐藏 GLFW 窗口取 GL context——本工具
// 负责创建该窗口；其余后端不需要。

// NOMINMAX：GLFW 头会引入 windows.h，其 min/max 宏会破坏 std::min/std::max（asg 库内已全局
// 定义 NOMINMAX，example 需自行定义，且必须早于任何可能引入 windows.h 的头）。
#if defined(_WIN32)
#define NOMINMAX
#endif

#include <asg/config/argv_utf8.h> // v8：中文路径（argv 编码转换）
#include <asg/animation/animation_player.h> // v7 `V7.5`：动画求值（--time）
#include <asg/app/camera.h>
#include <asg/app/view.h>
#include <asg/backend/render_engine.h>
#include <asg/config/command_line.h>
#include <asg/config/settings.h>
#include <asg/core/array.h>
#include <asg/core/array2d.h>
#include <asg/io/file_system.h>
#include <asg/io/gltf_reader_writer.h> // v6「桥出局」：glTF 走原生读器插件
#include <asg/io/image_file.h>         // 桥出局：HDR 读入 / PNG 落盘改用**库内**公共 API
#include <asg/io/logger.h>
#include <asg/io/io_options.h>
#include <asg/io/path.h>
#include <asg/io/read.h>
#include <asg/maths/transform.h>
#include <asg/maths/vec3.h>
#include <asg/maths/vec4.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/geometry_builder.h>
#include <asg/db/model.h> // v7 C26：`--scene two_quad` 走数据桥（OBJ / assimp）
#include <asg/nodes/group.h>
#include <asg/nodes/instancing_node.h> // v6 V6.5 步 2：--scene instanced 的实例化档
#include <asg/nodes/matrix_transform.h>
#include <asg/nodes/node.h>
#include <asg/state/light.h>
#include <asg/state/material.h>
#include <asg/state/render_settings.h>
#include <asg/state/sampler.h>

#include <GLFW/glfw3.h>
#if defined(_WIN32)
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace
{

using Backend = asg::RenderEngine::Backend;

constexpr float k_pi = 3.14159265f;
// 对拍相机统一垂直视野（弧度）：所有场景共用，避免相机差异污染像素对拍。
constexpr float k_fov_y = k_pi / 3.0f;

// ---------------------------------------------------------------------------
// 命令行
// ---------------------------------------------------------------------------

struct Options
{
    std::string scene = "toycar";
    int width = 1280;
    int height = 720;
    std::string out_dir = ".ai_scratch/scene_diff";
    // 默认三端（2026-11-24）：D3D11 已移除（`backlog.md` 2026-11-23）。
    // WebGPU **不进默认**（它与 D3D12 同源：Dawn→D3D12，对拍信息增量小且慢），
    // 需要时显式 `--backends vk,d3d12,gl,webgpu`。
    std::vector<Backend> backends{Backend::Vulkan, Backend::D3D12, Backend::OpenGL};
    int worker_threads = 0;
    // v6 V6.4（MSAA）：离屏靶采样数（1 = 关闭，默认）。只支持 1 / 4 两档；后端不支持时引擎
    // 自行回落并告警，落盘/比较照常 —— 但脚本侧要断言"确实 4×"时请读 `engine.sample_count()`。
    uint32_t sample_count = 1;
    // v7 `V7.2`：GPU 剔除（`RenderSettings::gpu_cull`）。GL 端不采纳（自动走属性档），
    // 因此本开关下"现代端 GPU 剔除 vs GL 属性档"的逐像素对拍**正是**该能力的判据。
    bool gpu_cull = false;
    // v7 阴影：阴影图边长（0 = 关闭）。验证用入口（`RenderSettings::shadow_map_size`）。
    uint32_t shadow_map_size = 0;

    // v7 `V7.10` 色调映射：0 = 关闭（默认）／1 = ACES／2 = Reinhard；曝光与白点同下。
    uint32_t tone_map = 0;

    // v7 `V7.8`：`--gpu-markers` ⇒ `RenderSettings::gpu_markers`（帧内插 `InsertDebugLabel`）。
    bool gpu_markers = false;
    // `--bench` ⇒ `RenderSettings::bench`：每帧提交耗时统计。v7 `C20` 已把原 `ASG_BENCH` 环境变量
    // 收进配置块，本工具是 `--repeat` 吞吐口径的载体 ⇒ 需要显式开关才能量到数字。
    bool bench = false;
    float exposure = 1.0f;
    float white_point = 3.0f;
    // v7 `C27`：`--scene two_quad` 专用 —— 强制**单面**材质，用于验证"后端是否真的按 PSO 剔除背面"。
    // 判据：背面视角（`--views 2` 的第 2 个视角）与双面版本的 PNG 必须**不同**；相同 ⇒ 剔除没生效。
    bool single_sided = false;
    int modern_tol = 3;          // 现代三端同源档：逐通道最大差（≤ 3/255）
    int gl_tol = 8;              // GL↔VK 跨实现档：单像素差阈值（统计超限占比用）
    double gl_over_ratio = 0.02; // GL↔VK 允许的超限像素占比（默认 2%，实测校准）
    // **下限断言**（v6 V6.4 MSAA 生效指纹，默认 0 = 不检查）：GL↔VK 超限占比必须 ≥ 该值。
    // 用途与理由：`sample_count > 1` 时，四端的 MSAA **采样点布局**不同（GL 出 1/4+3/4 覆盖率、
    // D3D/VK 只有 1/2，实测见 docs/verification/msaa.md §2）⇒ 边缘像素取值**结构性不同**；
    // 而 1× 档四端逐位一致（`gpu_rg_*` 已证）。⇒ "差异非零"正是"MSAA 真的在四端都生效"的指纹：
    // ⚠️ 若某端 MSAA 静默未生效（靶/PSO 没按 N× 建、resolve 没执行），它与另三端的差异会**塌回 1× 档
    // ≈ 0** ⇒ 本判据当场报警。这是一条**反指纹**断言，与本文件既有的 `--expect-replica differ` 同类。
    double required_cross_over = 0.0;
    // 成片度门限（默认 0.10%，2026-09-15 实测校准）：超限像素的**最大连通块**占全图比例上限。
    // 动机（"占比"会被面积稀释 → 局部剧烈缺陷假绿）与其**幅度维度已被证伪**的过程，见
    // `k_big_amplitude` 上方注释；校准数据见 `docs/verification/backends_diff.md`。
    double blob_ratio_limit = 0.001;
    double min_content = 0.005;  // 每端画面最低内容占比（默认 0.5%）——低于此值判「空画面」失败
    // 主视图本帧**提交的 draw 调用数**期望值（`0` = 不检查；v6 `V6.5` 步 2 的 `§7-1` 结构判据）。
    // 实例化档（一个 `InstancingNode` 画 N 个实例）必须 = **1**；展开档 = **N**。
    // 为什么必须有这条：实例化的收益是**结构性**的 —— 画面正确性判据（对拍）证明不了"几次提交"
    //（折进顶点再提交 N 次，画面同样正确）⇒ 只有这个数字能判定 `§7-1`。读数来自
    // `RenderEngine::last_draw_calls()`（每个录制路径的每个绘制项一次 `Draw`/`DrawIndexed`）。
    std::uint64_t expect_draw_calls = 0;
    // 「已知答案注入」（**成片度判据的正例**，2026-09-15）：把**指定后端**的读回图**中央**一块 WxH
    // 像素整体 +128（模 256）后再进对拍 —— 用来证明**成片度判据（max_blob）真的会判 FAIL**，
    // 而不是"看着像还在工作"。尺寸取得让 `over(8)` 占比**低于**占比门限（跨实现档 2%）、而
    // `max_blob` 占比**高于** blob 门限（0.1%）⇒ **只有成片度判据能抓住它**（这正是该判据的理由）。
    // 语法 `BACKEND:WxH`（后端名同 `--backends`，如 `gl:48x48`）；`<w/h> = 0` = 不注入。
    // ⚠️ 注入发生在 **PNG 落盘之后**：落盘图保持"该后端真实渲染"，注入只进比较（不污染证据）。
    Backend inject_backend = Backend::Vulkan;
    int inject_blob_w = 0;
    int inject_blob_h = 0;
    int grid_side = 40;          // --scene grid 的边长（N×N 个 draw；默认 40 → 1600）
    int repeat = 1;              // 重复渲染帧数（只保留最后一帧对拍；配合 ASG_BENCH 量吞吐）
    // 环绕方位的**环分辨率**（默认 1 = 简单模式：只比正面）。三种档位：
    //   简单（默认，快）：`--views 1` —— 只比"正面"（= 场景自带机位 = 历史单视角）⇒ 多数问题能出；
    //   严格（门禁用）：  `--views 3` —— 绕焦点水平环 N 个方位，每个方位各跑一轮完整四端对拍；
    //   定向复查：        `--views N --view-list i,j` —— 只在其第 i/j 个方位上比（见 `view_list`）。
    // 为什么必须有"环"这一维：单张正面会让**只在特定角度可见**的缺陷假绿（实测代价：GL 不剔除背面
    // 导致人物头发发黑，正脸看不到、侧面一眼可见，而当时门禁全绿）。
    // ⚠️ **ctest 的 gpu 用例一律显式写 `--views 3`**（**单一真源 = `asg_verification/CMakeLists.txt`
    //    的 `_sd_gate_views`**）⇒ 门禁强度不随本默认值变化而降低。2026-10-13 由 6 降 3（省一半时间）。
    int views = 1;
    // 只在这些**环内方位编号**上对拍（空 = 环上全部方位）。编号与 `--views` 的环一致：
    //   第 i 个方位的偏航角 = 360·i/views 度（i = 0 即"正面"，与默认机位**逐位相同**）。
    // 用途 = **定位问题**：人眼在某个侧视角看到异常后，用 `--views 6 --view-list 1` 只跑那一个方位
    // （省时间），落盘图与日志打印的偏航角一一对应。越界编号被丢弃并告警。
    std::vector<int> view_list;
    std::string shader_override; // 覆盖 `custom` 场景的材质 shader（试任意用户 shader / 负例验证）
    // 用户 shader 的**期望落地状态**（场景给了 shader 时才断言，见下方断言段）：
    //   false（默认，等价 `--expect active`）→ 每个参与后端都必须**真的用上它**；
    //   true （`--expect rejected`）        → 每个参与后端都必须**显式拒绝它**（契约负例的自动断言）。
    // 不设这道判据时，"被静默拒绝 → 回退内置 → 画面照旧正常"会让任何图像对拍都失去意义。
    bool expect_shader_rejected = false;
    // 用户自定义 shader 参数（v4 F.4 收尾**验证实例**，见 shader_contract.md §13）：写进
    // `Material::shader_params`，经槽（现代端）/顶点折入（GL）送达 `AsgFragmentIn::params`。
    // 默认 (1,1,1,1) = 恒等 → 与内置画面**逐位一致**（不改变任何既有验收）。
    asg::vec4 shader_params{1.0f, 1.0f, 1.0f, 1.0f};
    // 副本对照的**期望**（仅 `--scene t1` 有意义）：
    //   false（默认）→ 副本必须与内置**逐位一致**（T1 复刻的判定锚点）；
    //   true（`--expect-replica differ`）→ 副本必须与内置**不同**——用于断言自定义参数
    //   真的送达了 shader（参数静默失效时，二者会平凡相同）。
    bool expect_replica_differ = false;
    bool expect_replica_enabled = false; // 只要给了 `--expect-replica`（match 或 differ）就为 true
    // `--scene toycar` / `--scene t1mr` 用的模型路径（默认 = CMake 拷到运行目录的 ToyCar；
    // `--model <path>` 可换成任意 **glTF** 资产：`.gltf` / `.glb`）。
    std::string model_path = "ToyCar/glTF/ToyCar.gltf";
    // v5 G3：HDR 环境图（等距柱状）路径 —— 挂到场景的环境光上，作 IBL 的环境来源。
    // 空 = 用 backend 程序生成的渐变天空（零资产也能跑）。
    std::string env_path;
    // `--env-alt <path>`：**同一进程内**换环境再渲染一张（`*_envb.png`），
    // 用于验证"换环境生效"——即 `MaterialKey` 必须含三张 IBL SRV（见 backlog 2026-10-22）。
    std::string env_alt_path;
    // 环境强度 = `AmbientLight::intensity`（**同时是 IBL 的强度旋钮**，见 state/light.h）。
    // 默认 **0.2** 是**对拍场景的既定值**（保平行光为主光、四端可比）——**改默认会动既有验收的
    // 画面**，故新入口只作显式覆盖：看 HDR 效果 / 换不同亮度的资产时用 `--env-intensity 1`。
    float env_intensity = 0.2f;
    // v7：平行光强度覆盖（默认 1.1 = 原值）。对齐 DG GLTFViewer 的 3.0 用。
    float dir_intensity = 1.1f;
    // v7 `V7.5`：动画时间（秒）。0 = 不驱动（既有行为逐位不变）。
    float time = 0.0f;
};

// 选项读取已收口到库内 `config::CommandLine`（v6 `V6.16` `C3` 余项）：本文件不再自带
// `find_option`（扫全表、不消费），读法见 `parse_options`。

const char* backend_tag(Backend backend)
{
    switch (backend)
    {
        case Backend::D3D12: return "d3d12";
        case Backend::OpenGL: return "gl";
        case Backend::Vulkan: return "vk";
        case Backend::WebGPU: return "webgpu";
    }
    return "?";
}

const char* shader_state_name(asg::UserShaderState state)
{
    switch (state)
    {
        case asg::UserShaderState::Active: return "active";
        case asg::UserShaderState::Rejected: return "rejected";
        case asg::UserShaderState::NotRequested: return "not-requested";
    }
    return "?";
}

// 单个后端 token → 枚举：交库内 `asg::backend_from_name`（**唯一真源**，v6 `V6.16` `C3` 余项）判。
// 认不出 ⇒ 本工具自己出错误消息并判失败（`scene_diff` 的 `-m/--backends` 是硬参数，不做"回落"）。
bool parse_backend_name(const std::string& name, Backend& out)
{
    const auto parsed = asg::backend_from_name(name);
    if (!parsed)
    {
        return false;
    }
    out = *parsed;
    return true;
}

// 解析 `--backends vk,d3d12,d3d11,gl`（逗号分隔）。
bool parse_backends(const char* value, std::vector<Backend>& out)
{
    out.clear();
    std::string list{value};
    size_t begin = 0;
    while (begin <= list.size())
    {
        const size_t comma = list.find(',', begin);
        const std::string item = list.substr(begin, comma == std::string::npos ? std::string::npos : comma - begin);
        if (!item.empty())
        {
            Backend backend{};
            if (!parse_backend_name(item, backend))
            {
                asg::error("[scene_diff] unknown backend '{}' (expect vk/d3d12/gl/webgpu)", item);
                return false;
            }
            out.push_back(backend);
        }
        if (comma == std::string::npos)
        {
            break;
        }
        begin = comma + 1;
    }
    return !out.empty();
}

bool parse_options(asg::CommandLine& command_line, Options& opts)
{
    // v6 `V6.16` `C3` 余项：本函数原用自带的 `find_option(argc, argv, "--x")`（扫全表、不消费），
    // 现改走消费式 `config::CommandLine`（**同一份扫描逻辑**，见 `asg/config/command_line.h`）。
    // 语义对齐点（有意保持不变）：
    //   · 逐项 fallback = **成员现值** ⇒ "没给这项" = "保持默认"（旧 `find_option` 的"命中才覆盖"）；
    //   · 数值一律沿用原来的 `atoi` / `atof` / `sscanf` ⇒ **判据口径一字不动**（非法值仍按原样钳制
    //     或报错，不改成"warn + 回落"，那会动既有验收的输入容忍度）。
    if (const auto value = command_line.value({"--scene"}))
    {
        opts.scene = *value;
    }
    if (const auto value = command_line.value({"--out"}))
    {
        opts.out_dir = *value;
    }
    if (const auto value = command_line.value({"--size"}))
    {
        int w = 0;
        int h = 0;
        if (std::sscanf(value->c_str(), "%dx%d", &w, &h) != 2 || w <= 0 || h <= 0)
        {
            asg::error("[scene_diff] invalid --size '{}' (expect WxH, e.g. 1280x720)", *value);
            return false;
        }
        opts.width = w;
        opts.height = h;
    }
    if (const auto value = command_line.value({"--backends"}))
    {
        if (!parse_backends(value->c_str(), opts.backends))
        {
            return false;
        }
    }
    opts.worker_threads = static_cast<int>(
        std::max(command_line.value(opts.worker_threads, {"--threads"}), std::int64_t{0}));
    opts.sample_count = static_cast<uint32_t>(
        std::max(command_line.value(static_cast<std::int64_t>(opts.sample_count), {"--msaa"}), std::int64_t{1}));
    // v7 `V7.2`：GPU 剔除开关（现代三端；GL 自动走属性档）。
    opts.gpu_cull = command_line.has({"--gpu-cull"});
    // `--bench`：每帧提交耗时统计（需配合 `--repeat N`，满 30 帧才输出一次均值）。
    opts.bench = command_line.has({"--bench"});
    // v7 阴影：`--shadow-map N`（0 = 关闭，默认）⇒ 写进 `RenderSettings::shadow_map_size`。
    opts.shadow_map_size = static_cast<uint32_t>(
        std::max(command_line.value(opts.shadow_map_size, {"--shadow-map"}), std::int64_t{0}));
    // v7 `V7.10` 色调映射：`--tonemap off|aces|reinhard` + `--exposure` + `--white-point`。
    if (const auto value = command_line.value({"--tonemap"}))
    {
        if (*value == "aces")
        {
            opts.tone_map = 1;
        }
        else if (*value == "reinhard")
        {
            opts.tone_map = 2;
        }
        else if (*value == "off")
        {
            opts.tone_map = 0;
        }
        else
        {
            asg::error("[scene_diff] --tonemap 只接受 off|aces|reinhard（got '{}'）", *value);
            return false;
        }
    }
    if (command_line.has({"--gpu-markers"}))
    {
        // Profiler markers：在 RenderDoc / Nsight 的事件流里插入 sg/prep/sg/shadow/sg/sky。
        // ⚠️ 默认关闭 = 一次调用都不发（零开销，也不污染驱动的命令流）。
        opts.gpu_markers = true;
    }
    if (const auto value = command_line.value({"--exposure"}))
    {
        opts.exposure = static_cast<float>(std::strtod(value->c_str(), nullptr));
        if (!(opts.exposure > 0.0f))
        {
            asg::error("[scene_diff] --exposure must be > 0 (got '{}')", *value);
            return false;
        }
    }
    if (const auto value = command_line.value({"--white-point"}))
    {
        opts.white_point = static_cast<float>(std::strtod(value->c_str(), nullptr));
        if (!(opts.white_point > 0.0f))
        {
            asg::error("[scene_diff] --white-point must be > 0 (got '{}')", *value);
            return false;
        }
    }
    // v7 `C27`：仅 `two_quad` 有意义（其它场景不受影响）。
    opts.single_sided = command_line.has({"--single-sided"});
    opts.modern_tol = static_cast<int>(
        std::max(command_line.value(opts.modern_tol, {"--modern-tol"}), std::int64_t{0}));
    opts.gl_tol = static_cast<int>(std::max(command_line.value(opts.gl_tol, {"--gl-tol"}), std::int64_t{0}));
    if (const auto value = command_line.value({"--gl-over"}))
    {
        opts.gl_over_ratio = std::max(std::atof(value->c_str()), 0.0) / 100.0; // 入参为百分比
    }
    if (const auto value = command_line.value({"--require-cross-over"}))
    {
        opts.required_cross_over = std::max(std::atof(value->c_str()), 0.0) / 100.0; // 入参为百分比
    }
    // 快速失败而非静默忽略：1× 档四端本就逐位一致（`gpu_rg_*` 已证）⇒ 下限判据必然失败，
    // 那是"用错参数"，不该让人先跑 90 秒再看到一条费解的红。
    if (opts.required_cross_over > 0.0 && opts.sample_count <= 1)
    {
        asg::error("[scene_diff] --require-cross-over 只在 --msaa N（N>1）下有意义；"
                   "1× 档无 MSAA 采样点布局差异可指纹");
        return false;
    }
    if (const auto value = command_line.value({"--max-blob"}))
    {
        opts.blob_ratio_limit = std::max(std::atof(value->c_str()), 0.0) / 100.0; // 入参为百分比
    }
    if (const auto value = command_line.value({"--min-content"}))
    {
        opts.min_content = std::max(std::atof(value->c_str()), 0.0) / 100.0; // 入参为百分比
    }
    if (const auto value = command_line.value({"--expect-draws"}))
    {
        // §7-1（v6 V6.5 步 2）：主视图本帧提交的 draw 调用数必须**恰好**等于该值。
        // `0` 不作合法入参（= "不检查" 的哨兵）⇒ 显式拒绝，避免"传 0 以为在断言"。
        const std::string text{*value};
        opts.expect_draw_calls = std::strtoull(text.c_str(), nullptr, 10);
        if (opts.expect_draw_calls == 0)
        {
            asg::error("[scene_diff] --expect-draws must be > 0 (got '{}')", text);
            return false;
        }
    }
    opts.grid_side = static_cast<int>(std::max(command_line.value(opts.grid_side, {"--grid"}), std::int64_t{1}));
    opts.repeat = static_cast<int>(std::max(command_line.value(opts.repeat, {"--repeat"}), std::int64_t{1}));
    opts.views = static_cast<int>(std::max(command_line.value(opts.views, {"--views"}), std::int64_t{1}));
    if (const auto value = command_line.value({"--inject-blob"}))
    {
        // 语法 `BACKEND:WxH`。非法**必须报错退出**：静默忽略会让"正例"退化成恒真的摆设。
        const std::string text{*value};
        const size_t colon = text.find(':');
        const size_t x_pos = text.find('x', colon == std::string::npos ? 0 : colon + 1);
        if (colon == std::string::npos || x_pos == std::string::npos ||
            !parse_backend_name(text.substr(0, colon), opts.inject_backend))
        {
            asg::error("[scene_diff] --inject-blob expects BACKEND:WxH (e.g. gl:48x48), got '{}'", text);
            return false;
        }
        opts.inject_blob_w = std::atoi(text.substr(colon + 1, x_pos - colon - 1).c_str());
        opts.inject_blob_h = std::atoi(text.substr(x_pos + 1).c_str());
        if (opts.inject_blob_w <= 0 || opts.inject_blob_h <= 0)
        {
            asg::error("[scene_diff] --inject-blob size must be positive, got '{}'", text);
            return false;
        }
    }
    if (const auto value = command_line.value({"--view-list"}))
    {
        // 逗号分隔的**环内方位编号**（语义见 Options::view_list 注释）。
        opts.view_list.clear();
        const std::string text{*value};
        size_t start = 0;
        while (start <= text.size())
        {
            const size_t comma = text.find(',', start);
            const size_t stop = (comma == std::string::npos) ? text.size() : comma;
            const std::string item = text.substr(start, stop - start);
            if (!item.empty())
            {
                opts.view_list.push_back(std::atoi(item.c_str()));
            }
            if (comma == std::string::npos)
            {
                break;
            }
            start = comma + 1;
        }
    }
    if (const auto value = command_line.value({"--shader"}))
    {
        opts.shader_override = *value;
    }
    if (const auto value = command_line.value({"--expect"}))
    {
        const std::string text{*value};
        if (text == "active")
        {
            opts.expect_shader_rejected = false;
        }
        else if (text == "rejected")
        {
            opts.expect_shader_rejected = true;
        }
        else
        {
            asg::error("[scene_diff] invalid --expect '{}' (expect active|rejected)", text);
            return false;
        }
        // `--expect rejected` 断言的是"点名那个 shader 被拒"——没点名就无从判起。
        if (opts.expect_shader_rejected && opts.shader_override.empty())
        {
            asg::error("[scene_diff] --expect rejected requires --shader <file>（要断言哪个 shader 被拒）");
            return false;
        }
    }
    if (const auto value = command_line.value({"--params"}))
    {
        float r = 0.0f;
        float g = 0.0f;
        float b = 0.0f;
        float a = 0.0f;
        if (std::sscanf(value->c_str(), "%f,%f,%f,%f", &r, &g, &b, &a) != 4)
        {
            asg::error("[scene_diff] invalid --params '{}' (expect r,g,b,a)", *value);
            return false;
        }
        opts.shader_params = asg::vec4{r, g, b, a};
        // 仅 custom / customvs / t1 三个场景消费 shader_params（其余场景静默忽略会让人误判
        // "参数无效果"）→ 显式拒绝。
        if (opts.scene != "custom" && opts.scene != "customvs" && opts.scene != "t1")
        {
            asg::error("[scene_diff] --params only applies to --scene custom|customvs|t1 (got '{}')",
                       opts.scene);
            return false;
        }
    }
    if (const auto value = command_line.value({"--model"}))
    {
        opts.model_path = *value;
    }
    if (const auto value = command_line.value({"--env"}))
    {
        // HDR 环境图（等距柱状，`.hdr`）。解码在**库内**（`asg::read_hdr`，见 io/image_file.h）。
        opts.env_path = *value;
    }
    if (const auto value = command_line.value({"--env-alt"}))
    {
        // 第二张环境图：先按 `--env` 渲染，再在同一进程里换成这张再渲染一次。
        // 两次必须**不同**（否则说明 SRB 仍绑旧环境 ⇒ `MaterialKey` 漏了 IBL SRV）。
        opts.env_alt_path = *value;
    }
    if (const auto value = command_line.value({"--env-intensity"}))
    {
        opts.env_intensity = static_cast<float>(std::strtod(value->c_str(), nullptr));
        if (!(opts.env_intensity >= 0.0f))
        {
            asg::error("[scene_diff] --env-intensity must be >= 0 (got '{}')", *value);
            return false;
        }
    }
    if (const auto value = command_line.value({"--time"}))
    {
        opts.time = static_cast<float>(std::strtod(value->c_str(), nullptr));
        if (!(opts.time >= 0.0f))
        {
            asg::error("[scene_diff] --time must be >= 0 (got '{}')", *value);
            return false;
        }
    }
    if (const auto value = command_line.value({"--dir-intensity"}))
    {
        opts.dir_intensity = static_cast<float>(std::strtod(value->c_str(), nullptr));
        if (!(opts.dir_intensity >= 0.0f))
        {
            asg::error("[scene_diff] --dir-intensity must be >= 0 (got '{}')", *value);
            return false;
        }
    }
    if (const auto value = command_line.value({"--expect-replica"}))
    {
        opts.expect_replica_enabled = true;
        const std::string text{*value};
        if (text == "match")
        {
            opts.expect_replica_differ = false;
        }
        else if (text == "differ")
        {
            opts.expect_replica_differ = true;
        }
        else
        {
            asg::error("[scene_diff] invalid --expect-replica '{}' (expect match|differ)", text);
            return false;
        }
        if (opts.scene != "t1" && opts.scene != "t1mr" && opts.scene != "lights" &&
            opts.scene != "alphamask" && opts.scene != "alphamask0" && opts.scene != "alphablend" &&
            opts.scene != "alphablend1" && opts.scene != "ao" && opts.scene != "normal" &&
            opts.scene != "backface" && opts.scene != "backfacebase" &&
            opts.scene != "instanced" && opts.scene != "instancedbase")
        {
            asg::error("[scene_diff] --expect-replica only applies to --scene t1 / t1mr / lights / "
                       "alphamask / alphamask0 / alphablend / alphablend1 / ao / normal / backface / "
                       "backfacebase / instanced / instancedbase (replica baseline)");
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// 场景构建（对拍场景集，见 roadmap_v4 F.1：① ToyCar ② 材质球矩阵 ③ 动态变换压力）
// ---------------------------------------------------------------------------

struct SceneSetup
{
    asg::ref_ptr<asg::Node> scene;
    asg::ref_ptr<asg::Camera> camera;
    // 本场景为材质指定的**用户 shader**（文件名，相对 shaders/；空 = 全部走内置着色）。
    // 由场景构建方**如实填写**（勿在别处另抄一份"场景 → shader"映射），供下方「shader 落地断言」
    // 使用：不填则断言不生效，静默回退内置又会被放过。
    std::string user_shader;
    // 场景**额外**的灯（在 attach_lights 的"环境 + 平行光"之上追加）。用于 `--scene lights`：
    // 与 `materials` 场景**同几何同相机**，只有灯不同 → 两次运行的 mean rgb 差即"多灯确实进了
    // 画面"的直接证据；四端一致性则由 `gpu_lights` 断言（跨端 cbuffer 布局的判据）。
    std::vector<asg::ref_ptr<asg::Light>> extra_lights;
    // 环绕相机的**焦点**与**包围球半径**（由 `make_orbit_camera` 记录，供多视角扫描复用——
    // 各场景构建方无须各自再抄一遍焦点/半径）。
    // `orbit_radius == 0` = 该场景用固定相机 → 视角扫描自动退化为单视角（不擅动相机）。
    asg::vec3 focus{0.0f, 0.0f, 0.0f};
    float orbit_radius = 0.0f;
};

// 环绕相机的**基准方向**（即"视角 0"的 eye 方向）。多视角扫描绕它旋转；用函数而非全局常量，
// 避免依赖 `asg::normalize` 的静态初始化顺序。
inline asg::vec3 orbit_dir0()
{
    return asg::normalize(asg::vec3{0.45f, 0.35f, 1.0f});
}

// 绕包围球自动摆位相机（与 model_viewer 同一策略：按真实尺寸显示，不归一化顶点）。
asg::ref_ptr<asg::Camera> make_orbit_camera(const asg::vec3& center, float radius, float aspect,
                                            SceneSetup* record = nullptr)
{
    // 记录焦点/半径：多视角扫描（`aim_orbit_camera`）要用，且**只在此处**产生（单一真源）。
    if (record != nullptr)
    {
        record->focus = center;
        record->orbit_radius = radius;
    }
    const float dist = radius / std::tan(k_fov_y * 0.5f) * 1.2f;
    const asg::vec3 eye = center + orbit_dir0() * dist;
    const float z_near = std::max((dist - radius) * 0.05f, radius * 0.001f);
    const float z_far = dist + radius * 2.0f;

    auto camera = asg::Camera::create();
    camera->set_perspective(k_fov_y, aspect, z_near, z_far);
    camera->set_look_at(eye, center, asg::vec3{0.0f, 1.0f, 0.0f});
    return camera;
}

// 把相机摆到"绕焦点的第 index 个方位"（多视角扫描逐视角调用）。
//   index 0 → 与 `make_orbit_camera` **完全相同**的 eye（故历史落盘图仍可与视角 0 逐位比对）；
//   其余   → 绕世界 Y 轴均匀旋转 2π·index/views（水平环），距离/朝向不变。
// `dist` 同式 ⇒ 近/远平面仍由 `make_orbit_camera` 设好的值有效，此处无须重算透视。
// ⚠️ 已知边界：只扫**水平环**（俯仰固定），不含顶/底视角（记在 backlog）。
void aim_orbit_camera(asg::Camera& camera, const asg::vec3& focus, float radius, int index, int views)
{
    const float dist = radius / std::tan(k_fov_y * 0.5f) * 1.2f;
    const asg::vec3 dir0 = orbit_dir0();
    asg::vec3 dir = dir0;
    if (index > 0)
    {
        const float angle = 2.0f * k_pi * static_cast<float>(index) / static_cast<float>(views);
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        // 绕 Y 轴：x' = x·c + z·s，z' = -x·s + z·c（始终注视焦点）。
        dir = asg::vec3{dir0.x * c + dir0.z * s, dir0.y, -dir0.x * s + dir0.z * c};
    }
    camera.set_look_at(focus + dir * dist, focus, asg::vec3{0.0f, 1.0f, 0.0f});
}

// 世界空间 AABB 收集（沿 MatrixTransform 累乘局部矩阵，与 backend collect_draw_items 同语义）。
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
                const asg::vec3 w = world * v;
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
    // 实例化（v6 `V6.5` 收口）：逐实例 `T·R·S` 都贡献包围盒（与展开成 N 个 MT 一致）——否则实例
    // 铺开的范围会被漏掉、相机取景过窄。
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

// 把整棵场景树（真实资产）的材质挂上指定用户 shader —— `--scene t1mr` 用。
// 只为**已有材质**的几何设置：没有材质的几何保持既有回退语义（`double_sided` 等缺省与
// "无 material" 不同，凭空造一个 Material 会改变剔除行为 → 基线不再可比）。
void set_material_shader_rec(asg::Node& node, const char* shader)
{
    if (auto* geometry = dynamic_cast<asg::Geometry*>(&node))
    {
        if (geometry->material)
        {
            geometry->material->shader = shader;
        }
        return;
    }
    if (auto* group = dynamic_cast<asg::Group*>(&node))
    {
        for (const auto& child : group->children())
        {
            if (child)
            {
                set_material_shader_rec(*child, shader);
            }
        }
    }
}

// 清除整棵场景树的**遮蔽贴图 + 法线贴图**（`occlusion_image` / `normal_image` 置空，强度复位
// 规范默认）—— `--scene t1mr` 专用。
//
// 为什么必须清（2026-10-12 实测 + v6 批次 3 步 2 追加）：T1 ABI **既不暴露遮蔽也不暴露法线**
// （`AsgFragmentIn` 无 AO / 法线成员，决策 N4 / D82）⇒ 内置 PS 会分别乘 `lerp(1, tex.r, strength)`
// 与做切线空间扰动，而 T1 复刻两者都不做；ToyCar 的 glTF **自带 `occlusionTexture` 与
// `normalTexture`** ⇒ `t1mr` 的"内置 vs 复刻"在**四端同时**不逐位一致（遮蔽实测 max=72 /
// 超限 1.82% / maxblob 0.67%，四端全红）。
// 把这两个自由度**中性化**（无贴图 ⇒ 遮蔽绑白层 `.r = 1` ⇒ 乘 1；法线折算强度 0 ⇒ 直接返回几何
// 法线）后，`t1mr` 才回到它要测的那**一个**变量（`asg_sample_mr` 的真贴图路径，含 GL 端第三个
// array 与 ATTRIB9 折入）。遮蔽 / 法线自身的整链判据由 `--scene ao` / `aobase` /
// `normal` / `normalbase` 承担，不在此重复。
void clear_normal_occlusion_rec(asg::Node& node)
{
    if (auto* geometry = dynamic_cast<asg::Geometry*>(&node))
    {
        if (geometry->material)
        {
            geometry->material->occlusion_image = {};
            geometry->material->occlusion_strength = 1.0f;
            geometry->material->normal_image = {};
            geometry->material->normal_scale = 1.0f;
        }
        return;
    }
    if (auto* group = dynamic_cast<asg::Group*>(&node))
    {
        for (const auto& child : group->children())
        {
            if (child)
            {
                clear_normal_occlusion_rec(*child);
            }
        }
    }
}

// 单位立方体 + 指定主色 + 径向外法线（与 material_diff 同一做法：法线折进顶点，
// 保证 GL 与现代化端在光照下有可比像素）。
asg::ref_ptr<asg::Geometry> make_colored_box(asg::vec4 factor)
{
    auto geometry = asg::create_box();
    auto* vertices = dynamic_cast<asg::Vec3Array*>(geometry->vertex_array.get());
    if (vertices != nullptr)
    {
        auto normals = asg::Vec3Array::create(static_cast<uint32_t>(vertices->size()));
        for (size_t i = 0; i < vertices->size(); ++i)
        {
            (*normals)[i] = asg::normalize((*vertices)[i]);
        }
        geometry->normal_array = normals;
    }
    auto material = asg::Material::create();
    material->base_color_factor = factor;
    // 显式取电介质：这些程序化几何没有 PBR 信息，本组用例意在区分 **base color**（全金属会让
    // 漫反射归零、颜色只以反射色调体现，削弱该意图）。与 `Material::metallic_factor` 的构造默认
    // （0.0）一致，此处**显式写出**是为了让"本场景要电介质"这件事在阅读时可见、不依赖别处默认值。
    material->metallic_factor = 0.0f;
    geometry->material = material;
    return geometry;
}

// ---------------------------------------------------------------------------
// v6 `V6.6`「单面剔除」判别场景（开放面片 A/B，2026-10-14）
// ---------------------------------------------------------------------------
// 一块**水平开放四边形**（2 个三角形，落在 y=0 平面）。`front_facing_from_above` 决定**绕序**：
// true ⇒ 几何法线（右手定则）朝 **+Y**（从上方看是正面）；false ⇒ 朝 −Y（从上方看是**背面**）。
// 着色法线一律折成 **+Y**（朝上方相机）—— 法线是**独立**的顶点数据、与绕序无关 ⇒ 两块面片受光
// 完全一致，"画面差在哪"就**只**剩"哪一块被剔除"，判据里不含第二个变量。
//
// ⚠️ **为什么用开放面片、而不是封闭体**（这一步是 `V6.6` 的硬前置）：封闭体上"剔除前后画面
//    必然相同"（背面被正面挡住）⇒ **零判别力**，既可能对也可能错。这是 2026-09-15 实测撞回来的
//    教训（`troubleshooting/gl_backend.md` §8.10：封闭体上改动前后逐位相同、`over=0.1940%`
//    一字未变）。而**轨道相机的 y 分量恒为正**（`orbit_dir0` 的 y=0.35；`aim_orbit_camera` 只绕
//    **世界 Y 轴**转，仰角不变）⇒ 三个视角**始终在面片上方** ⇒ "从上方看是背面"的那一块
//    **每个视角都被剔除** ⇒ 与基线必然不同、且差值 = 一整块面片的面积（不是几个像素）。
asg::ref_ptr<asg::Geometry> make_backface_quad(bool front_facing_from_above)
{
    // 半宽 1.6：面片在 19° 仰角下投影成一条"薄片"，尺寸取大一些让差区在 1280×720 上足够醒目
    //（实测半宽 1.0 时差区只有 0.30%，1.6 时 ≈0.75%）。
    auto vertices = asg::Vec3Array::create({asg::vec3{-1.6f, 0.0f, -1.6f}, asg::vec3{1.6f, 0.0f, -1.6f},
                                            asg::vec3{1.6f, 0.0f, 1.6f}, asg::vec3{-1.6f, 0.0f, 1.6f}});
    auto texcoords = asg::Vec2Array::create({asg::vec2{0.0f, 0.0f}, asg::vec2{1.0f, 0.0f},
                                             asg::vec2{1.0f, 1.0f}, asg::vec2{0.0f, 1.0f}});
    auto normals = asg::Vec3Array::create(4u);
    for (auto& normal : *normals)
    {
        normal = asg::vec3{0.0f, 1.0f, 0.0f};
    }
    // 绕序：顶点序 `[0,1,2]` 的几何法线 = (p1−p0)×(p2−p0) = **−Y**（即"从上方看是背面"）⇒ 取反序
    // 即得 +Y。两块面片**只差这一处索引顺序**。
    auto indices = front_facing_from_above ? asg::UShortArray::create({0u, 2u, 1u, 0u, 3u, 2u})
                                          : asg::UShortArray::create({0u, 1u, 2u, 0u, 2u, 3u});

    auto geometry = asg::Geometry::create();
    geometry->vertex_array = vertices;
    geometry->tex_coord_array = texcoords;
    geometry->normal_array = normals;
    geometry->indices = indices;

    auto material = asg::Material::create();
    material->base_color_factor = asg::vec4{0.85f, 0.85f, 0.85f, 1.0f};
    material->metallic_factor = 0.0f; // 电介质（同 `make_colored_box` 的理由）
    material->double_sided = true;    // 由 `build_backface` 按 A/B 覆盖
    geometry->material = material;
    return geometry;
}

// 同一几何 / 相机 / 灯光，**只有 `double_sided` 一个自由度**：主场景（`double_sided=false`）配
// 副本基线（`=true`）+ `--expect-replica differ` ⇒ 断言"**剔除确实吃掉了那块背面面片**"。
//
// ⚠️ **它防的是什么**（与 `build_occlusion` 同一条理由）：四端对拍只能判"四端一致" —— 若剔除在
//    四端**同时**静默失效（`CullMode` 被写回 `NONE`、GL 的 `SV_IsFrontFace` 变体选错/被绕过、
//    `PBR_PSOKey` 里 `double_sided` 维度丢失 ⇒ 全是双面 PSO），四端会**一起**退回"双面"画面
//    ⇒ 跨端依旧一致、门禁全绿、**一条告警都没有**。本场景是唯一能抓住这种「共同静默失效」的判据。
//    （`backlog.md` P2-7 的"遗留（可选）"、`planning/target_format_mapping.md` §3.12 均登记了这条缺口。）
// ---------------------------------------------------------------------------
// 场景：**阴影**（`docs/planning/shadows.md` §6 的判据场景）
// ---------------------------------------------------------------------------
// 一块**地板** + 一块**悬空面片** + 一盏**斜射有向光**。
//
// 为什么必须专用场景：阴影要"投在东西上"才看得见。现有场景（`toycar` 等）的地面远大于
// 阴影图的正交视锥（视锥按场景包围球收紧）⇒ 地面像素全部落在 `uv ∉ [0,1]`，走"视锥外视为受光"
// 的早退分支 ⇒ **肉眼一条影子都看不到**（实测），尽管阴影链路已经在工作。
//
// 几何刻意都取**水平四边形**：悬空片投在地板上的影子是**矩形**、位置可解析预测
// ⇒ 既能肉眼判断"影子在不在、方向对不对"，将来接 CPU oracle 时也能算出每个像素的期望值。
asg::ref_ptr<asg::Geometry> make_shadow_quad(float half, const asg::vec3& color)
{
    auto vertices = asg::Vec3Array::create({asg::vec3{-half, 0.0f, -half}, asg::vec3{half, 0.0f, -half},
                                            asg::vec3{half, 0.0f, half}, asg::vec3{-half, 0.0f, half}});
    auto normals = asg::Vec3Array::create(4u);
    for (auto& normal : *normals)
    {
        normal = asg::vec3{0.0f, 1.0f, 0.0f}; // 朝上 ⇒ 从上方受光
    }
    auto texcoords = asg::Vec2Array::create(
        {asg::vec2{0.0f, 0.0f}, asg::vec2{1.0f, 0.0f}, asg::vec2{1.0f, 1.0f}, asg::vec2{0.0f, 1.0f}});
    // 绕序取反序 ⇒ 几何法线朝 +Y（与上面折入的着色法线一致）
    auto indices = asg::UShortArray::create({0u, 2u, 1u, 0u, 3u, 2u});

    auto geometry = asg::Geometry::create();
    geometry->vertex_array = vertices;
    geometry->normal_array = normals;
    geometry->tex_coord_array = texcoords;
    geometry->indices = indices;

    auto material = asg::Material::create();
    material->base_color_factor = asg::vec4{color.x, color.y, color.z, 1.0f};
    material->metallic_factor = 0.0f; // 电介质（同其它程序化几何的理由）
    material->double_sided = true;    // 相机可能从下方掠过，避免整块消失
    geometry->material = material;
    return geometry;
}

SceneSetup build_shadow(float aspect)
{
    auto root = asg::Group::create();

    // 地板：半宽 2（4×4），y = 0，灰白 ⇒ 影子的明暗对比明显
    auto floor = asg::MatrixTransform::create(asg::translate(asg::vec3{0.0f, 0.0f, 0.0f}));
    floor->add_child(make_shadow_quad(2.0f, asg::vec3{0.8f, 0.8f, 0.8f}));
    root->add_child(floor);

    // 悬空遮挡片：半宽 0.5，抬到 y = 1.0 ⇒ 影子落在地板中央（光斜射 ⇒ 影子略偏移）
    // 立方体**坐在**地板上（边长 1 ⇒ 中心 y = 0.5）：影子与本体相连。
    // 之前放在 y = 1.0（悬空）⇒ 影子与本体断开、看着像浮在空中（用户实测反馈"奇怪"）。
    auto occluder = asg::MatrixTransform::create(asg::translate(asg::vec3{0.0f, 0.5f, 0.0f}));
    // 用**立方体**而不是平面片：立方体有"侧面对光掠射"的情形，
    // 正好能抓"自身接受自身阴影（acne）"这一类问题（用户肉眼在 viewer 里就是看到这个）。
    auto box = asg::create_box();
    auto box_material = asg::Material::create();
    box_material->base_color_factor = asg::vec4{0.90f, 0.45f, 0.30f, 1.0f};
    box_material->metallic_factor = 0.0f;
    box->material = box_material;
    occluder->add_child(box);
    root->add_child(occluder);

    SceneSetup setup;
    setup.scene = root;

    // 唯一光源：斜射有向光（方向朝下、带水平分量 ⇒ 影子会偏出去，方向对不对一眼可辨）
    auto light = asg::DirectionalLight::create();
    light->color = asg::vec3{1.0f, 1.0f, 1.0f};
    light->intensity = 1.0f;
    light->direction = asg::normalize(asg::vec3{0.35f, -1.0f, 0.25f});
    light->cast_shadow = true;
    setup.extra_lights.push_back(light);

    setup.camera = make_orbit_camera(asg::vec3{0.0f, 0.5f, 0.0f}, 6.0f, aspect, &setup);
    // TEMP（近距离复现用户截图）：`ASG_SHADOW_CLOSE=1` 把机位拉近到立方体前上方。
    if (std::getenv("ASG_SHADOW_CLOSE") != nullptr)
    {
        setup.camera->set_look_at(asg::vec3{1.45f, 1.25f, 1.85f}, asg::vec3{0.0f, 0.5f, 0.0f},
                                  asg::vec3{0.0f, 1.0f, 0.0f});
    }
    return setup;
}

SceneSetup build_backface(float aspect, bool double_sided)
{
    auto root = asg::Group::create();

    // 两块面片左右排开（x = ∓1.8，半宽 1.6 ⇒ 中间留缝 0.4，互不遮挡）：
    //   +x 那块 = **正面朝上**（任何视角都看得见）；−x 那块 = **背面朝上**（剔除档下整块消失）。
    // 两块都留着（而不是只放背面那块）：一旦哪天"正面也被剔掉"（绕序/前后判定整体反了），
    // 画面**同样**会与基线不同 —— 只放一块时这种情况与"剔除正常工作"**无法区分**。
    const float offsets[2] = {-1.8f, 1.8f};
    const bool front_facing[2] = {false, true};
    for (int i = 0; i < 2; ++i)
    {
        auto mt = asg::MatrixTransform::create(asg::translate(asg::vec3{offsets[i], 0.0f, 0.0f}));
        auto geometry = make_backface_quad(front_facing[i]);
        geometry->material->double_sided = double_sided;
        mt->add_child(geometry);
        root->add_child(mt);
    }

    SceneSetup setup;
    setup.scene = root;
    setup.camera = make_orbit_camera(asg::vec3{0.0f, 0.0f, 0.0f}, 6.0f, aspect, &setup);
    return setup;
}

// ---------------------------------------------------------------------------
// v6 批次 1「半透明 · MASK 档」演示 / 对拍场景
// ---------------------------------------------------------------------------

// 带 **alpha 通道** 的程序化棋盘（4 像素格：半数为 alpha=0 的"孔洞"）。
// ⚠️ 采样器必须 `Nearest`：若用 Linear/三线性，mip 与双线性会把 alpha 插值到 0~1 之间，
//    "二值裁剪"就退化成"阈值边缘随 mip 漂移"——判据会变成对 mip 选择的间接测试，失去意义。
asg::ref_ptr<asg::Image> make_alpha_checker_image()
{
    constexpr std::uint32_t k_size = 16u;
    auto pixels = asg::UBVec4Array2D::create(k_size, k_size);
    auto* bytes = reinterpret_cast<std::uint8_t*>(pixels->data());
    for (std::uint32_t y = 0; y < k_size; ++y)
    {
        for (std::uint32_t x = 0; x < k_size; ++x)
        {
            const std::size_t i = static_cast<std::size_t>(y) * k_size + x;
            const bool hole = (((x / 4u) + (y / 4u)) % 2u) == 0u;
            bytes[i * 4u + 0] = 60u;  // R
            bytes[i * 4u + 1] = 140u; // G
            bytes[i * 4u + 2] = 220u; // B
            bytes[i * 4u + 3] = hole ? 0u : 255u; // A：**裁剪的输入**
        }
    }
    pixels->properties.format = 37u; // VK_FORMAT_R8G8B8A8_UNORM（与 io / 桥仓同一约定）
    return asg::Image::create(pixels);
}

// 一块"贴 alpha 棋盘"的面板（复用 `make_colored_box` 的几何 + 径向外法线）。
asg::ref_ptr<asg::Geometry> make_alpha_panel(const asg::ref_ptr<asg::Image>& image, asg::AlphaMode mode,
                                             float cutoff)
{
    auto geometry = make_colored_box(asg::vec4{1.0f, 1.0f, 1.0f, 1.0f});
    auto sampler = asg::Sampler::create();
    sampler->mag_filter = asg::Filter::Nearest; // 见 `make_alpha_checker_image` 的说明
    sampler->min_filter = asg::Filter::Nearest;
    sampler->address_mode_u = asg::AddressMode::ClampToEdge;
    sampler->address_mode_v = asg::AddressMode::ClampToEdge;
    geometry->material->sampler = sampler;
    geometry->material->base_color_image = image;
    geometry->material->alpha_mode = mode;
    geometry->material->alpha_cutoff = cutoff;
    geometry->material->double_sided = true; // 盒子内壁也可见（不引入剔除变量）
    return geometry;
}

// 一块"可半透"的面板（步骤 2 BLEND 档用）：几何同 `make_colored_box`，只按参数设模式 / 主色 alpha。
// 无贴图 ⇒ `albedo.a` 取白纹理的 1.0 ⇒ 输出 alpha = **主色系数 .a**（glTF 语义：贴图 .a × 系数 .a）。
asg::ref_ptr<asg::Geometry> make_blend_panel(const asg::vec4& factor, asg::AlphaMode mode)
{
    auto geometry = make_colored_box(factor);
    geometry->material->alpha_mode = mode;
    // 单面（见 `build_alpha_blend` 注释 ②：双面 + 关深度写 ⇒ 自重叠脏像素）
    geometry->material->double_sided = false;
    return geometry;
}

// v6 批次 1 **步骤 2（BLEND 档）**演示 / 对拍场景：**三层半透明片沿视线前后错开**
//
//   三片 `BLEND` 面板：沿 z 前后错开（z = -1 / 0 / +1）+ 轻微横向偏移 ⇒ 屏幕上**部分重叠**
//   ⇒ 重叠区的颜色**取决于绘制顺序**（先远后近才是正确叠加）。背后的天空即"被透出的东西"。
//
// ⚠️ **两处刻意的取舍（都实测踩过，勿回退）**：
//   ① **不设背景板**：早期版本在 z=-3 放了一块大背景板，结果多视角环绕到**板后**时被它挡住
//      ⇒ 那些视角两幅图必然相同 ⇒ `--expect-replica differ` 判失败（假红）。去掉后每片都透天空。
//   ② **面板单面（`double_sided = false`）**：透明档**关深度写**，双面几何的**背面会盖住正面**
//      （alpha=1 时混合 = 替换）⇒ 自重叠出脏像素 ⇒ `alphablend1` 的"与不透明逐位相同"判失败。
//      单面凸立方体每个像素只被**一个正面**覆盖（且任意方位都有正面朝外）⇒ 既无自重叠又不消失。
//
// 两个判据场景（配副本基线 = 面板全 OPAQUE 的同一场景）：
//   - `alphablend`  alpha = 0.5 ⇒ 与基线**必须不同**（混合确实改变了画面）；
//   - `alphablend1` alpha = 1.0 ⇒ 与基线**必须逐位相同**（`src.a = 1` 时混合是恒等变换
//     ⇒ "开了混合但没真半透"不该动任何像素 ⇒ 对既有场景零扰动的**反证**）。
//
// ⚠️ **判据边界（如实记录）**：四端一致只能判"四端用同一顺序"，**判不了顺序本身是否正确**
//     —— 顺序错时四端会同错且仍彼此一致。顺序的正确性由本场景的**重叠区**在图上肉眼可验
//     （近处片压住远处片）；若要机器判，需要一张 CPU 侧算好的参考色（记 backlog）。
SceneSetup build_alpha_blend(float aspect, bool blend_panels, float panel_alpha)
{
    auto root = asg::Group::create();

    // 三片：颜色不同（红/绿/蓝）、alpha 由 `panel_alpha` 给；沿 z 前后错开 + 轻微横向偏移
    // ⇒ 屏幕上**相邻且部分重叠**，重叠区即"顺序敏感区"。
    const asg::vec4 colors[3] = {asg::vec4{0.90f, 0.20f, 0.20f, panel_alpha},
                                 asg::vec4{0.20f, 0.85f, 0.30f, panel_alpha},
                                 asg::vec4{0.25f, 0.35f, 0.95f, panel_alpha}};
    const float z_positions[3] = {-1.0f, 0.0f, 1.0f};
    for (int i = 0; i < 3; ++i)
    {
        const asg::vec3 position{static_cast<float>(i - 1) * 0.55f, 0.0f, z_positions[i]};
        auto mt = asg::MatrixTransform::create(asg::translate(position) *
                                               asg::scale(asg::vec3{1.7f, 1.7f, 0.05f}));
        mt->add_child(make_blend_panel(colors[i],
                                       blend_panels ? asg::AlphaMode::Blend : asg::AlphaMode::Opaque));
        root->add_child(mt);
    }

    SceneSetup setup;
    setup.scene = root;
    setup.camera = make_orbit_camera(asg::vec3{0.0f, 0.0f, 0.0f}, 4.0f, aspect, &setup);
    return setup;
}

// ---------------------------------------------------------------------------
// 场景 ⑧：v6 批次 3 步 1「遮蔽（occlusionTexture）」A/B 断言场景
// ---------------------------------------------------------------------------

// 程序化**遮蔽贴图**（32×32，R 通道 = 0 全黑 ⇒ 环境 / 间接光被**完全遮蔽**）。
// ⚠️ 三点设计依据：
//   ① R 取 **0** 而非中间值：遮蔽以 `lerp(1, r, strength)` **只作用在环境 / 间接光项**上
//      （glTF 语义，直接光一律不乘）。只有 R=0 才能把"环境项的全部贡献"拉成稳定可见的差异 ——
//      真实资产的 AO 贴图普遍偏白（ToyCar 实测 mean 只差 0.08/255），拿它当判据会**平凡相同**
//      而被 `--expect-replica differ` 判失败（假红）。
//   ② G/B/A 无意义（PS 只取 `.r`），填 255 仅为看图时与黑区分。
//   ③ 采样器 `Nearest` + `ClampToEdge`：均匀贴图下非必需，但**去掉 mip / 插值变量** ⇒ 判据只测
//      "遮蔽有没有送进 shader"，不掺过滤行为（与 `make_alpha_checker_image` 同一取舍）。
asg::ref_ptr<asg::Image> make_occlusion_image()
{
    constexpr std::uint32_t k_size = 32u;
    auto pixels = asg::UBVec4Array2D::create(k_size, k_size);
    auto* bytes = reinterpret_cast<std::uint8_t*>(pixels->data());
    for (std::size_t i = 0; i < static_cast<std::size_t>(k_size) * k_size; ++i)
    {
        bytes[i * 4u + 0] = 0u;   // R = 遮蔽因子（0 = 完全遮蔽环境 / 间接光）
        bytes[i * 4u + 1] = 255u; // G（PS 未用）
        bytes[i * 4u + 2] = 255u; // B（PS 未用）
        bytes[i * 4u + 3] = 255u; // A（PS 未用）
    }
    pixels->properties.format = 37u; // VK_FORMAT_R8G8B8A8_UNORM（**线性**数据贴图，同 MR 约定）
    return asg::Image::create(pixels);
}

// 一块"可挂 / 不挂遮蔽"的面板：几何与 `make_colored_box` 完全一致（含径向外法线），只差
// `occlusion_image` —— A/B 两版之间**只有这一个自由度**。`occlusion` 为空 ⇒ 不挂（= 基线）。
asg::ref_ptr<asg::Geometry> make_occlusion_panel(const asg::ref_ptr<asg::Image>& occlusion)
{
    auto geometry = make_colored_box(asg::vec4{0.82f, 0.82f, 0.82f, 1.0f});
    if (occlusion)
    {
        auto sampler = asg::Sampler::create();
        sampler->mag_filter = asg::Filter::Nearest; // 见 `make_occlusion_image` 依据 ③
        sampler->min_filter = asg::Filter::Nearest;
        sampler->address_mode_u = asg::AddressMode::ClampToEdge;
        sampler->address_mode_v = asg::AddressMode::ClampToEdge;
        geometry->material->sampler = sampler;
        geometry->material->occlusion_image = occlusion;
        geometry->material->occlusion_strength = 1.0f; // 规范默认；显式写出以示"不掺别的变量"
    }
    return geometry;
}

// 同一几何 / 相机 / 灯光，只有 `occlusion_image` 挂与不挂之别。配副本基线
// （`with_occlusion = false`）+ `--expect-replica differ` ⇒ 断言"**遮蔽确实改变了画面**"。
//
// ⚠️ **它防的是什么**：四端对拍只能判"四端一致"。若遮蔽在**四端同时失效**（字段读丢、slice
//    取错、SRB 未绑、`lerp` 被简化成恒等……），四端会**一起**退回"无遮蔽"画面 ⇒ 跨端依旧一致、
//    门禁全绿，**一条告警都不会有**。本场景是唯一能抓住这种「共同静默失效」的判据
//    （`docs/planning/normal_ao.md` §7 判据 ②；手法同 C51 半透明 `gpu_alpha_blend_diff`）。
//    反向的"零扰动"（无遮蔽贴图时画面逐位不变）由既有**全部**场景覆盖 —— 它们都不挂遮蔽贴图。
SceneSetup build_occlusion(float aspect, bool with_occlusion)
{
    auto root = asg::Group::create();

    // 贴图**只建一次**、三块面板共享同一指针（避免同一张图进 array 多层 / 现代端重复建纹理）。
    const asg::ref_ptr<asg::Image> occlusion =
        with_occlusion ? make_occlusion_image() : asg::ref_ptr<asg::Image>{};

    // 三块不同位置的立方面板：法线朝向不同 ⇒ 环境项（漫反射 IBL）在各自表面的贡献占比不同，
    // 遮蔽的可见量也随之不同 —— 让整幅画面都参与判定，而非只依赖单一朝向。
    const asg::vec3 positions[3] = {asg::vec3{-1.7f, 0.0f, 0.0f}, asg::vec3{0.0f, 0.0f, 0.0f},
                                    asg::vec3{1.7f, 0.0f, 0.0f}};
    for (int i = 0; i < 3; ++i)
    {
        auto mt = asg::MatrixTransform::create(asg::translate(positions[i]) *
                                               asg::scale(asg::vec3{1.6f, 1.6f, 1.6f}));
        mt->add_child(make_occlusion_panel(occlusion));
        root->add_child(mt);
    }

    SceneSetup setup;
    setup.scene = root;
    setup.camera = make_orbit_camera(asg::vec3{0.0f, 0.0f, 0.0f}, 6.0f, aspect, &setup);
    return setup;
}

// ---------------------------------------------------------------------------
// 场景 ⑨：v6 批次 3 步 2「法线贴图（normalTexture）」A/B 断言场景
// ---------------------------------------------------------------------------

// 程序化**法线贴图**（32×32，**均匀**切线空间扰动法线）。
// ⚠️ 三点设计依据（同 `make_occlusion_image` 的范式）：
//   ① 取**均匀**像素而非棋盘 / 噪声：判据只测"法线贴图有没有送进 shader 并扰动法线"，
//      不掺"UV 映射对不对"（那是 checker / 真实资产的活）。
//   ② 取 RGB = (220, 170, 235) ⇒ 解包 `2·rgb − 1 ≈ (0.725, 0.333, 0.843)`：长度 ≈ 1.012、
//      与正法线 (0,0,1) 夹角 ≈ **32°** —— 足够让光照明显改变（`differ` 判据稳），又不会把法线
//      转到背面（看着离谱，且易踩 N·L 边界）。
//      ⚠️ **不能**取 (128,128,255)（= "正法线"）：那是**恒等变换** ⇒ 与基线**必然相同**
//      ⇒ `--expect-replica differ` 会平凡失败。
//   ③ 采样器 `Nearest` + `ClampToEdge`：均匀贴图下非必需，但**去掉 mip / 插值变量** ⇒ 判据只测
//      "扰动有没有生效"（同 `make_occlusion_image` 依据 ③）。
//   ④ 格式 `RGBA8_UNORM`（非 sRGB）：法线是**线性数据**，按 sRGB 采会解码歪掉扰动方向。
asg::ref_ptr<asg::Image> make_normal_image()
{
    constexpr std::uint32_t k_size = 32u;
    auto pixels = asg::UBVec4Array2D::create(k_size, k_size);
    auto* bytes = reinterpret_cast<std::uint8_t*>(pixels->data());
    for (std::size_t i = 0; i < static_cast<std::size_t>(k_size) * k_size; ++i)
    {
        bytes[i * 4u + 0] = 220u; // R：切线空间 x
        bytes[i * 4u + 1] = 170u; // G：切线空间 y（glTF 切线空间约定：+Y 向上，OpenGL 风格）
        bytes[i * 4u + 2] = 235u; // B：切线空间 z（≈ +1 = 正法线方向）
        bytes[i * 4u + 3] = 255u; // A（PS 未用）
    }
    pixels->properties.format = 37u; // VK_FORMAT_R8G8B8A8_UNORM（**线性**数据贴图，同 MR 约定）
    return asg::Image::create(pixels);
}

// 一块"可挂 / 不挂法线贴图"的面板：几何与 `make_colored_box` 完全一致（含 UV + 径向外法线），
// 只差 `normal_image` —— A/B 两版之间**只有这一个自由度**。空 ⇒ 不挂（= 基线）。
asg::ref_ptr<asg::Geometry> make_normal_panel(const asg::ref_ptr<asg::Image>& normal)
{
    auto geometry = make_colored_box(asg::vec4{0.82f, 0.82f, 0.82f, 1.0f});
    if (normal)
    {
        auto sampler = asg::Sampler::create();
        sampler->mag_filter = asg::Filter::Nearest; // 见 `make_normal_image` 依据 ③
        sampler->min_filter = asg::Filter::Nearest;
        sampler->address_mode_u = asg::AddressMode::ClampToEdge;
        sampler->address_mode_v = asg::AddressMode::ClampToEdge;
        geometry->material->sampler = sampler;
        geometry->material->normal_image = normal;
        geometry->material->normal_scale = 1.0f; // 规范默认；显式写出以示"不掺别的变量"
    }
    return geometry;
}

// 同一几何 / 相机 / 灯光，只有 `normal_image` 挂与不挂之别。配副本基线（`with_normal = false`）
// + `--expect-replica differ` ⇒ 断言"**法线贴图确实改变了画面**"。
//
// ⚠️ **它防的是什么**（同 `build_occlusion`）：四端对拍只能判"四端一致"。若法线扰动在**四端同时
//    失效**（字段读丢、slice 取错、SRB 未绑、TBN 退化成恒等、`scale` 恒 0……），四端会**一起**
//    退回"无法线贴图"画面 ⇒ 跨端依旧一致、门禁全绿、**一条告警都没有**。本场景是唯一能抓住
//    这种「共同静默失效」的判据（`docs/planning/normal_ao.md` §7 判据 ②）。
//    反向的"零扰动"（无法线贴图时画面逐位不变）由既有**全部**场景覆盖 —— 它们都不挂法线贴图，
//    且 `effective_normal_scale` 会把强度算成 0 ⇒ `asg_normal_map` 首行直接返回几何法线。
//
// ⚠️ **TBN 是屏幕导数（`B` 路线）⇒ 本场景同时是 GL `ddy` 符号约定的回归断言**：GL 若漏了对
//    `ddy` 取反，T / B 反向 ⇒ 扰动镜像 ⇒ 与其余三端**像素不同**（`gpu_rg_normal_gl` 变红）。
SceneSetup build_normal(float aspect, bool with_normal)
{
    auto root = asg::Group::create();

    // 贴图**只建一次**、三块面板共享同一指针（避免同一张图进 array 多层 / 现代端重复建纹理）。
    const asg::ref_ptr<asg::Image> normal = with_normal ? make_normal_image() : asg::ref_ptr<asg::Image>{};

    // 三块不同位置的立方面板：法线朝向不同 ⇒ 切线空间扰动落到世界空间的方向不同，三块各自
    // 的明暗变化也不同 —— 让整幅画面都参与判定，而非只依赖单一朝向（同 AO 的取舍）。
    const asg::vec3 positions[3] = {asg::vec3{-1.7f, 0.0f, 0.0f}, asg::vec3{0.0f, 0.0f, 0.0f},
                                    asg::vec3{1.7f, 0.0f, 0.0f}};
    for (int i = 0; i < 3; ++i)
    {
        auto mt = asg::MatrixTransform::create(asg::translate(positions[i]) *
                                               asg::scale(asg::vec3{1.6f, 1.6f, 1.6f}));
        mt->add_child(make_normal_panel(normal));
        root->add_child(mt);
    }

    SceneSetup setup;
    setup.scene = root;
    setup.camera = make_orbit_camera(asg::vec3{0.0f, 0.0f, 0.0f}, 6.0f, aspect, &setup);
    return setup;
}

// 场景 ⑦：**三联对照**（同一张 alpha 贴图、同一几何、同一相机，只有材质模式/阈值不同）
//
//   [左] `OPAQUE`                —— 基线：alpha 被忽略 ⇒ **一个洞都没有**
//   [中] `MASK` + `cutoff`       —— 二值裁剪 ⇒ alpha=0 的格子**被裁掉**（硬边孔洞）
//   [右] `MASK` + `cutoff = 0`   —— 恒不触发 ⇒ 与左**逐位相同**（零扰动的可见形式）
//
// 为什么把三块放进**同一张图**：让"裁剪确实生效"与"非 MASK 零扰动"两条判据**肉眼可验**，
// 不依赖日志数字；逐位判定另由 `--expect-replica` 承担（见 CMakeLists 的 `gpu_alpha_mask*`）。
//
// `mask_panel = false` ⇒ 中块也用 `OPAQUE`（三块全基线）——这是副本对拍的**基线版**。
SceneSetup build_alpha_mask(float aspect, bool mask_panel, float cutoff)
{
    const auto image = make_alpha_checker_image();
    constexpr float k_spacing = 1.8f;

    auto root = asg::Group::create();
    for (int i = 0; i < 3; ++i)
    {
        // 0 = 基线（恒 OPAQUE）；1 = 变体（受 `mask_panel`/`cutoff` 控制）；2 = 恒 `MASK` + 0（恒不裁剪）
        const asg::AlphaMode mode = (i == 0) ? asg::AlphaMode::Opaque
                                             : (mask_panel ? asg::AlphaMode::Mask : asg::AlphaMode::Opaque);
        const float panel_cutoff = (i == 2) ? 0.0f : cutoff;
        const asg::vec3 position{(static_cast<float>(i) - 1.0f) * k_spacing, 0.0f, 0.0f};
        auto mt = asg::MatrixTransform::create(asg::translate(position));
        mt->add_child(make_alpha_panel(image, mode, panel_cutoff));
        root->add_child(mt);
    }

    SceneSetup setup;
    setup.scene = root;
    setup.camera = make_orbit_camera(asg::vec3{0.0f, 0.0f, 0.0f}, k_spacing * 2.0f, aspect, &setup);
    return setup;
}

// v7 `V7.5`：当前帧的动画时间（`build_scene_setup` 从选项写入，`build_toycar` 消费）。
float g_animation_time = 0.0f;

// 场景 ①：ToyCar（glTF，真实资产；emissive 贴图留待 F.2 消费，本步只用 base color）。
// v7 M4：`--expect-replica` 时把**材质扩展因子**（sheen / unlit）归零后再渲染。
//
// 为什么必须这样：replica 对拍的另一侧是**冻结 ABI** 的 `asg_pbr()`（`decisions.md D82`），
// 它的签名里**没有**扩展参数 ⇒ 内置材质一旦给扩展着色，两边必然不同（实测 ToyCar 资产自带
// `KHR_materials_sheen = (1,0,0)/0.5` ⇒ 2.94% 像素差异、max=144、成片）。
// 这是**契约差异**，不是渲染 bug；扩展本身由 `gpu_sheen_changes` / `gpu_unlit_changes` 单独守。
static bool g_zero_material_extensions = false;

bool build_toycar(const std::string& model_path, float aspect, SceneSetup& out)
{
    // 资产随 exe 部署（CMake POST_BUILD copy_directory）：优先按可执行文件目录解析，
    // 使工具在任意工作目录下都能跑（相对 cwd 的路径在 IDE/CI 下不可靠）。
    asg::Path model_file(model_path);
    const asg::Path exe_candidate = asg::file_path(asg::executable_file_path()) / asg::Path(model_path);
    if (asg::file_exists(exe_candidate))
    {
        model_file = exe_candidate;
    }

    // v6「asg × glTF 强绑定」：**glTF 走原生读器**（`GltfReaderWriter`）⇒ 对拍场景与库内测试
    // **同一条读路径**。数据桥（assimp，非 glTF 格式）已整体摘除 ⇒ 本工具只吃 glTF。
    auto options = asg::IoOptions::create(asg::GltfReaderWriter::create());
    // v7 `V7.5`：`--time` 驱动节点 TRS 动画。
    // 动画**随模型走**（读器把 `AnimationGroup` 节点挂进场景图，对齐 `vsg::AnimationGroup`）⇒
    // 这里不再需要侧通道，也不存在"二次读取写进另一份场景图"的坑（那条坑曾让画面纹丝不动）。
    asg::ref_ptr<asg::Object> object = asg::read_gltf(model_file, {});
    if (object == nullptr)
    {
        asg::error("[scene_diff] failed to read '{}'", model_file.string());
        return false;
    }
    auto scene = object.cast<asg::Node>();
    if (!scene)
    {
        asg::error("[scene_diff] '{}' did not produce a scene node", model_path);
        return false;
    }

    // v7 M4：replica 对拍（内置 vs 冻结 ABI 的 `asg_pbr()`）之前，把**材质扩展因子**归零 ——
    // ABI 表达不了扩展，留着它们会让对拍必然失败（ToyCar 自带 sheen (1,0,0)/0.5）。
    if (g_zero_material_extensions)
    {
        const auto zero_extensions = [](const asg::Node& node, const auto& self) -> void
        {
            if (const auto* geometry = node.cast<const asg::Geometry>())
            {
                if (geometry->material != nullptr)
                {
                    geometry->material->sheen_color_factor = asg::vec3{0.0f, 0.0f, 0.0f};
                    geometry->material->sheen_roughness_factor = 0.0f;
                    geometry->material->unlit = false;
                }
            }
            if (const auto* group = node.cast<const asg::Group>())
            {
                for (const auto& child : group->children())
                {
                    if (child != nullptr)
                    {
                        self(*child, self);
                    }
                }
            }
        };
        zero_extensions(*scene, zero_extensions);
    }
    if (g_animation_time > 0.0f)
    {
        // 从场景图求值：递归找 `AnimationGroup`，各自用自己的绑定表（多模型互不串）。
        const std::size_t applied = asg::apply_animation(*scene, g_animation_time);
        asg::info("[scene_diff] 动画：time={} 秒 ⇒ 应用到 {} 条通道", g_animation_time, applied);
    }

    asg::vec3 mn{1e9f, 1e9f, 1e9f};
    asg::vec3 mx{-1e9f, -1e9f, -1e9f};
    if (!collect_bounds_rec(*scene, asg::mat4{}, mn, mx))
    {
        asg::error("[scene_diff] '{}' has no vertex data", model_path);
        return false;
    }
    const asg::vec3 center = (mn + mx) * 0.5f;
    const float radius = asg::length(mx - mn) * 0.5f;
    asg::info("[scene_diff] toycar AABB center=({:.2f},{:.2f},{:.2f}) radius={:.2f}", center.x, center.y,
              center.z, radius);

    out.scene = scene;
    out.camera = make_orbit_camera(center, radius, aspect, &out);
    return true;
}

// `--scene t1mr` 的**唯一**构建入口（主场景与副本基线都经此，保证两侧同一套自由度处理）：
//   `replica_shader = true`  → 挂 T1 复刻 shader（主场景）；
//   `replica_shader = false` → 保持内置材质（`Material::shader` 为空 = 副本基线）。
// 两者共同的前置 = **中性化遮蔽 + 法线贴图**（理由见 `clear_normal_occlusion_rec` 注释）。
bool build_t1mr(const std::string& model_path, float aspect, bool replica_shader, SceneSetup& out)
{
    if (!build_toycar(model_path, aspect, out))
    {
        return false;
    }
    clear_normal_occlusion_rec(*out.scene);
    if (replica_shader)
    {
        set_material_shader_rec(*out.scene, "user/t1_replica.hlsl");
        out.user_shader = "user/t1_replica.hlsl";
    }
    return true;
}

// 场景 ②：材质球矩阵（4×4 = 16 个立方体，base_color_factor 覆盖色相 × 亮度）。
asg::vec4 hsv_to_rgb(float h, float s, float v)
{
    const float i = std::floor(h * 6.0f);
    const float f = h * 6.0f - i;
    const float p = v * (1.0f - s);
    const float q = v * (1.0f - f * s);
    const float t = v * (1.0f - (1.0f - f) * s);
    switch (static_cast<int>(i) % 6)
    {
        case 0: return {v, t, p, 1.0f};
        case 1: return {q, v, p, 1.0f};
        case 2: return {p, v, t, 1.0f};
        case 3: return {p, q, v, 1.0f};
        case 4: return {t, p, v, 1.0f};
        default: return {v, p, q, 1.0f};
    }
}

SceneSetup build_materials(float aspect)
{
    constexpr int k_cols = 4;
    constexpr int k_rows = 4;
    constexpr float k_spacing = 1.7f;

    auto root = asg::Group::create();
    for (int row = 0; row < k_rows; ++row)
    {
        for (int col = 0; col < k_cols; ++col)
        {
            const float hue = static_cast<float>(col) / static_cast<float>(k_cols);
            const float value = 0.3f + 0.7f * static_cast<float>(row) / static_cast<float>(k_rows - 1);
            const asg::vec3 position{(static_cast<float>(col) - 1.5f) * k_spacing,
                                     (static_cast<float>(row) - 1.5f) * k_spacing, 0.0f};
            auto mt = asg::MatrixTransform::create(asg::translate(position));
            mt->add_child(make_colored_box(hsv_to_rgb(hue, 0.85f, value)));
            root->add_child(mt);
        }
    }

    SceneSetup setup;
    setup.scene = root;
    setup.camera = make_orbit_camera(asg::vec3{0.0f, 0.0f, 0.0f},
                                     (static_cast<float>(k_cols) + 1.0f) * k_spacing * 0.5f, aspect,
                                     &setup);
    return setup;
}

// 场景：**渲染分桶的可见效果**（v7 `V7.3`）。
//
// 三个**半透明**盒子沿视线由远到近错开、屏幕空间互相重叠。混合不可交换 ⇒ 绘制顺序会改变
// 最终颜色，所以这是"改 bin 必须看得见"的最小场景（不透明盒子的顺序对结果没有影响，测不出东西）。
//
// `swap_mid = true` 时把**中间**那个盒子的 bin 从 5 改成 20（其余完全不变）⇒ 两张图**必须不同**；
// 若相同 ⇒ bin 没生效（判据见 `gpu_bins_bin_has_effect`）。
SceneSetup build_bins(float aspect, bool swap_mid)
{
    struct BoxSpec
    {
        asg::vec3 position;
        asg::vec4 color;
        std::int32_t bin;
    };
    const BoxSpec boxes[] = {
        {asg::vec3{-0.55f, 0.0f, -2.0f}, asg::vec4{1.0f, 0.30f, 0.30f, 0.5f}, 0},  // 远
        {asg::vec3{0.00f, 0.0f, 0.0f}, asg::vec4{0.30f, 1.00f, 0.30f, 0.5f}, 5},   // 中
        {asg::vec3{0.55f, 0.0f, 2.0f}, asg::vec4{0.30f, 0.50f, 1.00f, 0.5f}, 10},  // 近
    };

    auto root = asg::Group::create();
    for (int i = 0; i < 3; ++i)
    {
        auto geometry = make_colored_box(boxes[i].color);
        if (geometry->material != nullptr)
        {
            geometry->material->alpha_mode = asg::AlphaMode::Blend; // 半透明 ⇒ 混合不可交换
        }
        auto mt = asg::MatrixTransform::create(asg::translate(boxes[i].position));
        mt->add_child(geometry);
        // `MatrixTransform : Group` ⇒ 分桶直接挂在物体节点上（整棵子树继承）。
        mt->set_render_bin((swap_mid && i == 1) ? 20 : boxes[i].bin);
        root->add_child(mt);
    }

    SceneSetup setup;
    setup.scene = root;
    setup.camera = make_orbit_camera(asg::vec3{0.0f, 0.0f, 0.0f}, 6.0f, aspect, &setup);
    return setup;
}

// 场景 ④/⑥：自定义着色程序（v4 F.4b-2 的 T2a / F.4b 的 T2b）——材质挂指定用户 shader 文件。
// 分轨由**文件自身**决定：含 `#pragma vertex` = T2b（用户 VS + 用户 PS），否则 T2a（内置 VS + 用户 PS）。
// ⚠️ GL 端**不支持**自定义 shader（会告警并回退内置）→ 该场景请在
//    `--backends vk,d3d12` 下判定（验证现代两端一致）；含 GL 跑时差异属预期。
SceneSetup build_custom(const char* shader, float aspect,
                        const asg::vec4& shader_params = asg::vec4{1.0f, 1.0f, 1.0f, 1.0f})
{
    constexpr int k_cols = 3;
    constexpr int k_rows = 3;
    constexpr float k_spacing = 2.0f;

    auto root = asg::Group::create();
    for (int row = 0; row < k_rows; ++row)
    {
        for (int col = 0; col < k_cols; ++col)
        {
            const float hue = static_cast<float>(col) / static_cast<float>(k_cols);
            const float value = 0.4f + 0.6f * static_cast<float>(row) / static_cast<float>(k_rows - 1);
            const asg::vec3 position{(static_cast<float>(col) - 1.0f) * k_spacing,
                                     (static_cast<float>(row) - 1.0f) * k_spacing, 0.0f};
            auto geometry = make_colored_box(hsv_to_rgb(hue, 0.85f, value));
            // 材质级自定义着色程序（文件名相对 shaders/；子目录与同级 include 亦支持）。
            geometry->material->shader = shader;
            // v4 F.4 收尾（验证实例）：自定义参数按几何写进材质（缺省 = 恒等）。
            geometry->material->shader_params = shader_params;
            auto mt = asg::MatrixTransform::create(asg::translate(position));
            mt->add_child(geometry);
            root->add_child(mt);
        }
    }

    SceneSetup setup;
    setup.scene = root;
    setup.camera = make_orbit_camera(asg::vec3{0.0f, 0.0f, 0.0f},
                                     (static_cast<float>(k_cols) + 1.0f) * k_spacing * 0.5f, aspect,
                                     &setup);
    return setup;
}

// 场景 ③：动态变换压力（3×3 立方体，各带「旋转 × 平移」世界矩阵——验证 attribute 路线
// 把世界矩阵烘焙进顶点后，四端在含旋转/缩放时仍像素一致）。
SceneSetup build_transform(float aspect)
{
    constexpr int k_cols = 3;
    constexpr int k_rows = 3;
    constexpr float k_spacing = 2.2f;

    auto root = asg::Group::create();
    for (int row = 0; row < k_rows; ++row)
    {
        for (int col = 0; col < k_cols; ++col)
        {
            const int index = row * k_cols + col;
            const float angle = static_cast<float>(index) * (k_pi / 12.0f);
            const asg::vec3 position{(static_cast<float>(col) - 1.0f) * k_spacing,
                                     (static_cast<float>(row) - 1.0f) * k_spacing, 0.0f};
            const asg::mat4 world =
                asg::translate(position) * asg::rotate(angle, asg::vec3{0.3f, 1.0f, 0.2f});
            auto mt = asg::MatrixTransform::create(world);
            mt->add_child(make_colored_box(asg::vec4{0.8f, 0.82f, 0.88f, 1.0f}));
            root->add_child(mt);
        }
    }

    SceneSetup setup;
    setup.scene = root;
    setup.camera = make_orbit_camera(asg::vec3{0.0f, 0.0f, 0.0f},
                                     (static_cast<float>(k_cols) + 1.0f) * k_spacing * 0.5f, aspect,
                                     &setup);
    return setup;
}

// 场景 ⑤：材质球矩阵**扫描**（v4 F.3：per-draw 参数带宽）——N×N 个立方体，每个自带
// 「色相 × 亮度」材质 + 逐 draw 世界矩阵（平移 × 微旋转），用途：
//   ① 验证槽位通道在 **> 单块（256 draw）** 时的正确性：`--grid 40` → 1600 draw（跨 7 块）；
//   ② 量测 per-draw 参数吞吐（配合 `ASG_BENCH=1` 的 CPU 提交耗时）。
SceneSetup build_grid(int n, float aspect)
{
    const int side = std::max(n, 1);
    constexpr float k_spacing = 1.35f;
    const float half = (static_cast<float>(side) - 1.0f) * 0.5f;

    auto root = asg::Group::create();
    for (int row = 0; row < side; ++row)
    {
        for (int col = 0; col < side; ++col)
        {
            const float hue = static_cast<float>(col) / static_cast<float>(side);
            const float value =
                0.35f + 0.65f * static_cast<float>(row) / static_cast<float>(std::max(side - 1, 1));
            const asg::vec3 position{(static_cast<float>(col) - half) * k_spacing,
                                     (static_cast<float>(row) - half) * k_spacing, 0.0f};
            // 逐 draw 世界矩阵：平移 × 微旋转（确保每份 per-draw 槽内容都不同，不是重复数据）。
            const float angle = 0.35f * static_cast<float>((row * side + col) % 7);
            const asg::mat4 world =
                asg::translate(position) * asg::rotate(angle, asg::vec3{0.3f, 1.0f, 0.2f});
            auto mt = asg::MatrixTransform::create(world);
            mt->add_child(make_colored_box(hsv_to_rgb(hue, 0.85f, value)));
            root->add_child(mt);
        }
    }

    SceneSetup setup;
    setup.scene = root;
    setup.camera = make_orbit_camera(asg::vec3{0.0f, 0.0f, 0.0f},
                                     (static_cast<float>(side) + 1.0f) * k_spacing * 0.5f, aspect,
                                     &setup);
    return setup;
}

// 场景 ⑧（v6 `V6.5` 步 2 验收）：**实例化档 vs 展开档** —— 同一份逐实例 `T`/`R`/`S` 的两种落法。
//   expanded = false → 主场景 = **实例化档**：一个 `InstancingNode` 持 N 组逐实例数据，其下挂**一份**
//                      几何 ⇒ 现代三端 `DrawIndexed(NumInstances = N)` **一次提交**画 N 个。
//                      ⚠️ GL 端 `supports_instancing()` = false ⇒ 收集层当场**展开**成 N 项 ⇒ 画面仍与
//                      基线一致，但本用例在 GL 侧**无判别力**（步 3 补 GL 旁路后才有）⇒ 门禁只注册现代三端。
//   expanded = true  → 基线 = **展开档**：同一组 `T`/`R`/`S` 写成 N 个 `MatrixTransform`（各挂一份等价
//                      几何）⇒ 走既有普通通道（N 次提交）。
// 判据（`planning/instancing.md` §7-2/§7-3）：同一端内两侧**逐像素 ≤1**（`--expect-replica match` 档）。
// 逐实例值**刻意逐维不同**（错开平移 + 逐实例旋转 + 非均匀缩放）⇒ 「只画第一个实例 / N 个实例共用同一
// 矩阵 / 实例缓冲错位 / 某维没送进 shader」都会让画面偏离基线而**立即报警** —— 这正是本用例的牙齿，
// 也是它**不可**被"四端一致性"替代的理由（共同静默失效时四端会一起错成同一幅画面）。
// ⚠️ 为什么判据是**容差 ≤1** 而不是逐位：shader 侧用向量式四元数旋转 + 逐实例 `1/s`，CPU 侧展开档用
//    `translate·rotate·scale` 矩阵式 + 逆转置，**浮点次序不同**（`record_instanced.hlsl` 头注释已注明）。
SceneSetup build_instanced(float aspect, bool expanded, bool nested = false)
{
    constexpr std::uint32_t k_count = 8u;
    constexpr float k_spacing = 1.6f;

    // 逐实例 T/R/S：**三者都逐实例不同**（只差平移、或只差旋转，都会让另外两维的缺失无法判定）。
    auto translations = asg::Vec3Array::create(k_count);
    auto rotations = asg::Vec4Array::create(k_count);
    auto scales = asg::Vec3Array::create(k_count);
    const float half = (static_cast<float>(k_count) - 1.0f) * 0.5f;
    for (std::uint32_t i = 0; i < k_count; ++i)
    {
        (*translations)[i] = asg::vec3{(static_cast<float>(i) - half) * k_spacing, 0.0f, 0.0f};
        // 绕 Y 轴逐实例旋转（四元数 = (0, sin(θ/2), 0, cos(θ/2))）。
        const float angle = 0.45f * static_cast<float>(i);
        (*rotations)[i] = asg::vec4{0.0f, std::sin(angle * 0.5f), 0.0f, std::cos(angle * 0.5f)};
        // **非均匀**缩放（交替两档）：顺带覆盖实例化档的"法线逆缩放"（`asg_rotate_by_quat(n / s)`）
        // —— 均匀缩放时那条路径的错法会被掩盖。
        (*scales)[i] = (i % 2u == 0u) ? asg::vec3{0.80f, 1.20f, 0.95f} : asg::vec3{1.15f, 0.85f, 1.05f};
    }

    auto root = asg::Group::create();
    const asg::vec4 color{0.82f, 0.84f, 0.90f, 1.0f};

    // v7 `M6` 前的安全带：**嵌套实例化**（父级带旋转 + 非均匀缩放 + 平移）。
    // 为什么必须单独一个场景：GL 现在把"父级 world"**烘进实例矩阵**；一旦改成走 per-draw
    // cbuffer（`M6-b`），这条路径就是全新的 —— 而根节点下的实例（父级=单位阵）**根本测不出错**。
    asg::Group* dest = root.get();
    asg::ref_ptr<asg::MatrixTransform> parent_xform;
    if (nested)
    {
        const asg::mat4 parent = asg::translate(asg::vec3{0.0f, 0.8f, 0.0f})
                                 * asg::rotate(asg::quat(0.0f, std::sin(0.30f), 0.0f, std::cos(0.30f)))
                                 * asg::scale(asg::vec3{1.30f, 0.80f, 1.10f});
        parent_xform = asg::MatrixTransform::create(parent);
        root->add_child(parent_xform);
        dest = parent_xform.get();
    }

    if (!expanded)
    {
        auto node = asg::InstancingNode::create();
        node->translations = translations;
        node->rotations = rotations;
        node->scales = scales;
        node->add_child(make_colored_box(color));
        dest->add_child(node);
    }
    else
    {
        for (std::uint32_t i = 0; i < k_count; ++i)
        {
            const asg::vec3 t = (*translations)[i];
            const asg::vec4 q = (*rotations)[i];
            const asg::vec3 s = (*scales)[i];
            // **必须与 `scene_collect.h::instance_matrix` 同式**（`T·R·S`，实例在内层）—— 两侧的
            // 唯一差别就该是"谁来算这个矩阵"（GPU 逐实例属性 / CPU 逐节点），而不是数学本身。
            const asg::mat4 world =
                asg::translate(t) * asg::rotate(asg::quat(q.x, q.y, q.z, q.w)) * asg::scale(s);
            auto mt = asg::MatrixTransform::create(world);
            mt->add_child(make_colored_box(color));
            dest->add_child(mt);
        }
    }

    SceneSetup setup;
    setup.scene = root;
    setup.camera = make_orbit_camera(asg::vec3{0.0f, 0.0f, 0.0f},
                                     (static_cast<float>(k_count) + 1.0f) * k_spacing * 0.5f, aspect,
                                     &setup);
    return setup;
}

// 场景 ⑦：多光源 + **灯是场景图节点**（v5 G2 收尾）。与 `materials` 同一几何/相机。
//   use_rig = true  → 7 盏额外灯挂在**一个 `MatrixTransform`** 之下（位置/朝向随变换）；
//   use_rig = false → 同样 7 盏灯直接挂 View（单位变换）——`--expect-replica differ` 的 A/B 基线。
// 两版的 mean rgb 必须**不同**：若相同，说明收集期把世界矩阵丢了（"灯随变换"失效）。
SceneSetup build_lights(float aspect, bool use_rig)
{
    SceneSetup setup = build_materials(aspect);

    auto light_rig = asg::MatrixTransform::create(
        asg::translate(asg::vec3{0.6f, 0.4f, 0.0f}) * asg::rotate(0.6f, asg::vec3{0.0f, 1.0f, 0.0f}));

    auto attach = [&](asg::ref_ptr<asg::Light> light) {
        if (use_rig)
        {
            light_rig->add_child(std::move(light));
        }
        else
        {
            setup.extra_lights.push_back(std::move(light));
        }
    };

    for (int i = 0; i < 2; ++i)
    {
        auto dir = asg::DirectionalLight::create();
        dir->color = asg::vec3{0.3f, 0.5f, 1.0f};
        dir->intensity = 0.6f;
        dir->direction = asg::normalize(asg::vec3{0.6f * (i == 0 ? 1.0f : -1.0f), -0.7f, 0.4f});
        attach(dir);
    }
    for (int i = 0; i < 3; ++i)
    {
        auto point = asg::PointLight::create();
        point->color = asg::vec3{1.0f, 0.4f, 0.2f};
        point->intensity = 1.6f;
        point->position = asg::vec3{-2.2f + 2.2f * static_cast<float>(i), 1.4f, 1.6f};
        point->radius = 0.15f;
        attach(point);
    }
    for (int i = 0; i < 2; ++i)
    {
        auto spot = asg::SpotLight::create();
        spot->color = asg::vec3{0.4f, 1.0f, 0.5f};
        spot->intensity = 3.0f;
        spot->position = asg::vec3{0.0f, 2.6f, 2.4f - 2.0f * static_cast<float>(i)};
        spot->direction = asg::normalize(asg::vec3{0.0f, -1.0f, -0.4f});
        spot->inner_angle = 0.35f;
        spot->outer_angle = 0.6f;
        spot->radius = 0.1f;
        attach(spot);
    }

    if (use_rig)
    {
        // `build_materials` 的根是 Group → 灯架成为场景图的一部分，遍历期被收集（含世界变换）。
        if (auto* root_group = dynamic_cast<asg::Group*>(setup.scene.get()))
        {
            root_group->add_child(light_rig);
        }
    }
    return setup;
}

// ---------------------------------------------------------------------------
// `--scene two_quad`（2026-10-20，`v7 C26`）：**两张 quad、两张不同贴图** 的最小复现资产
// —— 正是 `gl_backend.md` §8.3 当年的现场（"同 PSO 换贴图不生效 ⇒ 全场景采样同一张"）。
// 走**数据桥**（OBJ，assimp）而不是 glTF：本场景同时验证"桥 → 渲染"整条链路。
//
// 判据分两层：
//   ① **元断言（本函数内）**：两个 quad 必须挂到**两张不同的 Image**（指针不同）。
//      若哪天桥/材质装配退化成一个材质，这里直接失败 —— 这正是"两端都正确但都错"的盲区。
//   ② 跨端逐像素对拍（`--backends vk,gl`）：GL 若采样错层，与 VK 的差异会暴露。
// ---------------------------------------------------------------------------
bool build_two_quad(const std::string& model_path, float aspect, SceneSetup& out, bool single_sided,
                    bool back_view = false)
{
    // ⚠️ `--model` 没给时**不得**落到默认模型（ToyCar）—— 本场景必须用自己的资产，
    // 否则会静默渲染 ToyCar 而元断言仍通过（曾真实发生，2026-10-20 发现）。
    const bool default_model = model_path == "ToyCar/glTF/ToyCar.gltf";
    asg::Path model_file = default_model ? asg::Path() : asg::Path(model_path);
    const asg::Path exe_dir = asg::file_path(asg::executable_file_path());
    const asg::Path exe_candidate = exe_dir / asg::Path(model_path);
    if (!default_model && asg::file_exists(exe_candidate))
    {
        model_file = exe_candidate;
    }
    // `--model` 没给（= 默认的 ToyCar 路径）时，用本场景自带资产（CMake 拷到 exe 旁 `test_2quad/`）。
    if (!asg::file_exists(model_file))
    {
        const asg::Path fallback = exe_dir / asg::Path("test_2quad/test_2quad.obj");
        if (asg::file_exists(fallback))
        {
            model_file = fallback;
        }
    }
    if (!asg::file_exists(model_file))
    {
        asg::error("[scene_diff] two_quad 资产缺失: {}", model_file.string());
        return false;
    }

    // `--single-sided`：材质按单面导入 ⇒ 若后端真的剔除背面，背面视角会看不见。
    auto scene = asg::db::read_model(model_file, /*flip_uv=*/true, /*only_mesh=*/-1,
                                     /*double_sided=*/!single_sided);
    if (scene == nullptr)
    {
        asg::error("[scene_diff] two_quad 导入失败: {}", model_file.string());
        return false;
    }

    // ① 元断言：统计"不同贴图"的数量（按 Image 指针去重），必须 ≥ 2。
    struct ImageCollector
    {
        std::vector<const asg::Image*> images; // 用 vector 去重，省一个 `<set>` include
        void visit(asg::Node& node)
        {
            if (auto* geometry = dynamic_cast<asg::Geometry*>(&node))
            {
                if (geometry->material != nullptr && geometry->material->base_color_image != nullptr)
                {
                    const asg::Image* image = geometry->material->base_color_image.get();
                    if (std::find(images.begin(), images.end(), image) == images.end())
                    {
                        images.push_back(image);
                    }
                }
            }
            // 只有 `Group` 带 `children()`（`Node` 是叶子基类，无子节点容器）。
            if (auto* group = dynamic_cast<asg::Group*>(&node))
            {
                for (const auto& child : group->children())
                {
                    if (child != nullptr)
                    {
                        visit(*child);
                    }
                }
            }
        }
    } collector;
    collector.visit(*scene);
    if (collector.images.size() < 2)
    {
        asg::error("[scene_diff] two_quad 元断言失败：只挂到 {} 张不同贴图（期望 ≥ 2）"
                   " ⇒ 两个 quad 会被采样成同一张（§8.3 的旧症状）",
                   collector.images.size());
        return false;
    }
    asg::info("[scene_diff] two_quad: {} 个几何 / {} 张不同贴图", collector.images.size(),
              collector.images.size());

    asg::vec3 mn{1e9f, 1e9f, 1e9f};
    asg::vec3 mx{-1e9f, -1e9f, -1e9f};
    if (!collect_bounds_rec(*scene, asg::mat4{}, mn, mx))
    {
        asg::error("[scene_diff] two_quad 没有顶点数据");
        return false;
    }
    const asg::vec3 center = (mn + mx) * 0.5f;
    const float radius = asg::length(mx - mn) * 0.5f;

    out.scene = scene;
    out.camera = make_orbit_camera(center, radius, aspect, &out);
    if (back_view)
    {
        // **背面固定视角**（不做视角扫描）：判定"单面材质时背面是否被剔除"。
        const float dist = radius / std::tan(k_fov_y * 0.5f) * 1.2f;
        const asg::vec3 eye = center - orbit_dir0() * dist;
        const float z_near = std::max((dist - radius) * 0.05f, radius * 0.001f);
        const float z_far = dist + radius * 2.0f;
        auto camera = asg::Camera::create();
        camera->set_perspective(k_fov_y, aspect, z_near, z_far);
        camera->set_look_at(eye, center, asg::vec3{0.0f, 1.0f, 0.0f});
        out.camera = camera;
        out.orbit_radius = 0.0f; // 固定相机 ⇒ 多视角退化为单视角
    }
    return true;
}

bool build_scene_setup(const Options& opts, SceneSetup& out)
{
    // ⚠️ `t1` / `t1mr` 这两个场景**内置** replica 对拍（不需要命令行给 `--expect-replica`），
    // 所以必须按**场景名**判断，不能只看命令行开关（第一次就错在这里：开关永不触发）。
    g_zero_material_extensions = opts.expect_replica_enabled || opts.scene == "t1" || opts.scene == "t1mr";

    g_animation_time = opts.time;
    const float aspect = static_cast<float>(opts.width) / static_cast<float>(opts.height);
    if (opts.scene == "two_quad")
    {
        return build_two_quad(opts.model_path, aspect, out, opts.single_sided);
    }
    if (opts.scene == "two_quad_back")
    {
        // 背面固定视角：配 `--single-sided` 用 ⇒ 若背面被正确剔除，画面应为**纯背景**。
        return build_two_quad(opts.model_path, aspect, out, opts.single_sided, /*back_view=*/true);
    }
    if (opts.scene == "toycar")
    {
        // 资产默认由 CMake POST_BUILD 拷到运行目录（源 = **本仓** `assets/ToyCar/glTF/`，V5.2.4 定案）；
        // `--model <path>` 可换成任意 **glTF** 资产（路径解析见 build_toycar：先试 exe 目录，
        // 再按原样交给 asg::read，故绝对路径最稳）。
        return build_toycar(opts.model_path, aspect, out);
    }
    if (opts.scene == "materials")
    {
        out = build_materials(aspect);
        return true;
    }
    if (opts.scene == "shadow")
    {
        // v7 阴影判据场景：地板 + 悬空片 + 斜射有向光（配 `--shadow-map N` 使用）。
        out = build_shadow(aspect);
        return true;
    }
    if (opts.scene == "bins" || opts.scene == "bins_swap")
    {
        // v7 `V7.3`：半透明三盒 —— `bins` 与 `bins_swap` 只差**中间那个盒子的 bin**（5 vs 20），
        // 两张图必须不同（`gpu_bins_bin_has_effect`）。用 `ASG_DUMP_DRAW_ORDER=1` 可看提交序。
        out = build_bins(aspect, opts.scene == "bins_swap");
        return true;
    }
    if (opts.scene == "transform")
    {
        out = build_transform(aspect);
        return true;
    }
    if (opts.scene == "custom")
    {
        // 自定义 PS（T2a）；GL 端不支持 → 建议 --backends vk,d3d12。
        // `--shader` 可覆盖材质 shader（试任意用户 shader；也用于校验器的负例验证）。
        const std::string shader =
            opts.shader_override.empty() ? std::string("user/example_ps.hlsl") : opts.shader_override;
        out = build_custom(shader.c_str(), aspect, opts.shader_params);
        out.user_shader = shader;
        return true;
    }
    if (opts.scene == "customvs")
    {
        // 自定义完整 VS+PS（T2b，F.4）；VS 做确定性顶点形变 → 若用户 VS 未生效，形状即不同。
        out = build_custom("user/example_vsps.hlsl", aspect, opts.shader_params);
        out.user_shader = "user/example_vsps.hlsl";
        return true;
    }
    if (opts.scene == "t1")
    {
        // T1 契约轨（asg_*() ABI，F.4b-4）：材质挂 t1_replica.hlsl —— 逐式复刻内置效果，
        // 故可与内置材质**逐位对拍**（验收见 docs/planning/t1_contract_abi.md §6 T1-P1）。
        // 该样例另乘 `f.params.rgb`（v4 F.4 收尾验证实例）：默认恒等 → 仍逐位一致；
        // 配 `--params`/`--expect-replica differ` 即可断言参数真的送达了 shader。
        out = build_custom("user/t1_replica.hlsl", aspect, opts.shader_params);
        out.user_shader = "user/t1_replica.hlsl";
        return true;
    }
    if (opts.scene == "lights")
    {
        // 多光源 + **灯是场景图节点**（v5 G2 收尾）：与 `materials` 同一几何/相机，7 盏额外灯
        // （2 平行 + 3 点 + 2 聚光）挂在**一个 `MatrixTransform` 之下** → 位置/朝向随该变换走。
        // `--expect-replica differ` 的基线用"灯直接挂 View（单位变换）"那一版 → 断言
        // **变换确实被施加**（若收集期丢掉世界矩阵，两版会退化成逐位相同 → 判失败）。
        out = build_lights(aspect, /*use_rig=*/true);
        return true;
    }
    if (opts.scene == "t1base")
    {
        // `t1` 场景的**内置材质对照版**（几何/相机/灯光完全相同，只是材质走内置着色程序）。
        // 两者应逐位一致（同机同端 `exact` 档）→ 这是 T1 复刻正确性的判定锚点。
        out = build_custom("", aspect);
        return true;
    }
    if (opts.scene == "t1mr")
    {
        // T1 复刻 × **真实 MR 贴图**（2026-09-14 补门禁盲点；D86）：ToyCar 几何（其 glTF 带
        // `metallicRoughnessTexture`）+ T1 材质 → 与内置逐位对拍。**补的正是** `--scene t1`
        // 覆盖不到的那条路：`t1` 的程序化几何没有 MR 贴图，只走「白层兜底」分支，
        // 而 `asg_sample_mr` 的**真贴图路径**（含 GL 端第三个 array 与 ATTRIB9 折入）此前无对拍。
        // ⚠️ ToyCar 自带 `occlusionTexture` 与 `normalTexture`，而 T1 **两者都不暴露** ⇒ 构建期必须
        //    中性化这两个自由度，否则"内置 vs 复刻"必然不逐位一致
        //    （见 `build_t1mr` / `clear_normal_occlusion_rec`）。
        return build_t1mr(opts.model_path, aspect, /*replica_shader=*/true, out);
    }
    if (opts.scene == "alphamask")
    {
        // 半透明 · MASK（v6 批次 1）：三联对照，中块 = `MASK` + 阈值 0.5 ⇒ 可见孔洞。
        out = build_alpha_mask(aspect, /*mask_panel=*/true, 0.5f);
        return true;
    }
    if (opts.scene == "alphamask0")
    {
        // 同上但中块阈值 = **0**（`clip(alpha - 0)` 永不触发）⇒ 三块应**逐位相同**；
        // 配副本基线（三块全 OPAQUE）即"零扰动"的逐位判据（门禁 `gpu_alpha_mask_identity`）。
        out = build_alpha_mask(aspect, /*mask_panel=*/true, 0.0f);
        return true;
    }
    if (opts.scene == "alphaopaque")
    {
        // 三联的**基线版**（三块全 OPAQUE）：副本对拍的基线，也可单独跑（对照图）。
        out = build_alpha_mask(aspect, /*mask_panel=*/false, 0.5f);
        return true;
    }
    if (opts.scene == "alphablend")
    {
        // 步骤 2：三片 `BLEND`（alpha 0.5）叠在背景板前 ⇒ 与 OPAQUE 基线**必须不同**。
        out = build_alpha_blend(aspect, /*blend_panels=*/true, 0.5f);
        return true;
    }
    if (opts.scene == "alphablend1")
    {
        // 步骤 2 的**零扰动反证**：三片 `BLEND` 但 alpha = 1.0 ⇒ 混合是恒等变换 ⇒
        // 与 OPAQUE 基线**逐位相同**（`gpu_alpha_blend_identity`）。
        out = build_alpha_blend(aspect, /*blend_panels=*/true, 1.0f);
        return true;
    }
    if (opts.scene == "alphablendbase")
    {
        // BLEND 场景的**基线版**（三片全 OPAQUE）：副本对拍的基线，也可单独跑。
        out = build_alpha_blend(aspect, /*blend_panels=*/false, 0.5f);
        return true;
    }
    if (opts.scene == "ao")
    {
        // 步骤 1：三块面板挂**遮蔽贴图** ⇒ 与"不挂"的基线**必须不同**（门禁 `gpu_ao_diff`）。
        out = build_occlusion(aspect, /*with_occlusion=*/true);
        return true;
    }
    if (opts.scene == "aobase")
    {
        // 遮蔽场景的**基线版**（不挂遮蔽贴图）：副本对拍的基线，也可单独跑（对照图）。
        out = build_occlusion(aspect, /*with_occlusion=*/false);
        return true;
    }
    if (opts.scene == "normal")
    {
        // 步骤 2：三块面板挂**法线贴图** ⇒ 与"不挂"的基线**必须不同**（门禁 `gpu_normal_diff`）。
        // 同时是 GL `ddy` 符号约定的回归断言（见 build_normal 注释）。
        out = build_normal(aspect, /*with_normal=*/true);
        return true;
    }
    if (opts.scene == "normalbase")
    {
        // 法线场景的**基线版**（不挂法线贴图）：副本对拍的基线，也可单独跑（对照图）。
        out = build_normal(aspect, /*with_normal=*/false);
        return true;
    }
    if (opts.scene == "backface")
    {
        // v6 `V6.6` 剔除判别场景（开放面片，单面材质）：配 `--expect-replica differ` 用。
        out = build_backface(aspect, /*double_sided=*/false);
        return true;
    }
    if (opts.scene == "backfacebase")
    {
        // 剔除场景的**基线版**（双面材质）：副本对拍的基线，也可单独跑（对照图）。
        out = build_backface(aspect, /*double_sided=*/true);
        return true;
    }
    if (opts.scene == "instanced_nested")
    {
        // v7 `M6` 安全带：**嵌套实例化**（父级 = 平移 + 绕 Y 旋转 + 非均匀缩放）。
        // GL 现在把父级烘进实例矩阵；等 `M6-b` 改成走 per-draw cbuffer，这条路径是全新的
        // ⇒ 必须有场景盯着（根节点下的 `instanced` 父级是单位阵，测不出错）。
        out = build_instanced(aspect, /*expanded=*/false, /*nested=*/true);
        return true;
    }
    if (opts.scene == "instanced")
    {
        // v6 `V6.5` 步 2：实例化档（主）× 展开档（基线）—— 判据 = 两侧逐像素 ≤1（§7-2）。
        out = build_instanced(aspect, /*expanded=*/false);
        return true;
    }
    if (opts.scene == "instancedbase")
    {
        // 元断言版：主 / 基线**两侧都是展开档** ⇒ 二者必然逐位相同 ⇒ 配 `--expect-replica differ`
        // **必须判失败**（手法同 `gpu_t1_params_identity` / `gpu_backface_identity`）—— 它保证
        // `instanced` 的 match 判据不是空转（判据一旦退化成恒真，本用例会意外通过而报警）。
        out = build_instanced(aspect, /*expanded=*/true);
        return true;
    }
    if (opts.scene == "grid")
    {
        // 材质球矩阵扫描（F.3）：--grid N → N×N 个 draw（默认 40 → 1600，跨 7 个槽位块）。
        out = build_grid(opts.grid_side, aspect);
        return true;
    }
    asg::error("[scene_diff] unknown --scene '{}' (expect "
               "toycar/materials/transform/custom/customvs/t1/t1base/t1mr/lights/grid/"
               "alphamask/alphamask0/alphaopaque/alphablend/alphablend1/alphablendbase/ao/aobase/"
               "normal/normalbase/backface/backfacebase/instanced/instancedbase)",
               opts.scene);
    return false;
}

// 固定光照（对拍可复现；与相机一样，任何场景都不允许各端使用不同光照参数）。
//
// v5 G3：`environment` 非空 → 挂到环境光上作 **IBL 的环境来源**（等距柱状 HDR）。
// ⚠️ **两个 view（主 + 复刻基线）必须传同一个 `ref_ptr<Image>`**：`IblCache::bake_if_changed`
//    按指针做变更检测，不同指针会让同一条渲染路径每帧重烘（~200ms/帧的灾难）。
void attach_lights(asg::View& view, const asg::ref_ptr<asg::Image>& environment = {},
                   float ambient_intensity = 0.2f, float dir_intensity = 1.1f)
{
    auto ambient = asg::AmbientLight::create();
    ambient->color = asg::vec3{1.0f, 1.0f, 1.0f};
    // 强度/色调**同时是 IBL 的强度/色调旋钮**（见 state/light.h）：默认 0.2 = 环境贡献压到 20%，
    // 让平行光仍是主光（对拍场景的可比性优先）；`--env-intensity` 可显式覆盖（看 HDR 效果用 1）。
    ambient->intensity = ambient_intensity;
    ambient->environment_image = environment;

    auto sun = asg::DirectionalLight::create();
    // v7：`--dir-intensity` 覆盖（默认 1.1 与原值一致 ⇒ 不影响既有基准）。
    // 用途：与 DG `GLTFViewer` 的默认光强（3.0）对齐，做"同曝光"下的观感对比。
    sun->color = asg::vec3{1.0f, 0.98f, 0.92f};
    sun->intensity = dir_intensity;
    sun->direction = asg::normalize(asg::vec3{-0.4f, -1.0f, 0.3f});

    view.add_light(ambient);
    view.add_light(sun);
}

// ---------------------------------------------------------------------------
// 离屏渲染与读回
// ---------------------------------------------------------------------------

// GL 后端必须有 GL context：用隐藏的 GLFW 窗口提供 HWND（DG 自己建 GL context）。
// 返回窗口指针（nullptr = 失败/非 Windows）；调用方结束时 glfwTerminate。
GLFWwindow* create_hidden_window()
{
#if defined(_WIN32)
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* window = glfwCreateWindow(1, 1, "scene_diff-gl", nullptr, nullptr);
    if (window == nullptr)
    {
        asg::error("[scene_diff] failed to create hidden GLFW window (needed by OpenGL backend)");
    }
    return window;
#else
    asg::error("[scene_diff] OpenGL backend offscreen needs a native window; not implemented on this platform");
    return nullptr;
#endif
}

void* window_handle_of(GLFWwindow* window)
{
#if defined(_WIN32)
    return window != nullptr ? static_cast<void*>(glfwGetWin32Window(window)) : nullptr;
#else
    (void)window;
    return nullptr;
#endif
}

// ---------------------------------------------------------------------------
// 像素对拍
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// 对拍的第三个维度：**成片度**（`max_blob` / `blob_ratio`）
// ---------------------------------------------------------------------------
// 起因（`backlog.md` 2026-09-15 段 C）：「超限像素**占比**」会被**面积稀释** —— 实测 GL 不剔除背面
// ⇒ 人物头发被多画出的背面法线朝外 ⇒ **发黑**（与正常端比是**一整片**颜色差），而它在远景全身像里
// 只占 0.19%~0.50%，在跨实现档 2% 的占比门限下**假绿**（肉眼却一眼可见）。
// ⇒ **判据的输入空间必须覆盖缺陷的作用空间**：占比之外再压一条**空间成片度**。
//
// ⚠️ 原提议是「幅度分层」（单像素差 > 64 的占比 ≈ 0）—— **实测证伪，勿再试**（2026-09-15，1280×720）：
//   头发案例 `max` 只有 **44~67**（黑 vs 棕，但两侧都不是纯色）⇒ `big(>64)` 恒为 **0.000~0.0002%**；
//   而**干净**用例（t1mr / toycar 跨实现档）`max` 反而高达 **167~194**（emissive / 高光边缘的单像素
//   极值）。⇒ 幅度维度上"缺陷"与"正常"**完全重叠**：`big(>64)≈0` 会**既放过缺陷、又错杀干净用例**。
//   `big_ratio` 因此**只写进日志供复核**，**不参与判定**。
//
// 判据（`blob_ratio = 最大连通块 / 全图`，8 邻域）—— 比"幅度"更贴近"肉眼可见"：**一整片连通区域**
// 才刺眼，散点 / 丝状差异不刺眼。实测校准（同一次运行内互比，数据 → `verification/backends_diff.md`）：
//   干净用例：t1mr 跨实现档 **365~613 px（0.040~0.067%）** —— 其成因正是**已知的**"GL 端贴图无 mip"
//             （`backlog.md` 2026-09-14）；bit-exact 用例 0 px；现代三端档 ≤ 45 px（散斑）。
//   头发案例：跨实现档 **1417~4341 px（0.154~0.471%）** ⇒ 与干净用例相差 **~2.3×**。
//   门限 **0.10%** 取两者之间（对干净用例留 1.5× 余量、对缺陷留 1.5× 余量），可用 `--max-blob` 覆盖。
// ⚠️ 已知边界：门限在 **1280×720** 上校准；判据用**占比**而非绝对像素数，故同一**内容**缺陷在其它
//   分辨率下仍同档（且"边缘噪声带宽恒为 1~2 px"⇒ 高分辨率下噪声占比只会更小 = 更安全）。
constexpr int k_big_amplitude = 64;

// 差异**空间分布**诊断（判 FAIL 时打印）：差异落在哪 —— 轮廓（覆盖/光栅）？纹理内部（采样/mip）？
// 还是孤立簇（数值/深度）？定位问题时，"分布"往往比"数值"更快指向成因（也是人眼复核的线索）。
constexpr int k_map_cols = 16;
constexpr int k_map_rows = 9; // 16:9 → 每格 80×80 px（1280×720）

struct DiffStats
{
    int max_diff = 0;
    double mean_diff = 0.0;
    double over_ratio = 0.0; // 超过容差的像素占比
    double big_ratio = 0.0;  // 单像素最大通道差 > k_big_amplitude 的占比（**仅记录**，非判据）
    int max_blob = 0;        // 超限像素的**最大连通块**面积（像素数，8 邻域）——成片度判据
    double blob_ratio = 0.0; // max_blob / 全图像素数（判据用**占比**：同一缺陷在不同分辨率下同档）
    // 空间分布（诊断用，见 print_diff_map）。
    size_t over_pixels = 0;
    int bbox_min_x = 0;
    int bbox_max_x = 0;
    int bbox_min_y = 0;
    int bbox_max_y = 0;
    std::array<int, k_map_cols * k_map_rows> map{};
    bool valid = false;
};

// 打印差异分布图（FAIL 时用）：每格超限像素数（`.`=0，1~9=数字，10+ = `*`）。
void print_diff_map(const DiffStats& stats)
{
    if (!stats.valid || stats.over_pixels == 0)
    {
        return;
    }
    asg::info("[scene_diff]   差异分布（{}x{} 格；bbox x[{},{}] y[{},{}]；超限共 {} px = 全图 {:.4f}%）",
              k_map_cols, k_map_rows, stats.bbox_min_x, stats.bbox_max_x, stats.bbox_min_y,
              stats.bbox_max_y, stats.over_pixels, stats.over_ratio * 100.0);
    for (int row = 0; row < k_map_rows; ++row)
    {
        std::string line;
        for (int col = 0; col < k_map_cols; ++col)
        {
            const int count = stats.map[row * k_map_cols + col];
            if (count == 0)
            {
                line += '.';
            }
            else if (count < 10)
            {
                line += static_cast<char>('0' + count);
            }
            else
            {
                line += '*';
            }
        }
        asg::info("[scene_diff]   {}", line);
    }
}

const asg::Array2D<asg::ubvec4>* rgba_pixels(const asg::Image& image)
{
    return dynamic_cast<const asg::Array2D<asg::ubvec4>*>(image.data.get());
}

// 「已知答案注入」的落地：把 image **中央** WxH 区域的 RGB 各 **+128（模 256）**。
// 为什么 +128 而不是画纯色：每通道恰好差 **128**（> `k_big_amplitude`）且**与画面内容无关**
// ⇒ 注入区在任何场景下都必然进超限集，不需要预知那里原本画的是什么（否则"正例"会随资产而失效）。
void inject_blob_center(asg::Image& image, int blob_w, int blob_h)
{
    auto* pixels = dynamic_cast<asg::Array2D<asg::ubvec4>*>(image.data.get());
    if (pixels == nullptr)
    {
        asg::error("[scene_diff][inject-blob] image 不是 Array2D<ubvec4> — 注入跳过");
        return;
    }
    auto* data = reinterpret_cast<uint8_t*>(pixels->data());
    const int width = static_cast<int>(pixels->width());
    const int height = static_cast<int>(pixels->height());
    const int x0 = std::max((width - blob_w) / 2, 0);
    const int y0 = std::max((height - blob_h) / 2, 0);
    const int x1 = std::min(x0 + blob_w, width);
    const int y1 = std::min(y0 + blob_h, height);
    for (int y = y0; y < y1; ++y)
    {
        for (int x = x0; x < x1; ++x)
        {
            uint8_t* px =
                data + (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4;
            px[0] = static_cast<uint8_t>(px[0] + 128);
            px[1] = static_cast<uint8_t>(px[1] + 128);
            px[2] = static_cast<uint8_t>(px[2] + 128);
        }
    }
    const int area = (x1 - x0) * (y1 - y0);
    asg::info("[scene_diff][inject-blob] 中央 {}x{} = {} px（全图 {:.4f}%）已注入 —— 预期**仅** "
              "max_blob 判据不达标（over 占比应仍低于占比门限）",
              x1 - x0, y1 - y0, area,
              static_cast<double>(area) / static_cast<double>(width * height) * 100.0);
}

DiffStats diff_images(const asg::Image& reference, const asg::Image& candidate, int tolerance)
{
    DiffStats stats;
    const auto* ref = rgba_pixels(reference);
    const auto* cand = rgba_pixels(candidate);
    if (ref == nullptr || cand == nullptr || ref->width() != cand->width() ||
        ref->height() != cand->height())
    {
        return stats; // valid = false
    }

    const auto* a = reinterpret_cast<const uint8_t*>(ref->data());
    const auto* b = reinterpret_cast<const uint8_t*>(cand->data());
    const size_t count = static_cast<size_t>(ref->width()) * ref->height();
    const int width = static_cast<int>(ref->width());
    const int height = static_cast<int>(ref->height());
    std::vector<uint8_t> over_mask(count, 0);
    uint64_t sum = 0;
    size_t over = 0;
    size_t big = 0;
    for (size_t i = 0; i < count; ++i)
    {
        int pixel_max = 0;
        for (int c = 0; c < 4; ++c)
        {
            const int delta = std::abs(static_cast<int>(a[i * 4 + c]) - static_cast<int>(b[i * 4 + c]));
            pixel_max = std::max(pixel_max, delta);
            sum += static_cast<uint64_t>(delta);
        }
        stats.max_diff = std::max(stats.max_diff, pixel_max);
        if (pixel_max > tolerance)
        {
            ++over;
            over_mask[i] = 1;
            // 空间分布（bbox + 粗格计数）：定位成因用，见 print_diff_map。
            const int px = static_cast<int>(i % static_cast<size_t>(width));
            const int py = static_cast<int>(i / static_cast<size_t>(width));
            if (over == 1)
            {
                stats.bbox_min_x = stats.bbox_max_x = px;
                stats.bbox_min_y = stats.bbox_max_y = py;
            }
            else
            {
                stats.bbox_min_x = std::min(stats.bbox_min_x, px);
                stats.bbox_max_x = std::max(stats.bbox_max_x, px);
                stats.bbox_min_y = std::min(stats.bbox_min_y, py);
                stats.bbox_max_y = std::max(stats.bbox_max_y, py);
            }
            stats.map[(py * k_map_rows / height) * k_map_cols + (px * k_map_cols / width)] += 1;
        }
        if (pixel_max > k_big_amplitude)
        {
            ++big;
        }
    }
    // 最大连通块面积（**判据**，见 k_big_amplitude 上方注释）：超限像素集合里最大的一块（8 邻域）。
    //   丝状/边缘差异（几何覆盖不同 → 沿轮廓的窄带）与采样噪声（mip 差异的碎斑）⇒ 块**很小**；
    //   一整片语义性错误（头发发黑、局部材质/贴图取错）⇒ 块**很大**。
    // 用迭代式洪水填充（不递归，避免深栈）。
    std::vector<uint8_t> visited(count, 0);
    std::vector<int32_t> stack;
    int max_blob = 0;
    for (int y0 = 0; y0 < height; ++y0)
    {
        for (int x0 = 0; x0 < width; ++x0)
        {
            const size_t start = static_cast<size_t>(y0) * static_cast<size_t>(width) +
                                 static_cast<size_t>(x0);
            if (over_mask[start] == 0 || visited[start] != 0)
            {
                continue;
            }
            int area = 0;
            stack.clear();
            stack.push_back(static_cast<int32_t>(start));
            visited[start] = 1;
            while (!stack.empty())
            {
                const int32_t cur = stack.back();
                stack.pop_back();
                ++area;
                const int cx = cur % width;
                const int cy = cur / width;
                for (int dy = -1; dy <= 1; ++dy)
                {
                    for (int dx = -1; dx <= 1; ++dx)
                    {
                        if (dx == 0 && dy == 0)
                        {
                            continue;
                        }
                        const int nx = cx + dx;
                        const int ny = cy + dy;
                        if (nx < 0 || ny < 0 || nx >= width || ny >= height)
                        {
                            continue;
                        }
                        const size_t ni = static_cast<size_t>(ny) * static_cast<size_t>(width) +
                                          static_cast<size_t>(nx);
                        if (over_mask[ni] != 0 && visited[ni] == 0)
                        {
                            visited[ni] = 1;
                            stack.push_back(static_cast<int32_t>(ni));
                        }
                    }
                }
            }
            max_blob = std::max(max_blob, area);
        }
    }
    stats.mean_diff = static_cast<double>(sum) / static_cast<double>(count * 4);
    stats.over_ratio = static_cast<double>(over) / static_cast<double>(count);
    stats.big_ratio = static_cast<double>(big) / static_cast<double>(count);
    stats.max_blob = max_blob;
    stats.blob_ratio = static_cast<double>(max_blob) / static_cast<double>(count);
    stats.over_pixels = over;
    stats.valid = true;
    return stats;
}

// 画面「内容占比」：把 RGB 各量化到 4bit（4096 桶）后取最高频桶占比，content = 1 - 该占比
//（最高频桶 ≈ 背景色）。用途——**防止假 PASS**：若整批 draw 被静默跳过（绑定失败 / 资源被剔除 /
// 槽位越界），所有后端都会输出同一张纯背景图，逐像素对拍反而「完美一致」地通过。内容占比过低即判失败。
double content_ratio(const asg::Image& image)
{
    const auto* pixels = rgba_pixels(image);
    if (pixels == nullptr)
    {
        return 0.0;
    }
    const auto* data = reinterpret_cast<const uint8_t*>(pixels->data());
    const size_t count = static_cast<size_t>(pixels->width()) * pixels->height();
    if (count == 0)
    {
        return 0.0;
    }
    std::array<uint32_t, 4096> hist{};
    for (size_t i = 0; i < count; ++i)
    {
        const uint32_t key = (static_cast<uint32_t>(data[i * 4] >> 4) << 8) |
                             (static_cast<uint32_t>(data[i * 4 + 1] >> 4) << 4) |
                             static_cast<uint32_t>(data[i * 4 + 2] >> 4);
        ++hist[key];
    }
    uint32_t modal = 0;
    for (const uint32_t value : hist)
    {
        modal = std::max(modal, value);
    }
    return 1.0 - static_cast<double>(modal) / static_cast<double>(count);
}

// 打印整图平均 RGB 与内容占比（诊断用：区分「整体亮度/编码偏移」与「局部结构差异」）。
// 返回内容占比（供调用方做「空画面」门禁）。
double report_image_stats(const char* tag, const asg::Image& image)
{
    const auto* pixels = rgba_pixels(image);
    if (pixels == nullptr)
    {
        return 0.0;
    }
    const auto* data = reinterpret_cast<const uint8_t*>(pixels->data());
    const size_t count = static_cast<size_t>(pixels->width()) * pixels->height();
    double sum[3] = {0.0, 0.0, 0.0};
    for (size_t i = 0; i < count; ++i)
    {
        for (int c = 0; c < 3; ++c)
        {
            sum[c] += data[i * 4 + c];
        }
    }
    const double content = content_ratio(image);
    asg::info("[scene_diff] {} mean rgb = ({:.2f}, {:.2f}, {:.2f}) content = {:.2f}%", tag, sum[0] / count,
              sum[1] / count, sum[2] / count, content * 100.0);
    return content;
}

// 打印一对对比结果并返回是否通过。**两条判据都要满足**：
//   ① 超限像素**占比** ≤ over_ratio_limit（同源档传 0 → 等价于「逐通道最大差 ≤ tolerance」）；
//   ② 超限像素的**最大连通块占比** ≤ blob_ratio_limit（成片度，防"局部剧烈缺陷被面积稀释"，见上）。
// 跨实现档用占比而非 max，是因为两条路径的几何边缘像素必然落在不同三角形覆盖上
//（max 可达 255），但占比极小、视觉无感（见文件头容差说明）。
bool report_pair(const char* stage, const char* ref_tag, const char* cand_tag, const DiffStats& stats,
                 int tolerance, double over_ratio_limit, double blob_ratio_limit,
                 double over_ratio_floor = 0.0)
{
    if (!stats.valid)
    {
        asg::error("[scene_diff][{}] {} vs {}: image mismatch (render failed / size differs)", stage,
                   ref_tag, cand_tag);
        return false;
    }
    const bool over_ok = stats.over_ratio <= over_ratio_limit;
    // **下限**判据（默认 0 = 不检查）：见 Options::required_cross_over 的"MSAA 生效指纹"说明。
    const bool floor_ok = stats.over_ratio >= over_ratio_floor;
    const bool blob_ok = stats.blob_ratio <= blob_ratio_limit;
    const bool pass = over_ok && floor_ok && blob_ok;
    asg::info("[scene_diff][{}] {} vs {}: max={} mean={:.3f} over({})={:.4f}%/{:.4f}% "
              "big(>{})={:.4f}% maxblob={}({:.4f}%/{:.4f}%) -> {}",
              stage, ref_tag, cand_tag, stats.max_diff, stats.mean_diff, tolerance,
              stats.over_ratio * 100.0, over_ratio_limit * 100.0, k_big_amplitude,
              stats.big_ratio * 100.0, stats.max_blob, stats.blob_ratio * 100.0,
              blob_ratio_limit * 100.0, pass ? "PASS" : "FAIL");
    if (over_ratio_floor > 0.0)
    {
        asg::info("[scene_diff][{}] {} vs {}: 下限判据 over ≥ {:.4f}%（MSAA 生效指纹）",
                  stage, ref_tag, cand_tag, over_ratio_floor * 100.0);
    }
    if (!pass)
    {
        // 把"哪一条判据不达标"直接写出来 —— 同行的数字够诊断，但不该让人反推判定原因。
        std::string why;
        if (!over_ok)
        {
            why += "占比超限";
        }
        if (!floor_ok)
        {
            why += why.empty() ? "" : " + ";
            why += "差异塌回 1× 档（低于下限 ⇒ 该端 MSAA 疑似未生效）";
        }
        if (!blob_ok)
        {
            why += why.empty() ? "" : " + ";
            why += "成片度超限（局部剧烈差异，肉眼可见）";
        }
        asg::error("[scene_diff][{}] {} vs {}: FAIL 判据 = {}", stage, ref_tag, cand_tag, why);
        print_diff_map(stats);
    }
    return pass;
}

} // namespace

int main(int argc, char* argv[])
{
    // Windows 上 argv 是系统 ANSI（中文即 GBK）⇒ 中文路径会在此处损坏；转 UTF-8 才能读。
    asg::config::ArgvUtf8 utf8_args(argc, argv);
    argc = utf8_args.argc();
    argv = utf8_args.argv();
    // 命令行（消费式；v6 `V6.16` `C3` 余项）：`parse_options` 把**认识的选项全部消费**掉，
    // 剩下的就是"没认出来的" —— 消费式的直接收益（旧 `find_option` 只能扫，无从知道漏了什么）。
    asg::CommandLine command_line(&argc, argv);
    Options opts;
    if (!parse_options(command_line, opts))
    {
        return 1;
    }
    // 认不出的参数**只告警不判失败**（旧实现是**静默忽略**）：门禁脚本里把 `--views` 拼成
    // `--veiws` 时，静默忽略会悄悄把三视角严格档降级成默认单视角、而门禁照绿 —— 这类"判据被
    // 悄悄削弱"必须留痕。保持不判失败是为了不动既有的"多传参数也能跑"的用法。
    if (const auto leftover = command_line.positionals(); !leftover.empty())
    {
        std::string text;
        for (const char* token : leftover)
        {
            text += text.empty() ? "" : " ";
            text += token != nullptr ? token : "";
        }
        asg::warn("[scene_diff] 未识别的参数（已忽略）: {}", text);
    }
    asg::info("[scene_diff] scene={} size={}x{} backends={} threads={} msaa={} modern_tol={} gl_tol={} "
              "gl_over={}% max_blob={}% cross_over_min={}%",
              opts.scene, opts.width, opts.height, opts.backends.size(), opts.worker_threads,
              opts.sample_count, opts.modern_tol, opts.gl_tol, opts.gl_over_ratio * 100.0,
              opts.blob_ratio_limit * 100.0, opts.required_cross_over * 100.0);

    SceneSetup setup;
    if (!build_scene_setup(opts, setup))
    {
        return 1;
    }

    // 输出目录（对拍产物属临时验证输出，默认落 .ai_scratch/scene_diff，见 AGENTS §7.8）。
    const asg::Path out_dir(opts.out_dir);
    if (!asg::make_directory(out_dir))
    {
        asg::error("[scene_diff] failed to create output directory '{}'", opts.out_dir);
        return 1;
    }

    // v5 G3：`--env` 的 HDR 环境图**只加载一次**，供主 view 与复刻基线 view 共享同一 `Image`
    // 指针（`IblCache` 按指针做变更检测，见 attach_lights 注释）。加载失败不判失败：
    // 退化为 backend 程序生成的天空（画面仍可用，且四端仍一致）。
    asg::ref_ptr<asg::Image> environment;
    if (!opts.env_path.empty())
    {
        const asg::Path env_file{opts.env_path};
        environment = asg::read_hdr(env_file);
        if (environment)
        {
            asg::info("[scene_diff] environment '{}' loaded ({}x{})", opts.env_path,
                      environment->width(), environment->height());
        }
        else
        {
            asg::warn("[scene_diff] --env '{}' could not be loaded; using procedural sky", opts.env_path);
        }
    }

    // `--env-alt`：第二张环境图（同一进程内换环境用；加载失败则不启用该实验）。
    asg::ref_ptr<asg::Image> environment_alt;
    if (!opts.env_alt_path.empty())
    {
        environment_alt = asg::read_hdr(asg::Path{opts.env_alt_path});
        if (environment_alt)
        {
            asg::info("[scene_diff] env-alt '{}' loaded ({}x{})", opts.env_alt_path,
                      environment_alt->width(), environment_alt->height());
        }
        else
        {
            asg::warn("[scene_diff] --env-alt '{}' could not be loaded; skip env-switch check",
                      opts.env_alt_path);
        }
    }

    // 同一 View 供所有后端共享：场景 / 相机 / 光照一致是像素可比的前提。
    auto view = asg::View::create(setup.camera, setup.scene);
    attach_lights(*view, environment, opts.env_intensity, opts.dir_intensity);
    // 场景自带的额外灯（`--scene lights`）：叠加在 attach_lights 之上。
    for (const auto& light : setup.extra_lights)
    {
        view->add_light(light);
    }

    // T1 复刻对照（v4 F.4b-4 验收，`--scene t1`；2026-09-14 起 `t1mr` 同机制）：**同一次运行内**
    // 再建一份"内置材质"的同布局场景（几何/相机/灯光完全相同，只把 `Material::shader` 置空）
    // → 每后端各出一张图，随后逐后端互比。
    // 二者是**同一实现、同一数据**，故判定走 `exact` 档（超限占比必须为 0）——这是 T1 ABI 语义错误的
    // 判定锚点（world/model 空间搞反、主色未折、slice 取错都会在此暴露），且不再依赖手工比对哈希。
    // `lights` 仅在 `--expect-replica differ` 时启用副本对照（基线 = 灯直接挂 View 那一版）：
    // 用来断言"**灯随变换确实生效**"。默认（不带该 flag）只做四端一致，不建基线。
    // `alphamask0` 恒建基线（其判据就是"与基线逐位相同"）；`alphamask` 仅在 `--expect-replica differ`
    // 时建（用来断言"裁剪确实改变了画面"）。默认跑 `alphamask` 只做四端一致，不付这份代价。
    const bool replica_mode = (opts.scene == "t1" || opts.scene == "t1mr") ||
                              (opts.scene == "lights" && opts.expect_replica_differ) ||
                              opts.scene == "alphamask0" || opts.scene == "alphablend1" ||
                              (opts.scene == "alphamask" && opts.expect_replica_differ) ||
                              (opts.scene == "alphablend" && opts.expect_replica_differ) ||
                              (opts.scene == "ao" && opts.expect_replica_differ) ||
                              (opts.scene == "normal" && opts.expect_replica_differ) ||
                              (opts.scene == "backface" && opts.expect_replica_differ) ||
                              // `backfacebase` **恒建**基线（照 `alphamask0` 的范式）：主场景与基线
                              // 都是双面 ⇒ 二者**必然逐位相同** ⇒ 它是 `--expect-replica differ`
                              // 的**元断言**（WILL_FAIL）：一旦 differ 检查退化成恒真，本用例报警。
                              opts.scene == "backfacebase" ||
                              // 实例化（v6 `V6.5` 步 2）：**恒建**基线 —— `instanced` 的判据就是
                              // "实例化档与展开档逐位相同"，`instancedbase` 是它的元断言
                              //（主/基线两侧都展开 ⇒ 必然相同 ⇒ 配 differ 必须判失败）。
                              opts.scene == "instanced" || opts.scene == "instancedbase";
    asg::ref_ptr<asg::View> replica_base_view;
    // 基线视图的**相机与环绕参数**：多视角扫描必须与主视图同步摆位（见下方视角循环注释）。
    asg::ref_ptr<asg::Camera> replica_base_camera;
    asg::vec3 replica_base_focus{0.0f, 0.0f, 0.0f};
    float replica_base_radius = 0.0f;
    if (replica_mode)
    {
        const float aspect = static_cast<float>(opts.width) / static_cast<float>(opts.height);
        // 基线场景与主场景**分别构建**（两份独立的 Material 对象）——否则给主场景设 shader 会
        // 同时改到基线，对拍退化成"自己比自己"。
        SceneSetup base_setup;
        const bool base_ok =
            (opts.scene == "t1mr")
                ? build_t1mr(opts.model_path, aspect, /*replica_shader=*/false, base_setup)
                : (opts.scene == "lights")
                      ? ((base_setup = build_lights(aspect, /*use_rig=*/false)), true)
                      : (opts.scene == "alphamask" || opts.scene == "alphamask0")
                            ? ((base_setup = build_alpha_mask(aspect, false, 0.5f)), true)
                            : (opts.scene == "alphablend" || opts.scene == "alphablend1")
                                  ? ((base_setup = build_alpha_blend(aspect, false, 0.5f)), true)
                                  : (opts.scene == "ao")
                                        ? ((base_setup = build_occlusion(aspect, /*with_occlusion=*/false)),
                                           true)
                                        : (opts.scene == "normal")
                                              ? ((base_setup =
                                                      build_normal(aspect, /*with_normal=*/false)),
                                                 true)
                                              : (opts.scene == "backface" || opts.scene == "backfacebase")
                                                    ? ((base_setup = build_backface(
                                                            aspect, /*double_sided=*/true)),
                                                       true)
                                                    : (opts.scene == "instanced" ||
                                                       opts.scene == "instancedbase")
                                                          ? ((base_setup = build_instanced(
                                                                  aspect, /*expanded=*/true)),
                                                             true)
                                                          : ((base_setup = build_custom("", aspect)),
                                                             true);
        if (!base_ok || !base_setup.scene || !base_setup.camera)
        {
            asg::error("[scene_diff] failed to build replica baseline (built-in materials)");
            return 1;
        }
        replica_base_view = asg::View::create(base_setup.camera, base_setup.scene);
        // 记下基线的相机/环绕参数：多视角扫描时**必须跟着一起摆位**（见视角循环）。漏了这步时
        // 主视图转了、基线没转 → 视角 1..N-1 变成"两个机位互比" → `exact` 档必然失败。
        // （2026-09-15 实测代价：gpu_t1 / gpu_t1_mt / gpu_t1mr 三个用例全红。）
        replica_base_camera = base_setup.camera;
        replica_base_focus = base_setup.focus;
        replica_base_radius = base_setup.orbit_radius;
        // ⚠️ 同一个 `environment`（共享 Image 指针）：光照必须与主 view 完全一致，否则
        // `--expect-replica match`（逐位一致）会因两边环境不同而必然失败。
        attach_lights(*replica_base_view, environment, opts.env_intensity, opts.dir_intensity);
    }

    // GL 后端需要 GL context：创建隐藏窗口提供 HWND（DG 自己建 GL context）；其余后端不需要窗口。
    const bool need_gl =
        std::find(opts.backends.begin(), opts.backends.end(), Backend::OpenGL) != opts.backends.end();
    GLFWwindow* gl_window = nullptr;
    if (need_gl)
    {
        if (glfwInit() != GLFW_TRUE)
        {
            asg::error("[scene_diff] glfwInit failed; OpenGL backend unavailable");
            return 1;
        }
        gl_window = create_hidden_window();
        if (gl_window == nullptr)
        {
            glfwTerminate();
            return 1;
        }
    }

    // 逐后端离屏渲染 → 落盘 PNG。
    struct Rendered
    {
        Backend backend = Backend::Vulkan;
        asg::ref_ptr<asg::Image> image;
    };
    bool render_failed = false;
    int failures = 0; // **跨视角累计**（任一视角失败即整例失败）⇒ 绝不在视角循环内清零

    // ═══════════════════════════════════════════════════════════════════════════
    // 多视角扫描（`--views N`；默认 1，门禁写死 `_sd_gate_views` = 3）
    // ---------------------------------------------------------------------------
    // 同一次运行内绕焦点均匀取 N 个方位，**每个方位各跑一轮"四端渲染 + 全部对拍"**。
    //
    // 为什么必须有这一维（2026-09-15；代价是一个真实缺陷被门禁漏过）：
    //   单张正面视图会让**只在特定角度才看得见**的缺陷假绿。实测案例 —— GL 不剔除背面
    //   （`troubleshooting/gl_backend.md` §8.10 的既有能力边界），薄壳几何（人物头发）被多画出
    //   的背面法线朝外 ⇒ **发黑**；正脸视角看不到、**侧面一眼可见**，而当时门禁全绿。
    //   这是同根因的第二次教训（第一次：程序生成的平滑天空掩盖了 mip 选择错误）：
    //   **判据的"输入空间"必须覆盖缺陷的"作用空间"** —— 缺陷随视角变，判据就得扫视角。
    //
    // 视角 0 == 历史单视角（eye 方向逐位不变）⇒ 旧落盘证据仍可与 `_v0` 图比对。
    // 仅对**环绕相机**场景生效（`orbit_radius > 0`）；固定相机场景自动退化为单视角（不擅动相机）。
    // ⚠️ 已知边界：只扫**水平环**，不含顶/底视角（记在 backlog）。
    // ═══════════════════════════════════════════════════════════════════════════
    const int views = (setup.orbit_radius > 0.0f) ? std::max(opts.views, 1) : 1;
    // 本次真正要跑的方位列表（`--view-list` 为空 = 环上全部方位）。
    std::vector<int> view_indices;
    for (const int index : opts.view_list)
    {
        if (index < 0 || index >= views)
        {
            asg::warn("[scene_diff] --view-list 的方位编号 {} 越界（环分辨率 {}）→ 已忽略", index, views);
            continue;
        }
        view_indices.push_back(index);
    }
    if (view_indices.empty())
    {
        for (int i = 0; i < views; ++i)
        {
            view_indices.push_back(i);
        }
    }
    if (views > 1)
    {
        // 把"方位编号 → 偏航角"打进日志：人眼看到异常时靠它把落盘图与观察角度对上（定位用）。
        std::string angles;
        for (size_t i = 0; i < view_indices.size(); ++i)
        {
            const int deg = static_cast<int>(360.0 * static_cast<double>(view_indices[i]) /
                                             static_cast<double>(views));
            if (i != 0)
            {
                angles += ", ";
            }
            angles += std::to_string(view_indices[i]) + "(" + std::to_string(deg) + "°)";
        }
        asg::info("[scene_diff] 多视角扫描（严格）：环 {} 个方位，本次对拍 {} 个 = [{}]；"
                  "焦点 ({:.2f},{:.2f},{:.2f}) 半径 {:.2f}",
                  views, view_indices.size(), angles, setup.focus.x, setup.focus.y, setup.focus.z,
                  setup.orbit_radius);
    }
    else
    {
        asg::info("[scene_diff] 单视角（简单模式：只比正面）—— 扫多方位用 `--views N`，"
                  "定向复查用 `--views N --view-list i,j`");
    }

    // ── 循环嵌套的选择：**两条硬约束夹出来的唯一解**（2026-09-15 实测）───────────────
    //   约束 ①：同一进程内**反复创建 Vulkan device 会失败** —— 若"逐视角重建引擎"，view 0
    //           正常、view 1..N-1 全报 `vk initialize_offscreen failed`（实测）。
    //           ⇒ 每个引擎**只能建一次**，且要一次渲染完它的全部 N 个视角。
    //   约束 ②：**同时常驻 4 个引擎会出问题** —— 若"4 引擎全建好后逐视角轮流用"，实测 D3D12
    //           在 v4/v5 吐回崩坏帧（`vk vs d3d12 over=95%`），而**只启 2 个后端时完全正常**
    //           ⇒ 属资源压力，不是逻辑错。⇒ 同一时刻**只能有 1 个引擎活着**。
    //   ⇒ 唯一同时满足两者的结构：**后端在外、视角在内**，引擎逐个建/用/销毁（= 原代码的引擎
    //      生命周期，回到"同时只活一个"），代价是图像要缓存到对拍阶段（N×4 张 ≈ 3.7MB/张）。
    struct ViewImages
    {
        std::vector<Rendered> main;
        std::vector<Rendered> base; // T1 复刻/多灯副本的内置材质基线（仅 replica 场景填充）
    };
    std::vector<ViewImages> views_data(view_indices.size());

    for (size_t backend_index = 0; backend_index < opts.backends.size(); ++backend_index)
    {
        const Backend backend = opts.backends[backend_index];
        const char* tag = backend_tag(backend);
        // 引擎在**本次迭代末**析构 ⇒ 回到"同一时刻只有 1 个引擎"（约束 ②）；
        // 同时也满足"每个引擎只建一次、渲染完它全部视角"（约束 ①）。
        auto engine_holder = std::make_unique<asg::RenderEngine>(backend);
        void* gl_handle = (backend == Backend::OpenGL) ? window_handle_of(gl_window) : nullptr;
        // v6 V6.16（X6）：设置走配置链的 `"render"` 段（`Settings::set` = 整段替换该层）。
        auto render_settings = asg::Settings::create();
        // 指定初始化器**必须按成员声明顺序**（`sample_count` < `shadow_map_size` < `gpu_cull`
        // < `bench` < `tone_map`），否则 C++20 报 C7560（实测踩到）。
        render_settings->set(asg::RenderSettings{.sample_count = opts.sample_count,
                                                 .shadow_map_size = opts.shadow_map_size,
                                                 .gpu_cull = opts.gpu_cull,
                                                 .bench = opts.bench,
                                                 .tone_map = opts.tone_map,
                                                 .exposure = opts.exposure,
                                                 .white_point = opts.white_point,
                                                 .gpu_markers = opts.gpu_markers});
        if (!engine_holder->initialize_offscreen(opts.width, opts.height, gl_handle,
                                                 static_cast<uint32_t>(opts.worker_threads), render_settings))
        {
            asg::error("[scene_diff] {} initialize_offscreen failed", tag);
            render_failed = true;
            continue;
        }
        // 请求值 ≠ 实际值时**显式可见**（后端不支持 ⇒ 引擎回落）：否则"这条用例到底跑没跑 4×"
        // 只能靠人翻日志，而 `--msaa 4` 的期待值断言（中间值 188）会以"画面不对"的形式误导排查方向。
        if (engine_holder->sample_count() != opts.sample_count)
        {
            asg::warn("[scene_diff] {} MSAA 请求 {}× 实际 {}×", tag, opts.sample_count,
                      engine_holder->sample_count());
        }
        asg::RenderEngine& engine = *engine_holder;

        // 该后端的全部视角：逐视角摆相机 → 渲染 → 落盘 → 暂存图像（对拍统一放到后面）。
        for (size_t vi = 0; vi < view_indices.size(); ++vi)
        {
            const int view_index = view_indices[vi];
            // 落盘后缀用**真实方位编号**（而非本次列表的下标）⇒ `_v3` 永远是"第 3 个方位"，
            // 无论本次只跑了几个方位（定位时图名与角度一一对应，不会因筛方位而漂移）。
            const std::string view_suffix =
                (views > 1) ? ("_v" + std::to_string(view_index)) : std::string();
            // 仅实际扫描时动相机（`views == 1` = 固定相机场景或显式 `--views 1`）→ 此时相机
            // 保持场景构建方摆好的状态，**与历史单视角完全一致**。各后端用同一公式摆位 ⇒
            // 同一视角的四端图严格对应。
            if (views > 1)
            {
                aim_orbit_camera(*setup.camera, setup.focus, setup.orbit_radius, view_index, views);
                // replica 模式（t1 / t1mr / lights A/B）：基线视图的相机**也要同步转**，否则两侧
                // 机位不同 → 逐位对拍必然失败。用基线自己的 focus/radius（几何相同，但以它为准
                // 更稳）。
                if (replica_base_camera)
                {
                    aim_orbit_camera(*replica_base_camera, replica_base_focus, replica_base_radius,
                                     view_index, views);
                }
            }
        // --repeat N：重复渲染同一帧（**只保留最后一帧参与对拍**）。用于让 ASG_BENCH 的
        // 每帧提交耗时统计（需 ≥30 帧才输出）在离屏工具里也可用 → per-draw 参数吞吐「可测」。
        //
        // ⚠️ replica 模式（t1 / t1mr / lights A/B）必须 **≥2 帧**，理由与下方基线视图**完全相同**
        //   （2026-09-15 修 `gpu_t1mr`）：GL 的 `TextureBank` 是**单贴图集**缓存 —— 切到另一个贴图集
        //   时本帧所有 slice 落空（`resolve_slice` 退化为白层 + 置 dirty），**第 2 帧**才重建为正确
        //   层序（`texture_array.cpp` 的既定行为，非缺陷）。而 replica 模式下**同一个引擎要渲染两个
        //   贴图集不同的视图**：视角 0 因"引擎首帧恰好重建了主视图的贴图集"而正确，**视角 1 起**
        //   引擎的上一次渲染是基线视图（另一套贴图）⇒ 主视图那唯一 1 帧就是白层帧 → 被对拍采到
        //   （`gpu_t1mr`：`vk vs gl` 与 `replica` 同时 8.1165% / max=255）。
        //   非 replica 场景只有**一个**视图、首帧即正确 ⇒ 帧数与 `--repeat` 完全一致（零扰动）。
        const int main_frames = replica_mode ? std::max(2, opts.repeat) : opts.repeat;
        asg::ref_ptr<asg::Image> image;
        for (int frame = 0; frame < main_frames; ++frame)
        {
            image = engine.render_to_image(view);
            if (!image)
            {
                break;
            }
        }
        if (!image)
        {
            asg::error("[scene_diff] {} render_to_image failed", tag);
            render_failed = true;
            continue;
        }
        const asg::Path file =
            out_dir / asg::Path(std::string(opts.scene) + "_" + tag + view_suffix + ".png");
        if (!asg::write_png(*image, file))
        {
            asg::error("[scene_diff] {} write_png failed: {}", tag, file.string());
            render_failed = true;
            continue;
        }
        asg::info("[scene_diff] {} rendered -> {}", tag, file.string());

        // `--env-alt`：**同一进程内**把环境换成第二张图再渲染一次（只做视角 0），
        // 产物 `<scene>_<tag><suffix>_envb.png`。判据：它与主图**必须不同**
        //（相同 ⇒ SRB 仍绑旧 IBL 纹理 ⇒ `MaterialKey` 漏了 IBL SRV）。
        if (environment_alt && vi == 0)
        {
            asg::ref_ptr<asg::AmbientLight> ambient_light;
            for (const auto& child : view->children())
            {
                if (auto* ambient = dynamic_cast<asg::AmbientLight*>(child.get()))
                {
                    ambient_light = ambient;
                    break;
                }
            }
            if (ambient_light)
            {
                const auto saved_env = ambient_light->environment_image;
                ambient_light->environment_image = environment_alt;
                asg::ref_ptr<asg::Image> alt_image;
                for (int frame = 0; frame < main_frames; ++frame)
                {
                    alt_image = engine.render_to_image(view);
                    if (!alt_image)
                    {
                        break;
                    }
                }
                ambient_light->environment_image = saved_env; // 还原，避免影响后续视角
                if (alt_image)
                {
                    const asg::Path alt_file = out_dir / asg::Path(std::string(opts.scene) + "_" +
                                                                   tag + view_suffix + "_envb.png");
                    if (asg::write_png(*alt_image, alt_file))
                    {
                        asg::info("[scene_diff] {} rendered (env-alt) -> {}", tag, alt_file.string());
                    }
                }
            }
        }

        const double content = report_image_stats(tag, *image);
        if (content < opts.min_content)
        {
            asg::error("[scene_diff] {} content ratio {:.2f}% < {:.2f}% — 画面近乎纯背景，"
                       "整批 draw 可能被静默跳过；判失败以防「空画面假 PASS」",
                       tag, content * 100.0, opts.min_content * 100.0);
            render_failed = true;
        }
        views_data[vi].main.push_back({backend, image});

        // `§7-1`（v6 V6.5 步 2）：**提交次数**结构判据 —— 主视图本帧提交的 draw 调用数。
        // ⚠️ 时机 = 基线视图渲染**之前**（基线视图会刷新同一个"本帧读数"）。
        if (opts.expect_draw_calls != 0)
        {
            const std::uint64_t draw_calls = engine.last_draw_calls();
            if (draw_calls == opts.expect_draw_calls)
            {
                asg::info("[scene_diff][draws] {} 提交 {} 次 draw（期望 {}）-> OK", tag, draw_calls,
                          opts.expect_draw_calls);
            }
            else
            {
                asg::error("[scene_diff][draws] {} 提交 {} 次 draw，期望 {} -> FAIL"
                           "（实例化档应 = 1、展开档 = N；数值不符即说明「一次提交」没拿到）",
                           tag, draw_calls, opts.expect_draw_calls);
                render_failed = true;
            }
        }

        // 用户 shader 落地断言（v4 F.4 收尾）：把「真生效」与「被拒/未加载后回退内置」变成可判定。
        // 缺这一步时，用户 shader 被静默拒绝会走"回退内置 → 画面照旧正常 → exit 0"，任何图像对拍
        // 都不再有意义（T1 场景下 `[replica] builtin vs t1: max=0` 会平凡成立 = 典型假绿）。
        if (!setup.user_shader.empty())
        {
            const asg::UserShaderState state = engine.user_shader_state(setup.user_shader);
            const bool as_expected = opts.expect_shader_rejected ? (state == asg::UserShaderState::Rejected)
                                                                : (state == asg::UserShaderState::Active);
            const char* expect_text = opts.expect_shader_rejected ? "rejected" : "active";
            if (as_expected)
            {
                asg::info("[scene_diff][shader] {} '{}': state={} (expect {}) -> OK", tag, setup.user_shader,
                          shader_state_name(state), expect_text);
            }
            else
            {
                asg::error("[scene_diff][shader] {} '{}': state={} but expect {} -> FAIL"
                           "（用户 shader 未生效时会静默回退内置，本端图像对拍结果不可信）",
                           tag, setup.user_shader, shader_state_name(state), expect_text);
                render_failed = true;
            }
        }

        // T1 复刻对照：同一后端再渲一版**内置材质**。
        // ⚠️ **至少 2 帧**（2026-09-14 修，`--scene t1mr` 暴露）：GL 的 `TextureBank` 是**单视图**
        // 缓存（`texture_array.h`）——基线视图若带贴图，第 1 帧它的贴图不在 bank 里 → `resolve_slice`
        // 退化为白层并置 dirty，**第 2 帧**才重建为正确层序。`--scene t1`（程序化几何、无贴图）此前
        // 只需 1 帧是因为"白层就是正确结果"，这个坑一直没被触发。
        if (replica_mode)
        {
            asg::ref_ptr<asg::Image> base_image;
            const int base_frames = std::max(2, opts.repeat);
            for (int frame = 0; frame < base_frames; ++frame)
            {
                base_image = engine.render_to_image(replica_base_view);
                if (!base_image)
                {
                    break;
                }
            }
            if (!base_image)
            {
                asg::error("[scene_diff] {} render_to_image failed (replica baseline)", tag);
                render_failed = true;
                continue;
            }
            const asg::Path base_file =
                out_dir / asg::Path(std::string(opts.scene) + "base_" + tag + view_suffix + ".png");
            if (!asg::write_png(*base_image, base_file))
            {
                asg::error("[scene_diff] {} write_png failed: {}", tag, base_file.string());
                render_failed = true;
                continue;
            }
            asg::info("[scene_diff] {} baseline rendered -> {}", tag, base_file.string());
            views_data[vi].base.push_back({backend, base_image});
        }
    }

    } // for backend_index（引擎在此析构 ⇒ 同时只活一个）

    // 「已知答案注入」（成片度判据的**正例**，见 Options::inject_blob）：**PNG 落盘之后、对拍之前**
    // 改动指定后端的缓存图 ⇒ 落盘图仍是该后端的真实渲染，只有判据看到注入。
    if (opts.inject_blob_w > 0 && opts.inject_blob_h > 0)
    {
        asg::info("[scene_diff][inject-blob] 目标后端 = {}（{}x{}）",
                  backend_tag(opts.inject_backend), opts.inject_blob_w, opts.inject_blob_h);
        for (auto& view_images : views_data)
        {
            for (Rendered& item : view_images.main)
            {
                if (item.backend == opts.inject_backend && item.image)
                {
                    inject_blob_center(*item.image, opts.inject_blob_w, opts.inject_blob_h);
                }
            }
        }
    }

    // ═══════════════════════════════════════════════════════════════════════════
    // 对拍阶段：逐视角比对**已缓存**的图像。
    // 判定逻辑与历史单视角**逐字一致**（零改动）—— 只把 `rendered` / `rendered_base` 换成
    // "该视角缓存的那两组图"，用引用别名接上，避免动到任何判据代码。
    // ═══════════════════════════════════════════════════════════════════════════
    auto compare_view = [&](int view_index)
    {
    const std::vector<Rendered>& rendered = views_data[static_cast<size_t>(view_index)].main;
    const std::vector<Rendered>& rendered_base = views_data[static_cast<size_t>(view_index)].base;
    // 一切以 VK 为基准。
    const asg::Image* reference = nullptr;
    for (const auto& item : rendered)
    {
        if (item.backend == Backend::Vulkan)
        {
            reference = item.image.get();
        }
    }

    if (reference == nullptr)
    {
        asg::warn("[scene_diff] no Vulkan result — cross-backend comparison skipped");
        ++failures;
    }
    else
    {
        // 阶段 ①：现代同源档（D3D12 vs VK，共享同一提交路径）。
        // D3D11 已移除（2026-11-23）；WebGPU 暂不进本档 —— 它经 Dawn 转译到 D3D12，
        // WGSL/Tint 的精度与 binding 布局差异未知，贸然按 max ≤ 3 的严格档判会引入假红。
        for (const auto& item : rendered)
        {
            if (item.backend == Backend::D3D12)
            {
                const DiffStats stats = diff_images(*reference, *item.image, opts.modern_tol);
                // 同源档：超限占比必须为 0（逐像素严格）。
                if (!report_pair("modern", "vk", backend_tag(item.backend), stats, opts.modern_tol, 0.0,
                                 opts.blob_ratio_limit))
                {
                    ++failures;
                }
            }
        }
        // 阶段 ②：跨实现档（GL vs VK；GL 走 attribute 折入 + TextureArray，容差独立，见 MD6）。
        for (const auto& item : rendered)
        {
            if (item.backend == Backend::OpenGL)
            {
                const DiffStats stats = diff_images(*reference, *item.image, opts.gl_tol);
                // 跨实现档：允许少量边缘像素超限（占比阈值，实测校准，见文件头）。
                // `--require-cross-over`（`--msaa N` 档）在同一处加**下限**：见其说明。
                if (!report_pair("cross-impl", "vk", "gl", stats, opts.gl_tol, opts.gl_over_ratio,
                                 opts.blob_ratio_limit, opts.required_cross_over))
                {
                    ++failures;
                }
            }
        }

        // 阶段 ③（T1 复刻对照，仅 `--scene t1`）：**同一次运行内**逐后端比较
        // 「T1 复刻材质」vs「内置材质」（同几何/相机/灯光，只换材质 shader）。
        // 二者是同一实现、同一数据 → 走 `exact` 档（单像素差 ≤1/255 且超限占比为 0 ≈ 逐位一致）。
        // 这是 T1 ABI 语义错误最灵敏的锚点；同时它不适用跨实现档的宽松阈值（勿混用）。
        for (const auto& item : rendered)
        {
            const auto base_it =
                std::find_if(rendered_base.begin(), rendered_base.end(),
                             [&item](const Rendered& r) { return r.backend == item.backend; });
            if (base_it == rendered_base.end())
            {
                continue;
            }
            const DiffStats stats = diff_images(*base_it->image, *item.image, 1);
            // 标签按**语义**取，避免误读：`lights` 比的是"灯挂变换 vs 灯挂 View"，`ao` / `normal` 比的
            // 是"不挂 vs 挂贴图"，其余（t1 / t1mr / alphamask / alphablend）是"内置 vs 复刻/基线"。
            const bool lights_ab = (opts.scene == "lights");
            const bool occlusion_ab = (opts.scene == "ao");
            const bool normal_ab = (opts.scene == "normal");
            // 实例化（v6 `V6.5` 步 2）：比"展开档（基线）vs 实例化档（主）" —— 两侧**数学等价但
            // 计算路径不同**（CPU 矩阵式 vs GPU 向量式）⇒ 走 ≤1 容差档（见 `build_instanced` 注释）。
            // `instancedbase` 的主档**也是展开档** ⇒ 标签如实写成同一档（否则看图会误以为落法不同）。
            const bool instanced_ab = (opts.scene == "instanced" || opts.scene == "instancedbase");
            const bool instanced_meta = (opts.scene == "instancedbase");
            const bool matched =
                lights_ab
                    ? report_pair("replica", "flatlights", "riglights", stats, 1, 0.0,
                                  opts.blob_ratio_limit)
                    : occlusion_ab
                          ? report_pair("replica", "occlusion-off", "occlusion-on", stats, 1, 0.0,
                                        opts.blob_ratio_limit)
                          : normal_ab
                                ? report_pair("replica", "normalmap-off", "normalmap-on", stats, 1, 0.0,
                                              opts.blob_ratio_limit)
                                : instanced_ab
                                      ? report_pair("replica", "expanded",
                                                    instanced_meta ? "expanded-meta" : "instanced", stats,
                                                    1, 0.0, opts.blob_ratio_limit)
                                      : report_pair("replica", "builtin", "t1", stats, 1, 0.0,
                                                    opts.blob_ratio_limit);
            if (opts.expect_replica_differ)
            {
                // `--expect-replica differ`：断言该自由度**确实改变了画面**（T1 参数送达 / 半透明
                // 真的混合 / 遮蔽真的乘进环境项 / 灯真的随变换）。逐位相同即说明它静默失效 → 判失败。
                if (matched)
                {
                    asg::error("[scene_diff][replica] {} 两版逐位相同，但期望不同"
                               "（该自由度疑似未生效：参数未送达 / 遮蔽未写进 shader）-> FAIL",
                               backend_tag(item.backend));
                    ++failures;
                }
                else
                {
                    asg::info("[scene_diff][replica] {} 存在差异（符合 --expect-replica differ）-> OK",
                              backend_tag(item.backend));
                }
            }
            else if (!matched)
            {
                ++failures;
            }
        }
    }
    }; // compare_view

    for (size_t slot = 0; slot < views_data.size(); ++slot)
    {
        compare_view(static_cast<int>(slot));
    }

    if (gl_window != nullptr)
    {
        glfwDestroyWindow(gl_window);
        glfwTerminate();
    }

    if (render_failed || failures > 0)
    {
        asg::error("[scene_diff] FAILED (render_failed={} diff_failures={})", render_failed, failures);
        return 1;
    }
    asg::info("[scene_diff] PASSED ({} backend(s) × {} view(s) compared against VK)",
              opts.backends.size(), static_cast<size_t>(views));
    return 0;
}
