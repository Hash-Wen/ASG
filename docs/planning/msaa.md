# MSAA 落地评估（v6 `V6.4`）—— **待拍板**

> **归属**：`roadmap_v6.md` §B.1 **`V6.4`**（批次 4 首项）｜**日期**：2026-10-13 ｜ **状态**：**评估页（不动代码）**，待拍板 `M1`~`M5`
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

## 4. 动手前的未知与探针（必须先测，`M5` 依赖 P1）

| # | 未知（为什么它是真风险） | 探针设计 |
|---|---|---|
| **P1**（头号） | **`RGBA8_UNORM_SRGB` 上的 resolve 在哪个空间平均？四端是否一致？** 若某端按"编码字节平均"、其余按线性空间，四端对拍**必然红**，且表现为"只有边缘像素不同"（极难定位） | 一张程序化"半黑半白"边界：MSAA 4× 的边缘像素**期望值差得远** —— 线性平均 `0.5` → sRGB 编码 ≈ **188**；字节平均 `(0+255)/2` ≈ **128** ⇒ 两个假设**可判别**。四端各跑一次 |
| **P2** | **MSAA 深度靶**（`D32_FLOAT` + `SampleCount=N` + DSV）四端可用性：`ddx_probe` **没建深度** ⇒ 未经实测；GL 端尤其要验 FBO 完整性 | 在 `ddx_probe` 的 MSAA 档上补深度靶 + DSV，四端跑一遍 |
| **P3** | **交换链路径**：resolve 的 dst 是**后备缓冲纹理**（`GetCurrentBackBufferRTV` 对应纹理）—— DG 是否允许把它当 resolve dst？ | `gl_minimal` 或 `viewer` 加一个 `--msaa 4` 手动档，四端看画面 |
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

## 8. 待拍板 `M1`~`M5`

| # | 问题 | 建议 |
|---|---|---|
| **M1** | 范围：只做**离屏路径**，还是**同时做窗口路径**？ | **两步走** —— 先离屏（可机器判定、无窗口依赖、直接服务对拍），窗口路径作为第二步 |
| **M2** | 档位：只支持 `1 / 4`，还是任意 `1/2/4/8`？ | **`1 / 4` 两档**起步（PSO 变体只 ×2；能力查询用 `SampleCounts` 挡非法档） |
| **M3** | `RenderSettings` 落在 `app` 域（`View` 持有）还是 `state` 域（纯数据）？ | `app` 域（与 `Camera::Viewport` 同层；它是运行期渲染配置，不是可序列化的纯数据） |
| **M4** | `render_to_image` 是否**始终**走 resolve 分支？ | **否** —— 仅 `sample_count > 1` 进 ⇒ 零扰动是构造性的 |
| **M5** | 若 `P1` 发现四端 **sRGB resolve 语义不一致**：以某端为准 + 容差，还是统一到线性空间？ | **必须 P1 实测后再定**（P1 未跑前不给建议 —— 三种处置的代价差一个量级） |

---

## 9. 边界（先说清不做什么）

- **不做 FXAA / TAA / SMAA** —— 后处理抗锯齿属**消费方**（`backlog.md` P2-6 既定口径），不进库。
- **不动 IBL 的采样数**（`ibl_cache` 全交给 DG `PBR_Renderer`，且 IBL 预计算与主渲染靶无关）。
- **不引入 `RenderPass`**（DG 的 `pRenderPass` 路径会连带改 PSO 描述语义，与现有四端 12 个变体模板冲突面太大）。
- **不做"任意采样数"的泛化**（`M2` 若选 `1 / 4`，就硬编码两档；能力查询只用于**校验**非法档）。
