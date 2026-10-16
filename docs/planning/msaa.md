# MSAA 落地评估（v6 `V6.4`）—— **已拍板**，进入落地

> **归属**：`roadmap_v6.md` §B.1 **`V6.4`**（批次 4 首项）｜**日期**：2026-10-13 ｜ **状态**：**`M1`~`M4` 已拍板**（`decisions.md` **`D103`**）；`P0` 探针**全部完成**（`C69` / `C71`）⇒ **进入落地**（`M1` = 两步走，**先离屏**）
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

> ✅ **`P3` 已实测澄清（2026-10-13，见 §4）**：四端窗口路径 resolve 到后备缓冲**同样是线性空间**，
> 与离屏一致 ⇒ 上述"坏区"在这条路径上**未**表现为色彩空间错（GL 的 `glBlitFramebuffer` 不引入
> 二次编码）。但实测同时**逼出两条实现硬约束**（D3D 侧 typeless 靶 + 显式 resolve 格式；见 §5 ⚠️）
> —— 这两条才是这条路真正的坑，**生产实现必须照做**。

---

## 4. 探针与未知（`P0` 已执行：`P1` / `P2` / `P3` / `P4` **全部已定论**）

| # | 未知（为什么它是真风险） | 探针设计 / 结局 |
|---|---|---|
| **`P1`** ✅ **已定论**（`C69` 探针，2026-10-13） | ~~`RGBA8_UNORM_SRGB` 上的 resolve 在哪个空间平均？四端是否一致？~~ ⇒ **四端全部线性空间、一致**（D3D11/D3D12/VK 中间值**全为 `188`**；GL 均值 **`181`**） | **已执行**：`msaa_probe --msaa 4`（清黑 + 左下三角 ⇒ 斜边部分覆盖 ⇒ 必出中间值；判据**位置无关**："非 `0`/`255` 像素均值" vs 阈值 `158`）。事实表见 `docs/verification/msaa.md` §1 |
| **`P2`** ✅ **已定论**（`C69` 探针，2026-10-13） | ~~四端能否建出 MSAA 深度靶 + DSV？~~ ⇒ **四端均可用**，且 MSAA 下深度测试**正确生效**；**深度无需 resolve** | **已执行**：`D32_FLOAT` + `SampleCount=4` + DSV，同一**全屏**三角形**先近后远** ⇒ 全红（另跑 1× 基线守探针自身）。见 `docs/verification/msaa.md` §3 |
| ⚠️ **新结论（`C69` 附带发现）** | **GL 的 MSAA 采样点布局与 D3D/VK 不同**（GL 出 `1/4`+`3/4` 覆盖率 `137`/`225`；D3D/VK 只有 `1/2` 覆盖率 `188`）⇒ **MSAA 档四端逐像素对拍 `max=0` 原理上不可能** | 影响 §6 判据：四端互拍**只能**走"超限占比"阈值。见 `docs/verification/msaa.md` §2 |
| **P3** ✅ **已定论**（`C69` 附加探针，2026-10-13） | ~~窗口路径（默认 FBO）+ sRGB + MSAA resolve~~ ⇒ **四端同样线性空间、与离屏 `P1` 一致**（D3D11/D3D12/VK 全 `188`；GL 均值 `182`）⇒ DG 自认的"默认 FBO 的 sRGB 控制坏区"（issue **#124**）在这条路径上**未**表现为色彩空间错 | **已执行**：`msaa_probe --window -m <端> --msaa 4`（开真实窗口 + 交换链 → 建 MSAA 靶 → resolve 到**后备缓冲** → `CopyTexture` 读回 → 同 `P1` 判据；带 1× 基线守读回链）。⚠️ 同时**暴露两条实现硬约束**（见 §5 新增的 ⚠️，必须照做）。事实表见 `docs/verification/msaa.md` §4 / §4.1 |
| **P4** ✅ **已定论**（`C71`，2026-10-13） | ~~**读回口径**：`render_to_image` 的 staging 是单采样 ⇒ 必须插 resolve；而 **resolve 后再 Map** 的像素与"单采样直渲"在**非边缘区域**是否逐位一致？~~ ⇒ **四端一致：非边缘区域逐位相同**（差异仅 **128/8192 = 1.56%**，且全部落在斜边 **0.18 px** 内）⇒ **上 MSAA 不必重建既有对拍基线** | **已执行**：同 `P1` 几何跑两遍（1× 直渲 vs 4× resolve 到同一单采样靶）逐像素比对；判据 = 差异必须只落在对角线两侧 ~2 px 内 **且** 占比 ≤2%。事实表见 `docs/verification/msaa.md` §5 |

