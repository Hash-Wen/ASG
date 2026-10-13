# MSAA 落地评估（v6 `V6.4`）—— **待拍板**

> **归属**：`roadmap_v6.md` §B.1 **`V6.4`**（批次 4 首项）｜**日期**：2026-10-13 ｜ **状态**：**评估页（不动代码）**，待拍板 `M0`~`M5`
>
> **上游依据**：`roadmap_v6.md` §C.1 批次 4 顺序（V6.4 → V6.3 → V6.6 → V6.5 → V6.7）与 §C.3 评估门槛（碰 PSO 维度 / 有已实测成本的项，**先出评估页再动代码**）；
> `docs/decisions/backlog.md` **P2-6**（抗锯齿）；`docs/planning/capability_plan.md`（基座留口）。
>
> **一句话**：本项的真难点**不是"让画面变好"**，而是两条 ——
> ① **DG 的交换链根本没有多采样能力**（`SwapChainDesc` 无采样字段）⇒ MSAA 只能在**自建靶**上做，窗口路径还得自己 resolve 回后备缓冲；
> ② **读回口径**（`render_to_image`，四端对拍工具全依赖它）是单采样 + staging 路径 ⇒ 上 MSAA 必须插 resolve，且要定清"sRGB 上 resolve 到底在哪個空间平均"。
> `V6.4` 的价值一半在这条口径上，不在采样数本身。

---

## 1. 现状（事实，逐条带证据）

| # | 事实 | 证据 |
|---|---|---|
| 1 | `SampleCount` / `SampleDesc` / `ResolveSubresource` 在 `asg_scene_graph/{include,src}` **0 命中** —— 全仓无任何采样/解析代码 | 目录级检索；唯一有采样代码的是 `asg_verification/ddx_probe/main.cpp` |
| 2 | 四端交换链只设 `Width/Height/ColorBufferFormat`，**无采样字段** | `render_engine.cpp:183-189`（D3D11）/ `:226-232`（D3D12）/ `:270-276`（VK）/ `:305-311`（GL） |
| 3 | 窗口路径深度格式取交换链默认（`D32_FLOAT`） | `render_engine.cpp:511` |
| 4 | 离屏靶：颜色 `RGBA8_UNORM_SRGB` + `BIND_RENDER_TARGET`；深度 `D32_FLOAT` + DSV；staging `USAGE_STAGING` + `CPU_ACCESS_READ` | `render_engine.cpp:324-337` / `:345-362` / `:364-375`；`RenderTargetDesc.depth_format` 见 `:586` |
| 5 | **读回六步**：`record(view)` → `CopyTexture(color→staging)` → （VK/D3D12）fence `Wait` → `MapTextureSubresource(MAP_READ)` → 逐行按 `mapped.Stride` 拷贝（GL 端 Y 翻转）→ `FinishFrame()` ⇒ 返回 `Image` | `render_engine.cpp:600-679` |
| 6 | PSO 变体键**无采样维度**：GL 轨 `(shader_file, double_sided, address, transparent)`；现代轨 `(shader_file, double_sided, transparent)` | `scene_pipeline.cpp:447`；`modern_pipeline.cpp:355` |
| 7 | IBL **不自建 RT/PSO**（立方体与 PBR 管线全由 DG `PBR_Renderer` 内部创建）⇒ 改主路径采样数**不牵连**它的代码 | `ibl_cache.cpp:334-350`（`CreateIrradianceCube` / `CreatePrefilteredEnvMap` / `PrecomputeCubemaps`） |

**⇒ 现状 = "全仓默认 1 采样，且没有任何一处为多采样留了口子"**（与 `backlog.md` P2-6 的登记一致）。

---

## 2. DG 侧事实（能力与硬约束，已核源码）

