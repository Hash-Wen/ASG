#pragma once

// ---------------------------------------------------------------------------
// RenderSettings
//
// 渲染设置（值类型）：渲染靶级别、由 RenderEngine 拥有的配置。当前有 MSAA 采样数
// （`V6.4`）、CPU 准备并行度（`V6.3` `M3a`）与分帧额度（`V6.3` `M3b`），也是"引擎级渲染设置"
// 膨胀时的收纳位（对齐 vsg::WindowTraits 的承载方式）。
//
// 为什么在 state 域而非 app 域：
//   - 该类型的**消费方是 backend 域**（`RenderEngine::initialize*` 的构造期快照、PSO 的
//     SmplDesc 来源），而 app 域**依赖** backend 域（`window_traits.h` include
//     `render_engine.h`）⇒ 放进 app 会造成方向倒置（backend → app）。
//   - 它本身是零依赖纯数据（同 vsg/state 下的 MultisampleState），backend / app 都可就近取用。
//
// `V6.16`（`X6`）起它同时是**配置块**（`decisions.md` `D106` 口径 ③）：纯值类型 struct +
// 短名 `k_options_name` + 成员 `read`/`write` ⇒ 由 `Settings` 链承载
// （`WindowTraits::render_settings` 与 `RenderEngine::initialize*` 都改持
// `ref_ptr<const Settings>`）。
//
// 单一真源：块内**成员默认值**就是"代码提供的默认值" —— 链的默认层留空、`find<T>()` 返
// `nullopt` ⇒ 消费者回块内默认值（`V6.16` 的 `C8` 口径）⇒ 不产生"第二处真源"。实际生效值
// （能力协商后的采样数）仍存放在 `RenderEngine::Impl` 内，见 V6.4 的 `M3`。
// ---------------------------------------------------------------------------

#include <asg/export.h>

#include <cstdint>

namespace asg
{

class Input;
class Output;

// ⚠️ `ASG_API` 是必需的：块的 `read`/`write` 是"类内声明 + 自己 `.cpp` 定义"的 out-of-line
//    符号（同 `app/trackball_settings.h`，实测漏导出会 `LNK2019`）。它**不改变**"纯值类型
//    struct、无基类、可聚合初始化"这一形态（导出宏只管 DLL 符号）。
struct ASG_API RenderSettings
{
    // 配置块稳定短名（`decisions.md` **D106** 口径 ②；**同时是 JSON 段名 = 对外契约**）。
    // 已登记于 `config/block_names.h` 的集中名字表 ⇒ `SettingBlock<RenderSettings>` 成立。
    // ⚠️ 改**类名**不破配置；改**本串**才是破坏性变更（本机制唯一不可逆项）。
    static constexpr const char* k_options_name = "render";

    // MSAA 采样数：1 = 关闭（默认，零扰动）。
    // 只支持 1 / 4 两档（`V6.4` `M2`，DG 官方口径）；落不到的档位由引擎能力协商回落并告警。
    uint32_t sample_count = 1;

    // 阴影图分辨率档（v7 阴影 S1）：**0 = 关闭（默认）** ⇒ 零扰动是**构造性**的
    //（同 `sample_count = 1` / `upload_budget_per_frame = 0` 的口径）。
    // 非 0 = 开启有向光单级阴影，取值为深度图边长（建议 1024 / 2048 / 4096）。
    uint32_t shadow_map_size = 0;

    // CPU 准备的并行度（v6 `V6.3` `M3a`）：把**纯数据的资源准备**（顶点交错 / 世界矩阵与材质
    // 折入顶点 / 纹理 mip 链 / 缩放打包）摊给后台 worker，**同帧汇合**（GPU 创建仍在渲染线程）。
    //   `0` = 自动（硬件并发数 − 1，上限 8）—— **默认**，`M3a` 的收益默认生效；
    //   `1` = 禁用并行（准备在渲染线程串行跑，= `M3a` 之前的旧行为）—— 供 A/B 对照；
    //   `N` = 强制 N 个 worker。
    // ⚠️ worker 只做纯数据，绝不碰图形设备（GL 的 `glGen*` 需要 current context，见
    // `planning/mt_upload.md` §9）；`--stream 0`（无未命中）时**不建池、不起线程** ⇒ 零扰动。
    uint32_t prep_workers = 0;