---

## 5. 落地设计（四处落点，按依赖顺序）

1. **基座：新建 `RenderSettings{sample_count}`** —— 现全仓**无此类型**。值类型落 `app` 域（⚠️ **落地改为 `state` 域** —— 它要出现在 `backend` 公共签名，见 §12），**载体** = `WindowTraits`（窗口入口）+ `initialize_offscreen(...)` 形参（离屏入口），实际生效值存 `RenderEngine::Impl`（见 §10、`M3`）；默认 `1` ⇒ **零扰动**。（⚠️ **不挂 `View`** —— MSAA 是**渲染靶**属性，靶由 `RenderEngine` 拥有。）
2. **资源层（`render_engine.cpp`）**：离屏颜色 / 深度按 `sample_count` 建；`sample_count > 1` 时新增多采样颜色靶，并在 `render_to_image` 的 `CopyTexture`（`:623`）**之前**插入 `ResolveTextureSubresource`。窗口路径同构：自建多采样靶 + resolve 到后备缓冲。
   - ⚠️ **`P3` 实测硬约束 ①（D3D 端）**：D3D 的**交换链图像本身不是 sRGB**（sRGB 只在 RTV 视图上），而 `ResolveSubresource` 要求源/目标格式精确相同或 typeless ⇒ 窗口路径的多采样颜色靶在 **D3D 端必须建成 `TEX_FORMAT_RGBA8_TYPELESS`** + 用 **sRGB 的 RTV 视图**渲染（并设 `ClearValue.Format = SRGB`），且 resolve 时 **`ResolveTextureSubresourceAttribs::Format` 必须显式填 `RGBA8_UNORM_SRGB`**（否则 DG 会按目标的 `RGBA8_UNORM` 解析 ⇒ **编码空间平均** ⇒ 中间值变 `128`）。VK / GL 的交换链图像本就是 sRGB ⇒ **无需** typeless。离屏路径源/目标都是 sRGB ⇒ 不涉及本条。
   - ⚠️ **`P3` 实测硬约束 ②（读回）**：`render_to_image` 为读回而建的 staging 必须与**后备缓冲纹理**同格式（D3D = `RGBA8_UNORM`，GL / VK = `RGBA8_UNORM_SRGB`）—— `CopyTexture` 不做格式转换。
3. **PSO 层**：变体键 **+1 维** `sample_count` ⇒ 变体数 **×2**（`1` / `4` 两档）：GL 轨 `2×3×2` → `×2`；现代轨 `2×2` → `×2`。⚠️ 这是本项唯一的"结构性代价"。（⚠️ **落地时已修订**：`ScenePipeline`/`ModernPipeline` 是每引擎一个实例 ⇒ 采样数在单实例内是常量，**键不需要加维度**；改为 `RenderTargetDesc::sample_count` 单一真源。见 §12。）
4. **对拍工具**：`scene_diff` 新增 `--msaa N`（把 `sample_count` 塞进 `RenderSettings`）；`gpu` 侧注册 `gpu_msaa_*` 档。

---

## 6. 判据（可机器判定，`D84` 口径）