| # | 事实 | 证据（`DiligentEngine` 源码） |
|---|---|---|
| 8 | ⚠️ **`SwapChainDesc` 没有 `SampleDesc` / `SampleCount` 字段**（字段仅 `Width/Height/ColorBufferFormat/DepthBufferFormat/Usage/PreTransform/BufferCount/DefaultDepthValue/DefaultStencilValue/IsPrimary`）⇒ **交换链恒单采样，DG 不代劳 MSAA** | `GraphicsTypes.h:1476-1550` |
| 9 | `TextureDesc::SampleCount`（默认 `1`）：**只有 2D / 2D array 可多采样**，且**多采样纹理只能有 1 个 mip** | `Texture.h:112-120` |
| 10 | `GraphicsPipelineDesc::SmplDesc`（`SampleDesc{Count=1, Quality=0}`）⇒ **PSO 的采样数必须与所绑 RTV/DSV 一致** | `PipelineState.h:57-63` / `:354` |
| 11 | resolve API：`ResolveTextureSubresource(src, dst, attribs)`；`attribs` = `SrcMipLevel/SrcSlice/SrcTextureTransitionMode/DstTextureTransitionMode/Format` ⇒ **src 必须多采样、dst 必须非多采样**（D3D12/VK 的状态转换由 `*TransitionMode` 承担） | `DeviceContext.h:3551` / `:1024-1050` |
| 12 | 能力查询可用：`TextureFormatInfoExt::SampleCounts`（`SAMPLE_COUNT` 位掩码，"支持 n 采样 ⇒ `SampleCounts & n`"） | `GraphicsTypes.h:4572-4575` |

**⇒ 结论 ①**：窗口路径要 MSAA，**必须自建多采样颜色靶 + 深度靶，画完再 resolve 到交换链后备缓冲**。
**⇒ 结论 ②**：采样数是 **PSO 的一个维度**（`SmplDesc.Count`）⇒ 变体数**翻倍**，这正是 §C.3 要"先评估"的理由。

---

## 3. 已有实测证据（可引用，但**不是同一条路**）

`ddx_probe --msaa 4` 已跑通完整链路：建 MSAA 靶（`ddx_probe/main.cpp:769-776`）→ 用同采样数的 PSO
（`:506`）→ `ResolveTextureSubresource`（`:540-547`）→ `CopyTexture` 到 staging → `Map` 读回（`:550-558`）。

- `docs/verification/ddx_convention.md` §2 的结论：**四端 2D MSAA 渲染靶 + resolve 均可用（含 GL）**；
  MSAA 4× 与 1× 输出**逐值一致**（容差 `1e-6`）⇒ 导数不随采样数变化 ⇒ 上 MSAA **不会翻掉 `C61` 的结论**。
- ⚠️ **但它与生产路径不同构**：单靶、**无深度**、格式 `RGBA32_FLOAT`、**无 sRGB**、探针自建读回。
  生产路径是「有深度 + `RGBA8_UNORM_SRGB` + 走库内 `render_to_image`」⇒ **不能直接把它的结论外推**。

---

## 3.5 参照实现（**逐行核过本地源码**，2026-10-13）

### 3.5.1 VSG（本项目的**架构参照**）

| 项 | VSG 的做法 | 证据 |
|---|---|---|
| 声明方式 | `WindowTraits::samples` —— **位掩码**，"取设备支持的最高值" | `include/vsg/app/WindowTraits.h:92-96` |
| 能力协商 | `framebufferColorSampleCounts & framebufferDepthSampleCounts & samples` ⇒ 取**最高 2 的幂** | `src/vsg/app/Window.cpp:197-216` |
| render pass | 自动分叉：`samples == 1` → `createRenderPass`；否则 → **`createMultisampledRenderPass`** | `src/vsg/app/Window.cpp:249-256` |
| 靶 | 自建 `_multisampleImage`（`samples = N`）+ 深度 `_depthImage->samples = N` | `Window.cpp:291-332` |
| **深度 resolve** | **仅当"需要读回深度"时**才额外建**单采样深度靶**：`requiresDepthResolve = (multisampling && requiresDepthRead)` | `Window.cpp:316-317` / `:340-364` |
| PSO | `MultisampleState` = **Vulkan `VkPipelineMultisampleStateCreateInfo` 全量暴露**（含 `alphaToCoverageEnable` / `alphaToOneEnable`） | `include/vsg/state/MultisampleState.h:28-33` |
| 后处理 AA | **核心库零实现**（`FXAA` / `TAA` / `SMAA` 检索命中全是 `data` / `metadata` 子串） | 全仓检索 |