    // 分帧额度（v6 `V6.3` `M3b`，`U4`）：**每帧最多新建几个**未命中资源（顶点缓冲 + 独立纹理**合计**）。
    //   `0` = 不限 —— **默认**，= 现状（本帧一口气建齐）⇒ 零扰动最硬（`mt_upload.md` §12 候选 ⓵）；
    //   `N` = 每帧最多建 N 个：一帧内涌入大量新资源时（模型加载 / 流式注入 / 分页加载）把它摊到
    //        后续若干帧，削掉单帧尖刺 —— 代价是"**多帧才长齐**"（口径见 §16）。
    //
    // ⚠️ 语义（`mt_upload.md` §16，落定于 `M3b`）：
    //   - **只有未命中才计数**；建好的资源下一帧自动变命中 ⇒ 分帧**无状态**，不需要任何待办队列；
    //   - 被额度挡住的本帧走**兜底呈现**：贴图 → 白纹理（逐帧"长出来"）；几何 → **跳过该 draw**；
    //   - **GL 路径不生效**：它的贴图走整张 `Texture2DArray` 重建、且创建与搬运都在渲染线程
    //     ⇒ 剪细分批只会让重建次数变多（GL 侧剩余成本归 `M5`）；GL 上的额度被显式忽略并记一条日志。
    uint32_t upload_budget_per_frame = 0;

    // **GPU 剔除**（v7 `V7.2`，现代三端）：`InstancingNode` 的可见性由 compute 决定 ——
    // cull CS 写可见索引、args CS 写 `DrawIndexedIndirect` 参数，VS 用 `SV_InstanceID` 索引 SSBO。
    //   `false` = **关闭** —— 默认，零扰动（走逐实例顶点属性档）；
    //   `true`  = 开启（需 `InstancingNode` + **索引**几何；缺一即自动退回属性档）。
    // ✅ **四端都生效**（v7 `M3` 起）：GL 走 `GlCompatPath::prepare_gpu_cull`（cull CS → args CS →
    //    `DrawIndexedIndirect`）。旧注记「DG GL 不重放 per-draw 状态 ⇒ GL 只能走属性档」**已作废**
    //    （`dg_gl_replay_probe` P1~P4 四端全 ok，见 `gl_backend.md` §8.3/§8.5 顶部）。
    bool gpu_cull = false;

    // v7 `M7`：`gl_modern_path` 已删除 —— GL 恒走 `ModernPath`，无需开关。

    // **每帧提交耗时统计**（原 `ASG_BENCH` 环境变量，v7 `C20` 收进配置块）：开启后渲染路径按
    // 帧统计"渲染提交主体"的 CPU 耗时（不含 vsync/Present）并打日志。默认 `false` = 零开销。
    bool bench = false;

    // **DG 的 INFO 级日志是否保留**（原 `ASG_DG_INFO` 环境变量，v7 `C20` 收进配置块）：
    //   `false` = DG INFO 降级为 `asg::debug`（默认级别下不显示，避免刷屏）；
    //   `true`  = 提级为 `asg::info`（排查 DG 侧问题时打开）。
    bool dg_info = false;

    // v7 `V7.10` **色调映射**：光照结果是线性 HDR，而颜色靶是 8-bit sRGB
    // ⇒ 不开这一步时超过 1.0 的部分被**硬裁剪**（高光无滚降、中间调压平、暗部发闷）。
    //   `tone_map = 0` **关闭（默认）** ⇒ PS 里**逐位原样返回**，零扰动是构造性的；
    //   `1` = ACES 拟合；`2` = Reinhard 扩展式（由 `white_point` 定"多亮算纯白"）。
    // 算子/曲线实现在 `include/asg/render/tonemap.h`（纯函数 + 单测），shader 侧同式。
    uint32_t tone_map = 0;

    // 曝光：线性乘子，作用在曲线**之前**（`1.0` = 不改变输入）。
    float exposure = 1.0f;

    // Reinhard 的白点（仅 `tone_map = 2` 使用；`3.0` 与 DG `GLTFViewer` 默认一致）。
    // ⚠️ `white_point = 1` 时扩展式退化为**恒等**（等价关闭）；`→ ∞` 才是经典 Reinhard。
    float white_point = 3.0f;

    // v7 `V7.8` **GPU 调试标记**（profiler markers）：开启后在帧内关键段落插
    // `InsertDebugLabel`（RenderDoc/NSight 里显示为事件名）。
    // 默认 `false` = 一次调用都不发（零开销，且不会有"标签点"污染商业驱动的命令流）。
    bool gpu_markers = false;

    // 配置块的编解码（`HasReadWrite` 自动分发；定义在 `src/state/render_settings.cpp`）。
    // ⚠️ 键缺失 = 保持成员现值（`Input::read` 先 match 再读，值约定 §4.2 第 3 条）⇒ 直接以
    //    成员作入参即天然实现"缺失 = 保持块内默认值"。
    void read(Input& input);
    void write(Output& output) const;
};

} // namespace asg