| 判据 | 内容 |
|---|---|
| **零扰动（强）** | `sample_count=1`（默认）⇒ 既有全部场景**逐位不变**；且**构造性**成立（不建多采样靶 ⇒ 不进 resolve 分支 ⇒ PSO 变体键退化为原样） |
| **resolve 真发生（强）** | 程序化"半黑半白"边界：MSAA 档的边缘像素必须落在**线性侧**（`P1`/`P3` 已实测钉死：D3D11/D3D12/VK 中间值为 `188`；GL 出 `137`/`225` 混合、均值 181/182）⇒ 同时守住"resolve 确实执行"+"色彩空间一致"两件事。⚠️ **该形态只在 DG 层探针可实现**，生产路径改为两条可判定判据 —— 见 **§6.1** |
| **对拍不劣化** | 四端 `--msaa 4` **互相**一致（⚠️ **不是**与 `1×` 一致 —— MSAA 本就改边缘像素）；阈值沿用跨实现档（超限占比 ≤2%） |
| **读回正确** | `P4` **已实测成立**（四端一致）：`1×` vs `4×` 的**非边缘区域逐位相同**（差异只在斜边 0.18 px 内、占比 1.56%）⇒ 既有对拍基线**不必重建** |
| **PSO 维度生效** | ~~一条负例（PSO 采样数与绑定靶不匹配）必须**报错**~~ ⇒ ⚠️ **落地时确认不适用**：§5 `3` 已改为"**靶与 PSO 采样数同源**（都取 `RenderTargetDesc::sample_count`）"⇒ 不一致在**构造上不可能发生**，比负例更强（负例需要故意造错，即往生产代码里塞开关）。见 §6.1 |
| **口径修订** | ⚠️ 上表"resolve 真发生"一条**在生产路径上不可实现**，落地时改为可判定的两条（详见 §6.1） |

### 6.1 落地时的口径修订（2026-10-13，`P5`）

**① 上表"resolve 真发生"一条不可按原文实现**，两条硬理由：

1. **生产路径造不出 `0`/`255` 平台值**：清屏色固定 `{0.1,0.15,0.3}`，且天空盒**每帧无条件绘制**（背景是程序化天空 / HDR），几何都是着色过的立方体 ⇒ 探针那套"清黑 + 纯白三角"的构造在**库内**没有等价入口（要造它就得往生产代码里塞"清屏色可配 / 关天空"的开关）。
2. **更根本：覆盖率 `t` 未知 ⇒ 逐像素不可判别**。已知事实是"同一 `t` 下线性平均恒 ≥ 编码平均"（`sRGB` 解码凸 + Jensen），但每个边缘像素的 `t` 由**采样点布局与几何**决定、我们并不掌握 ⇒ "线性族"与"编码族"在 `(P_lo, P_hi)` 区间内**重叠**，任何逐像素阈值都可能误判。探针能判，是因为它有**已知平台值 + 已知覆盖率**。

⇒ **色彩空间属性改由 `P1`/`P3` 守**（DG 层探针，逐端钉死 `188` / GL `181`），而这条守的是**同一个 DG API**（`ResolveTextureSubresource`）。

**② 生产路径判据改为两条（都已落地为门禁）**：

- **对拍不劣化**（上限）：`gpu_msaa_diff_materials` / `gpu_msaa_diff_toycar` = `scene_diff --msaa 4 --views 3`（门禁环分辨率，2026-10-13 由 6 降 3），四端互拍沿用跨实现档阈值（占比 ≤2%）。
- **"MSAA 真的生效"指纹**（下限）：`gpu_msaa_resolve` = `--msaa 4 --views 1 --require-cross-over 0.02`。理由：`4×` 档四端**采样点布局不同**（§4 那条 ⚠️ 结论）⇒ 边缘取值**结构性不同**，实测 GL↔VK 差异占比 `0.1341%`（toycar `0.1388%`）；而 `1×` 档四端**逐位一致**（`gpu_rg_*` 已证）⇒ 某端 MSAA 若静默未生效（靶 / PSO 没按 `N×` 建、resolve 没执行），它与另三端的差异会**塌回 ≈0** ⇒ 下限判据当场报警。门限 `0.02%` ⇒ **余量 ≈6.7×**；若被打穿，先怀疑"某端没生效"而不是调门限。
- **元断言**：`gpu_msaa_resolve_floor_meta`（`WILL_FAIL`，下限设成 `1%` » 实测）⇒ 证明下限判据**有牙齿**、不会退化成恒真。

**③ 零扰动**：`--msaa 1` 与不带该参数**产物逐位相同**（已按 SHA256 逐文件核过）；构造性理由见 §10 末。

---

## 7. 成本估计