### 3.5.2 Diligent 官方 `Tutorial17_MSAA`（本项目的**后端参照**）

四步配方：**①** 颜色靶 + 深度靶各给 `TextureDesc::SampleCount = N`；**②** PSO 给 `SmplDesc.Count = N`；
**③** `ResolveTextureSubresource(msColor->GetTexture(), GetCurrentBackBufferRTV()->GetTexture(), attribs)`
—— **直接 resolve 到交换链后备缓冲**；**④** 能力查询 `ColorFmtInfo.SampleCounts & DepthFmtInfo.SampleCounts`，
**优先 4 → 再 2 → 否则 1 + `LOG_WARNING_MESSAGE`**。

（出处：`DiligentSamples/Tutorials/Tutorial17_MSAA/readme.md`。**深度靶建了多采样版但从不 resolve** —— 与 VSG 一致。）

### 3.5.3 参照给出的四条结论

1. **深度不需要 resolve**（我们不读深度）⇒ 探针 `P2` **收窄**为"四端能否建出 MSAA 深度靶 + DSV"。
2. **resolve 到后备缓冲是官方支持用法** ⇒ 探针 `P3` **降级**（有先例，但官方未覆盖 GL 后端，仍各跑一眼）。
3. **`M2`（档位）有标准答案**：颜色 ∩ 深度交集 + 优先 4 再 2 + 不支持回落 1 并告警 —— **直接采用 DG 口径**。
4. **"库做多少"由抽象层决定**：VSG 是 **Vulkan 的完整封装**（可自拼 render pass / framebuffer）⇒ 能把 MSAA 藏进 `Window`；我们封装的是 **Diligent 这种跨后端高级抽象**（替你管 render pass，代价是**不暴露交换链采样能力**）⇒ 必须自己展开成"自建靶 + 自己 resolve"。**抽象层越高，顺手开关越少。**

### 3.5.4 其他引擎（行业通识，未逐行核）

- **deferred 阵营**（UE5 / Unity HDRP）：**TAA / TSR 为默认**；UE5 虽保留 `r.AntiAliasingMethod = MSAA` 档，但 deferred 下不适用 ⇒ 实际不用。
- **forward 阵营**（**VSG** / Source / 移动端）：**MSAA**。
- **跨平台 / Web**（three.js `antialias: true`、Godot）：**MSAA 默认 + 后处理可选**。
- ⚠️ **MSAA 与 TAA 在几乎所有引擎里互斥**（TAA 需"已 resolve 的单采样图 + 运动矢量"，MSAA 的 resolve 会再糊一次边缘）⇒ 这是**一次性的路线选择**，不是"能不能都要"。本项目是 **forward** ⇒ 与 VSG 同阵营。

### 3.5.5 DG 的 GL 后端 resolve 实现（**源码核过**，2026-10-13）—— 两条改变评级的发现

**发现 A（`P1` 风险⬇️）**：DG 的 GL 后端在**设备初始化时一次性打开 sRGB 转换** ——

```311:318:.github_codes/DiligentEngine/.../GraphicsEngineOpenGL/src/RenderDeviceGLImpl.cpp
    if (m_GLCaps.FramebufferSRGB)
    {
        // Thus this setting should be just set once and left that way
        glEnable(GL_FRAMEBUFFER_SRGB);
```

而 resolve 走 `glBlitFramebuffer`，且**不碰** `FRAMEBUFFER_SRGB`（只临时关 scissor）：