| 段 | 内容 | 估 |
|---|---|---|
| 探针 | ✅ `P1`/`P2`/`P3`（`C69`）+ ✅ `P4` 读回口径（`C71`）—— **`P0` 全部完成，无剩余未知** | 已完成 |
| 落地 | `RenderSettings` + 离屏/窗口靶 + resolve + PSO 维度 + `scene_diff --msaa` | 1.5~2 天 |
| 判据 + 回写 | 程序化边界场景 + `gpu_msaa_*` + 本页回写 + `CHANGELOG` | 0.5~1 天 |

**内存代价**：`4×` 时颜色靶 + 深度靶各 **×4**（离屏 1024² 量级 = 数 MB，可接受；窗口全屏 4K 需留意）。

---

## 8. 决策（`M0`~`M5`，**已于 2026-10-13 拍板** = `decisions.md` **`D103`**）

| # | 问题 | **决策（已拍板）** |
|---|---|---|
| **M0** ✅ | **默认开启吗？** | **默认关闭（`sample_count = 1`）** —— 与 VSG（`WindowTraits::samples` 默认 `VK_SAMPLE_COUNT_1_BIT`）和 three.js（`antialias` 默认 `false`）一致；且"零扰动"是本项目的硬约束。**库默认关 = 把"开"的决定权交给消费方** |
| **M1** ✅ | 范围：只做**离屏路径**，还是**同时做窗口路径**？ | **两步走** —— **先离屏**（可机器判定、无窗口依赖、直接服务对拍），**窗口路径作为第二步**（省 ≈0.5 天，且避免 D3D typeless 特例一开始就混进来） |
| **M2** ✅ | 档位：只支持 `1 / 4`，还是任意 `1/2/4/8`？ | **采用 DG 官方口径**（§3.5.2）：颜色 ∩ 深度 `SampleCounts` 交集 + 优先 4 → 再 2 → 否则回落 1 并 `warn`。**只硬编码 `1 / 4` 两档**，能力查询仅用于**校验/回落**（PSO 变体数 **×2** 封顶） |
| **M3** ✅ | 配置落点（见 §10） | **`RenderSettings{sample_count}` 值类型**，挂 `WindowTraits::render_settings`（窗口入口）+ `initialize_offscreen(..., settings)` 形参（离屏入口）。（⚠️ **`V6.16` `X6` 修订**：两处都改持 **`ref_ptr<Settings>` 配置链**，`RenderSettings` 成为链上的 `"render"` 段 —— 现行入口表见 §11）**不挂 `View`**（MSAA 是**渲染靶**属性，靶由 `RenderEngine` 拥有；多视图时挂 `View` 会产生"同一靶两个采样数"的歧义） |
| **M4** ✅ | `render_to_image` / `render_frame` 是否**始终**走 resolve 分支？ | **否** —— 仅 `sample_count > 1` 进 ⇒ 零扰动是**构造性**的（`P4` 已实测佐证：1× 档逐位不变） |
| **M5** ✅ | ~~若 `P1` 发现四端 **sRGB resolve 语义不一致**：以某端为准 + 容差，还是统一到线性空间？~~ | ✅ **已随 `P1` 自动关闭**（四端全部线性空间、一致）⇒ **无需处置**，不引入"以某端为准"的容差 |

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
| **窗口路径** | `WindowTraits::render_settings` —— ⚠️ **`V6.16` `X6` 起它持 `ref_ptr<Settings>`（配置链）**：用户端 `auto s = asg::Settings::create(); s->set(asg::RenderSettings{.sample_count = 4}); viewer->window_traits().render_settings = s;`（链空 = 块内默认值 = 1× ⇒ 零扰动构造性） |
| **离屏路径** | `initialize_offscreen(width, height, hwnd_for_gl, threads, ref_ptr<const Settings> settings = {})` —— **离屏不走 `WindowTraits`**（`scene_diff` 直连 `RenderEngine`），故必须独立入口；`X6` 后同样收配置链 |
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
| **P0 探针** | ✅ **全部完成**：`P1` sRGB resolve 语义 · `P2` MSAA 深度靶 · `P3` 窗口路径 resolve（`C69`，2026-10-13）· `P4` 读回口径（`C71`，2026-10-13） | `asg_verification/msaa_probe/`（`P3` 走 `--window`；`P4` 随离屏档一起跑） | `P1`/`P3` 四端**全为线性**（D3D11/D3D12/VK=`188`；GL `P1` 均值=`181`、`P3` 均值=`182`）；`P2` 四端均可建 MSAA 深度靶且深度测试正确；`P4` 四端**非边缘逐位相同** | 已完成 |
| **P1 基座** | ✅ **已完成（2026-10-13）**：新建 `RenderSettings`（落 **`state`** 域，非 `app`；理由见文末口径）；`WindowTraits` 挂载；`initialize*` 接收；能力协商 + 回落告警；新增 `RenderEngine::sample_count()` 读口 | `include/asg/app/window_traits.h`、`backend/render_engine.{h,cpp}`、新增头 | **默认 `1` ⇒ 全量门禁逐位不变**（零扰动的机器断言） | 0.5 天 |
| **P2 资源层** | ✅ **已完成（2026-10-13）**：**离屏**（`C72`）= 颜色/深度按 `N` 建 + 新增单采样 resolve 靶 + 在 `CopyTexture` 前插 resolve；**窗口**（`C75`）= 自建多采样颜色 + 深度靶，`RecordTraversal` 经固定靶渲染、`render_frame` 帧内 resolve 回后备缓冲，`resize` 就地重建（口径见 §13） | `backend/render_engine.cpp`（`render_to_image` / `render_frame` / 建靶处） | `sample_count == 1` 时**不建** MSAA 靶（构造性） | 1 天 |
| **P3 PSO 层** | ✅ **已完成（2026-10-13）**：`RenderTargetDesc::sample_count` + 四处 PSO 建点设 `SmplDesc.Count`；⚠️ **变体键不加维度**（每引擎一个管线实例 ⇒ 采样数是常量，理由见文末口径） | `backend/scene_pipeline.cpp` / `modern_pipeline.cpp` | 负例（采样数与绑定靶不匹配）**必须报错**，不得静默 | 0.5 天 |
| **P4 工具层** | ✅ **已完成（2026-10-13）**：`scene_diff`（`C72`：`--msaa N` + `--require-cross-over`，且 `--msaa 1` 与不带该参数产物 SHA256 逐文件相同）+ **`viewer` / `gl_minimal`（`C75`，`M1` 第二步）** —— `viewer` 走 `WindowTraits::render_settings.sample_count`；`gl_minimal`（直连 DG）按 `P3` 自带靶 + resolve；两者均只支持 `1`/`4`、回落告警、生效值进启动日志 | `asg_verification/scene_diff/main.cpp`、`asg_examples/viewer`、`asg_verification/gl_minimal` | `--msaa 1` 与不带该参数**产物逐位相同** | 0.5 天 |
| **P5 判据层** | ✅ **已完成（2026-10-13）**：`gpu_msaa_diff_materials` / `gpu_msaa_diff_toycar`（四端互拍 ≤2%）+ `gpu_msaa_resolve`（`--require-cross-over 0.02`，MSAA 生效指纹）+ `gpu_msaa_resolve_floor_meta`（`WILL_FAIL` 元断言） | `asg_verification/CMakeLists.txt`（门禁注册地）+ `scene_diff` 新增 `--require-cross-over` | 见 **§6.1**（原文"半黑白边界"在生产路径不可实现，已改口径） | 0.5~1 天 |
| **P6 收口** | ✅ **已完成（2026-10-13，`C72`）**：`CHANGELOG` 节点 + `verification/msaa.md` **§5.1**（生产路径实测）+ `roadmap_v6` V6.4 行 / `backlog` P2-6 / `decisions` `D103` 状态与口径 + 本页 §5/§6/§11/§12 回写 | — | 门禁全绿（`gpu` **57/57** + 非 `gpu` **21/21**） | 0.5 天 |