```957:962:.../GraphicsEngineOpenGL/src/GLContextState.cpp
    bool ScissorEnabled = m_RSState.ScissorTestEnable;
    if (ScissorEnabled)
        EnableScissorTest(false);

    glBlitFramebuffer(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, mask, filter);
```

⇒ **GL 侧的 MSAA resolve 大概率也是线性空间平均**（与 D3D / VK 一致）⇒ `P1` 从"**很可能分歧**"降为"**很可能一致**"。
（仍需实测：GL 的 "blit + multisample resolve + sRGB" 三者叠加的规范细节以易踩坑著称。）

**发现 B（`P3` 风险⬆️，推翻 §3.5.3 的降级）**：`DeviceContextGLImpl::CommitDefaultFramebuffer` 里有一片
**DG 自己承认的坏区** ——

```374:385:.../GraphicsEngineOpenGL/src/DeviceContextGLImpl.cpp
    // In theory, we should not be messing with GL_FRAMEBUFFER_SRGB, but sRGB conversion
    // control for default framebuffers is totally broken.
    // https://github.com/DiligentGraphics/DiligentCore/issues/124
    bool EnableFramebufferSRGB = true;
```

⇒ **窗口路径（默认 FBO）+ sRGB + MSAA resolve 落在 DG 的已知脆弱区上**（DG 只能按 RT0 格式特判来兜）。
⚠️ 因此 `P3` **不能降级、必须提前测** —— 这与 §3.5.3 的第 2 条结论相反，**以本节为准**。

---

## 4. 动手前的未知与探针（必须先测，`M5` 依赖 P1）

| # | 未知（为什么它是真风险） | 探针设计 |
|---|---|---|
| **P1**（**风险⬇️**，见 §3.5.5 **发现 A**） | **`RGBA8_UNORM_SRGB` 上的 resolve 在哪个空间平均？四端是否一致？** 源码已示 GL 后端**全局开** `FRAMEBUFFER_SRGB` ⇒ **大概率四端都线性**；但 GL 的 "blit + multisample resolve + sRGB" 三者叠加的规范细节**以易踩坑著称**，仍须实测确认 | 程序化**对角线分割**的半黑半白（边缘像素必然部分覆盖）。判据**位置无关**（不依赖覆盖率分布）：取"**非 `0` / `255` 的像素的均值**"与阈值 **158** 比 —— `>` 158 ⇒ 线性空间（sRGB 是**凹函数** ⇒ `sRGB(mean) > mean(sRGB)`，Jensen 不等式）；`<` 158 ⇒ 编码空间。四端各跑一次 |
| **P2**（**已收窄**，见 §3.5.3） | 只剩"**四端能否建出 MSAA 深度靶 + DSV**"：`ddx_probe` **没建深度** ⇒ 未经实测，GL 端要验 FBO 完整性。⚠️ ~~"深度要不要 resolve"~~ **已定论：不用** | 在 `ddx_probe` 的 MSAA 档上补深度靶 + DSV，四端跑一遍 |
| **P3**（**风险⬆️，不可降级**，见 §3.5.5 **发现 B**） | **窗口路径（默认 FBO）+ sRGB + MSAA resolve** —— DG 源码里**自己注释承认** "sRGB conversion control for **default framebuffers** is totally broken"（DG issue **#124**），只能按 RT0 格式特判兜 ⇒ 属**已知脆弱区**。⚠️ DG 官方教程给了"resolve 到后备缓冲"的先例，但**没覆盖 GL 的 FBO 0 特例** | `gl_minimal` / `viewer` 加 `--msaa 4` 手动档。**除"能不能跑"，重点看 GL 的画面是否发灰 / 过亮**（sRGB 双重转换的典型症状）⇒ 必须四端各跑并肉眼比对 |
| **P4** | **读回口径**：`render_to_image` 的 staging 是单采样 ⇒ 必须插 resolve；而**resolve 后再 Map** 的像素与"单采样直渲"在**非边缘区域**是否逐位一致 | 用同一场景跑 `sample_count=1` vs `4`，断言**非边缘区域逐位相同**（边缘允许"超限占比 ≤2%"） |

---

## 5. 落地设计（四处落点，按依赖顺序）

1. **基座：新建 `RenderSettings{sample_count}`** —— 现全仓**无此类型**。落在 `app` 域（`View` 持有、`RenderEngine` 消费），与 `Camera::Viewport` 同层；默认 `1` ⇒ **零扰动**。
2. **资源层（`render_engine.cpp`）**：离屏颜色 / 深度按 `sample_count` 建；`sample_count > 1` 时新增多采样颜色靶，并在 `render_to_image` 的 `CopyTexture`（`:623`）**之前**插入 `ResolveTextureSubresource`。窗口路径同构：自建多采样靶 + resolve 到后备缓冲。
3. **PSO 层**：变体键 **+1 维** `sample_count` ⇒ 变体数 **×2**（`1` / `4` 两档）：GL 轨 `2×3×2` → `×2`；现代轨 `2×2` → `×2`。⚠️ 这是本项唯一的"结构性代价"。
4. **对拍工具**：`scene_diff` 新增 `--msaa N`（把 `sample_count` 塞进 `RenderSettings`）；`gpu` 侧注册 `gpu_msaa_*` 档。

---

## 6. 判据（可机器判定，`D84` 口径）

| 判据 | 内容 |
|---|---|
| **零扰动（强）** | `sample_count=1`（默认）⇒ 既有全部场景**逐位不变**；且**构造性**成立（不建多采样靶 ⇒ 不进 resolve 分支 ⇒ PSO 变体键退化为原样） |
| **resolve 真发生（强）** | 程序化"半黑半白"边界：`--msaa 4` 的边缘像素必须落在 **P1 实测钉死的期望值**上（±1），四端一致 ⇒ 同时守住"resolve 确实执行"+"色彩空间一致"两件事 |
| **对拍不劣化** | 四端 `--msaa 4` **互相**一致（⚠️ **不是**与 `1×` 一致 —— MSAA 本就改边缘像素）；阈值沿用跨实现档（超限占比 ≤2%） |
| **读回正确** | `P4`：`1×` vs `4×` 的**非边缘区域逐位相同** |
| **PSO 维度生效** | 一条负例（PSO 采样数与绑定靶不匹配）必须**报错** ⇒ 证明确实成了 PSO 维度，而非静默 |

---

## 7. 成本估计

| 段 | 内容 | 估 |
|---|---|---|
| 探针 `P1`~`P3` | 四端 sRGB resolve 语义 + MSAA 深度 + 交换链路径 | 1~1.5 天 |
| 落地 | `RenderSettings` + 离屏/窗口靶 + resolve + PSO 维度 + `scene_diff --msaa` | 1.5~2 天 |
| 判据 + 回写 | 程序化边界场景 + `gpu_msaa_*` + 本页回写 + `CHANGELOG` | 0.5~1 天 |

**内存代价**：`4×` 时颜色靶 + 深度靶各 **×4**（离屏 1024² 量级 = 数 MB，可接受；窗口全屏 4K 需留意）。

---

## 8. 待拍板 `M0`~`M5`