**依赖**：`P0 → P1 → P2 → P3 → P4 → P5 → P6`，**严格串行**（`P0` 决定 `P2` 的实现细节，`P1`/`P4` 决定 `P5` 的期望值）。
**进度**（2026-10-13 更新）：✅ `P0`（`C69`/`C71`）+ ✅ `P1` + ✅ `P2` + ✅ `P3` + ✅ `P4` + ✅ `P5` + ✅ `P6`（`C72`）
⇒ **`P0`~`P6` 全部收口**；且 **`M1` 第二步（窗口路径 + `viewer`/`gl_minimal` 的 `--msaa`）已随 `C73`/`C75` 收口** ⇒ **`V6.4` 完成**。
门禁现状：`gpu` 组 **57/57 绿**（275.29 s；含 4 条 MSAA 生产路径档 + 4 条 `*_window`）、非 `gpu` 组 **21/21 绿**（9.05 s）。

---

## 12. 落地口径（`P1`/`P3` 相对 §5 原设计的两处偏差，2026-10-13）

1. **`RenderSettings` 落 `state` 域，不是 §5 `1` 写的 `app` 域**：该类型要出现在 `backend` 的**公共签名**
   （`RenderEngine::initialize*` 形参）里，而 `app` 域**依赖** `backend`（`window_traits.h` include
   `render_engine.h`）⇒ 放 `app` 会造成方向倒置。`state` 是零依赖纯数据（且 `P1` 本就要对 `backend` 可见）。