| # | 问题 | 建议 |
|---|---|---|
| **M0** | **默认开启吗？** | **默认关闭（`sample_count = 1`）** —— 与 VSG（`WindowTraits::samples` 默认 `VK_SAMPLE_COUNT_1_BIT`）和 three.js（`antialias` 默认 `false`）一致；且"零扰动"是本项目的硬约束。**库默认关 = 把"开"的决定权交给消费方** |
| **M1** | 范围：只做**离屏路径**，还是**同时做窗口路径**？ | **两步走** —— 先离屏（可机器判定、无窗口依赖、直接服务对拍），窗口路径作为第二步 |
| **M2** | 档位：只支持 `1 / 4`，还是任意 `1/2/4/8`？ | **采用 DG 官方口径**（§3.5.2）：颜色 ∩ 深度 `SampleCounts` 交集 + 优先 4 → 再 2 → 否则回落 1 并 `warn`。**只硬编码 `1 / 4` 两档**，能力查询仅用于**校验/回落** |
| **M3** | 配置落点（见 §10） | **`RenderSettings{sample_count}` 值类型**，挂 `WindowTraits::render_settings`（窗口入口）+ `initialize_offscreen(..., settings)` 形参（离屏入口）。**不挂 `View`**（MSAA 是**渲染靶**属性，靶由 `RenderEngine` 拥有；多视图时挂 `View` 会产生"同一靶两个采样数"的歧义） |
| **M4** | `render_to_image` / `render_frame` 是否**始终**走 resolve 分支？ | **否** —— 仅 `sample_count > 1` 进 ⇒ 零扰动是**构造性**的 |
| **M5** | 若 `P1` 发现四端 **sRGB resolve 语义不一致**：以某端为准 + 容差，还是统一到线性空间？ | **必须 P1 实测后再定**（P1 未跑前不给建议 —— 三种处置的代价差一个量级） |

---

## 9. 边界（先说清不做什么）

- **不做 FXAA / TAA / SMAA** —— 后处理抗锯齿属**消费方**（`backlog.md` P2-6 既定口径），不进库。
- **不动 IBL 的采样数**（`ibl_cache` 全交给 DG `PBR_Renderer`，且 IBL 预计算与主渲染靶无关）。
- **不引入 `RenderPass`**（DG 的 `pRenderPass` 路径会连带改 PSO 描述语义，与现有四端 12 个变体模板冲突面太大）。
- **不做"任意采样数"的泛化**（`M2` 若选 `1 / 4`，就硬编码两档；能力查询只用于**校验**非法档）。

---

## 10. 配置落点（三层，`M0` / `M3` 的展开）

### 10.1 声明层（用户怎么设）

现状：`RenderEngine::initialize*` 用**裸参数**传 flag（`vsync` / `num_worker_threads`），`WindowTraits` 已经演变成
「**窗口 + 后端初始化参数**」的载体（`vsync` / `num_worker_threads` 都不是窗口属性）。

```cpp
// 新增：值类型（只 1 个字段，将来渲染设置膨胀的收纳位）
struct RenderSettings
{
    uint32_t sample_count = 1;   // 1 = 关闭（默认）
};
```

| 入口 | 形态 |
|---|---|
| **窗口路径** | `WindowTraits::render_settings` —— 用户端 `viewer.window_traits().render_settings.sample_count = 4;`（对齐既有 `window_traits()` 风格，一行） |
| **离屏路径** | `initialize_offscreen(width, height, hwnd_for_gl, threads, const RenderSettings& settings = {})` —— **离屏不走 `WindowTraits`**（`scene_diff` 直连 `RenderEngine`），故必须独立入口 |
| **工具** | `scene_diff --msaa 4` / `viewer --msaa 4` |

⚠️ **不挂 `View`**：MSAA 是**渲染靶**属性，靶由 `RenderEngine` 拥有（窗口交换链 or 离屏靶）；挂 `View` 会在多视图时产生"同一个靶、两个采样数"的歧义。
⚠️ **不新增第二处真源**：`WindowTraits` 只做**载体**，实际生效值存在 `RenderEngine::Impl` 里。

### 10.2 决策层（能力协商，采用 DG 官方口径）

在 `RenderEngine::initialize*` 内一次性完成：

```
requested = settings.sample_count
supported = ColorFmtInfo.SampleCounts & DepthFmtInfo.SampleCounts        // 颜色 ∩ 深度
actual    = (requested == 4 && supported & SAMPLE_COUNT_4) ? 4
          : (requested == 4 && supported & SAMPLE_COUNT_2) ? 2 : 1
if (actual != requested) asg::warn("MSAA {} 不被支持（颜色∩深度={:#x}），回落到 {}", ...)
```

**承载"实际值"的单一真源 = `RenderEngine::Impl::sample_count_`**（后续四处消费全读它）。

### 10.3 消费层（4 个落点）

| # | 落点 | 位置 |
|---|---|---|
| (a) | **颜色靶** `TextureDesc::SampleCount` | `backend/render_engine.cpp`（离屏 id 建靶处；窗口路径自建 MSAA 颜色靶） |
| (b) | **深度靶** `TextureDesc::SampleCount` | 同上（⚠️ 深度**不** resolve） |
| (c) | **PSO** `SmplDesc.Count` | `backend/scene_pipeline.cpp` / `modern_pipeline.cpp`（进变体键 ⇒ 变体数 ×2） |
| (d) | **resolve** | `render_to_image` 的 `CopyTexture` **之前**插 `ResolveTextureSubresource`；`render_frame` 里 resolve 到后备缓冲 |

⚠️ **`sample_count == 1` 时四条路径都不进**（不建 MSAA 靶、不变体键、不 resolve）⇒ **零扰动是构造性的**，不是"测出来的"。

---

## 11. 执行计划（`P0`~`P6`，严格串行）

| 阶段 | 内容 | 落点 | 判据 | 估 |
|---|---|---|---|---|
| **P0 探针** | `P1` sRGB resolve 语义 · `P2` MSAA 深度靶 · `P3` 交换链 resolve | `asg_verification/ddx_probe/`（+ 新增最简探针） | `P1` 边界像素落在 **188 或 128** 之一、**且四端一致**；`P2` 无 DG 错误且深度测试正确 | 1~1.5 天 |
| **P1 基座** | 新建 `RenderSettings`；`WindowTraits` 挂载；`initialize*` 接收；能力协商 + 回落告警 | `include/asg/app/window_traits.h`、`backend/render_engine.{h,cpp}`、新增头 | **默认 `1` ⇒ 全量门禁逐位不变**（零扰动的机器断言） | 0.5 天 |
| **P2 资源层** | 离屏靶按 `N` 建 + 插 resolve；窗口自建 MSAA 靶 + resolve 到后备缓冲 | `backend/render_engine.cpp`（`render_to_image` / `render_frame` / 建靶处） | `sample_count == 1` 时**不建** MSAA 靶（构造性） | 1 天 |
| **P3 PSO 层** | `SmplDesc.Count` + 变体键 **+1 维** | `backend/scene_pipeline.cpp` / `modern_pipeline.cpp` | 负例（采样数与绑定靶不匹配）**必须报错**，不得静默 | 0.5 天 |
| **P4 工具层** | `--msaa N` 三处 | `asg_verification/scene_diff/main.cpp`、`asg_examples/viewer`、`asg_verification/gl_minimal` | `--msaa 1` 与不带该参数**产物逐位相同** | 0.5 天 |
| **P5 判据层** | `gpu_msaa_resolve`（`P1` 期望值断言，四端）+ `gpu_msaa_diff`（四端互拍） | `asg_verification/`（门禁注册地）+ 程序化边界场景资产 | 见 §6 | 0.5~1 天 |
| **P6 收口** | `CHANGELOG` 节点 + `docs/verification/msaa.md`（记 `P1` 实测值）+ `roadmap` / `backlog` 状态 + 回写本页 | — | 门禁全绿 | 0.5 天 |

**依赖**：`P0 → P1 → P2 → P3 → P4 → P5 → P6`，**严格串行**（`P0` 决定 `P2` 的实现细节，`P1` 决定 `P5` 的期望值）。
**总计 ≈ 4~5 天。** `M1` 若选"只离屏"⇒ `P2` 的窗口部分延后，**省 ≈0.5 天**。