2. **PSO 变体键不加 `sample_count` 维度**（§5 `3` 预计"变体数 ×2"）：`ScenePipeline` / `ModernPipeline`
   是**每引擎一个实例**（`create_render_path` ← `RecordTraversal` ← `RenderEngine`），一个引擎的采样数是
   常量 ⇒ 缓存键无需该维度。真实代价只是"开了 MSAA 时那套 PSO 按 `N×` 建"，**不是**键维度翻倍。
   采样数的**单一真源** = `RenderTargetDesc::sample_count`（离屏 = 能力协商后的实际值）⇒ 靶与 PSO 同源，
   不一致在构造上不可能（这正是 §6 "PSO 维度生效"那条负例不适用、且更强的理由）。

> **名字（`RenderSettings` vs `RenderOption(s)`）**：V6.4 落地时的新增命名**故意不提前定死** —— 它属于
> 尚未规划的整体 OPT 机制，等机制拍板时一起定。决策记录见 `docs/decisions/backlog.md`
> 「2026-10-13：`RenderSettings` 的命名与归属」。

---

## 13. 窗口路径落地口径（`M1` 第二步，2026-10-13 = `C75`）

1. **唯一手段 = 自建多采样靶**：交换链图像是单采样（`SwapChainDesc` 无采样字段）⇒ 开 MSAA 只能
   **自建**颜色 + 深度靶渲染，`render_frame` 帧内 `ResolveTextureSubresource` 回后备缓冲。
2. **recipe 逐条照 `P3`**（硬约束见 `verification/msaa.md` §4.1）：D3D 端颜色靶建 `TYPELESS` +
   **显式 sRGB 的 RTV 视图** + resolve **显式指定 sRGB 格式**；VK / GL 直接按 sRGB 建。
   生产代码里对应的注释就在 `create_window_msaa_targets` 上方 —— **改这段前先读那段注释**。
3. **靶经"固定靶"交给 `RecordTraversal`**：靶结构是 `Impl` 的成员（`fixed_target_`），traversal 持**观察
   指针** ⇒ `resize` 只**就地改写内容**、绝不换地址；沿用离屏路径已有的 `use_fixed_target_` 机制，
   **没有**新增"每帧传靶"的接口（同 §12 `2` 的"单一真源"思路）。
4. **建不出靶 ⇒ 回落 1× 并告警**（不是静默跳过）：PSO 的 `SmplDesc.Count` 与绑定靶**必须同采样数**，
   不一致 DG 直接报错 ⇒ 回落是唯一能继续跑的选择；回落同时把 `sample_count_`（**单一真源**）改回 `1`，
   保证 PSO / 靶 / 读回路径三者一致。
5. ⚠️ **窗口路径没有读回通道 ⇒ 没有逐像素判据**：生产引擎无法（也不应）从后备缓冲读回做对拍。故其
   正确性由 **`gpu_msaa_*_window` 4 条**（`msaa_probe --window`，同一条 DG 路）+ **人眼落盘**守。
   **这是一条明确接受的边界、不是遗漏** —— 将来若有了 `--screenshot` 类能力，再升级成机器判据。

