# asg 路线图 v4：GL 与现代化的分离（后端策略分叉）

> **状态（2026-09-11）：里程碑 F 全部完成**（F.0 口径 / F.1 对拍基建 / F.2 后端分叉 / F.3 槽位通道 /
> F.4a 契约基础设施 / F.4b-1 单文件双入口 / F.4b-2 T2a / F.4b-3 T2b / **F.4b-4 T1 契约轨（四端通用）**
> / F.4 收尾项全数处置：① 双材质对照 ✅ 已落地（T1-P1 前置）② T1-P4 契约扩展 ⛔ 收敛关闭（D82）
> ③ shader 热重载 ⛔ **正式关闭**（D83，评估后判定当前无用，留触发条件））。
> **下一里程碑 = 四库拆分**（`asg` / `pls_scenegraph` / `pls_examples` / `pls_data_bridge`，
> 总集以 fetch 链接三者、四库在 GitHub 建库开源）——**本期不做实现**，见 `decisions.md` **D80**。
> 其余 §1 承接清单中未排期项（`double_sided`、中文路径 a/b/c、E.1 线程扩展、Trackball 债等）维持原状。**
> 主线：**取消 DG OpenGL 后端对全后端架构的"否决权"**——共享层（场景遍历 / 材质 / 光照纯数据语义）
> 不变，**分叉层**（per-draw 可变状态如何送达 shader、纹理组织、PSO/SRB 绑定）按后端切：
> 现代端（Vulkan / D3D11 / D3D12）走标准 descriptor / per-draw uniform + 独立 mip 纹理，吃到
> 结构与性能红利；GL 保留现有 attribute 折入 + 单 `Texture2DArray` + slice 路线复刻同一视觉效果，
> **不再约束现代端架构**。
>
> **验收口径（2026-09-11 决议，§3 MD5）**：GL **不降级为 dev-only**——四端由
> `-m gl/vk/d3d11/d3d12` 运行期自动切换，不做 dev 入口、不做 CMake 构建期排除；对拍为**双轨**：
> 现代三端共享同一提交路径（同源档），GL 为独立复刻实现并与 **VK（基准）** 对齐（跨实现档）。
>
> 先验决策与事实引用（不再重复论证）：
> - `docs/decisions/backlog.md` 2026-09-09「后端『现代化 / GL 分道』里程碑」条目（三步路线 + 对拍容差三级
>   + 槽位通道约束 + GL dev 入口 + WebGPU 触发条件）；
> - `docs/troubleshooting/gl_backend.md` §8.3（DG GL per-draw 纹理切换缺陷）/ §8.4（texture array 绕开）/
>   §8.5（per-draw uniform 在 GL 系统性不可用，三种官方机制均失效）；
> - `docs/planning/archive/roadmap_v3.md` §3 D8（分道决议）。

---

## 0. 背景与范围

**背景**：DG OpenGL 后端为官方 legacy 模拟后端，实测同一 PSO 连续 draw 间的任何变化（换 SRB/纹理、
per-draw uniform 三种机制、inline constants）均不按 draw 重放，官方无修复预期。v3 期间为保 GL 画面
一致，asg 被迫走「每几何常量全部折进顶点 attribute + 单 Texture2DArray + slice」的统一路线
（E3-s-b 回退），材质参数、世界矩阵、纹理 slice 全部进顶点——**架构被 legacy 后端反向塑造**。

**要解决的**：让现代端恢复标准 per-draw 数据通道与正常纹理组织（mip/SRB），同时保住 GL 可运行。

**范围边界（明确不做）**：
- 不为删而删的 GL 移除——GL 保留为**独立复刻实现（一等验收对象，参与对拍）**，不做 dev 降级；
- PostProcess（Bloom/TAA/AA）、IBL 预滤波等画面质量项（随 DiligentFX 另行评估）；
- WebGPU：记远期，附**触发条件**（DG WebGPU 后端达可用稳定性 + 出现明确 Web 部署需求，两者同时
  满足再评估），不做僵尸项。

---

## 1. v3 承接清单

| 来源 | 项 | v4 处置 | 状态 |
|---|---|---|---|
| v3 E.3 | 尾部扩展：`Material.sampler` 接入 / emissive / double_sided | 随 F.2「以 emissive 切开 backend」一并落地 | ✅ **全部落地**：`Material.sampler` + emissive（F.2b）；**`double_sided` 于 2026-09-12 补齐**（剔除模式成为 PSO 状态 + `FrontCounterClockwise` 首次显式设定，见 `CHANGELOG.md` 同名节与 §4 第 5 条） |
| v3 §6 | 中文路径 a/b/c（argv 转宽 / assimp `aiFileIO` / stb UTF8） | 移交 `docs/decisions/backlog.md` 随手项，按需补 | ⬜ 未排期 |
| v3 D2 | CommandGraph | 已结案：**不恢复** | — |
| v3 E.1 | 大场景线程扩展性 / 运行期动态数据多线程接入 | 随 F 系列后评估 | ⬜ 待触发 |
| v2 §4.4 | Trackball 债 ① ②（未排期）、③ ⑤（待触发） | 同 v3，随触发条件 | ✅ **2026-10-08 全部偿还**（Trackball 按 VSG 原版完整重写，⑥ 亦一并还）⇒ `CHANGELOG.md` **C37** |
| backlog | 动态场景分级（A/B/C）、glTF2 资产格式、配置化 JSON | 与 v4 正交，按需穿插 | ⬜ 未排期 |

---

## 2. 里程碑 F：后端策略分叉（主目标）

### 2.1 总览与依赖

```
F.0 验收口径落定（GL 一等复刻实现 + 双轨对拍，以 VK 为基准）
   ↓
F.1 自动对拍基建（离屏渲染 PNG + 像素 diff，容差按「同源 / 跨实现」分档）
   ↓
F.2 以 emissive 为真实需求切开 backend（现代端 per-draw uniform + 独立 mip 纹理；GL 保留现状）
   ↓
F.3 现代端槽位通道成熟 + 材质参数带宽验证
   ↓
F.4 外部 shader 接入（F.4a 契约基础设施 ✅ → F.4b 接入开放）
```

### 2.2 步骤明细

| # | 步骤 | 域 | 内容 | 依赖 | 验收 | 状态 |
|---|---|---|---|---|---|---|
| F.0 | 验收口径落定（GL 一等） | 文档 | GL 保留**一等复刻实现**：`-m gl/vk/d3d11/d3d12` 运行期自动切换，不做 dev 入口、不做 CMake 构建期排除；验收改为「现代三端同源 + GL 独立复刻」双轨对拍，以 VK 为基准（§3 MD5） | 无 | 文档口径落定（本表 + §2.3 + §3 MD3/MD5/MD6/MD7） | ✅ 2026-09-11 |
| F.1 | 自动对拍基建 | backend + tools | backend 新增离屏渲染目标（窗口 / 离屏解耦 + staging 读回，§3 MD7）→ `tools/scene_diff` 四端离屏出 PNG → **同一次运行内互比**（① 现代三端同源档 ② GL↔VK 跨实现档）；**容差分档提前定死**（`exact` ≤1/255 仅同机同端回归；同源档 ≤3/255；跨实现档 ≤8/255 实测校准）；跨端 golden 图不入库；对拍场景集固定：① ToyCar ② 材质球矩阵 ③ 动态变换压力 | F.0 | ✅ 2026-09-11：三场景四端全 PASS（逐通道 max ≤1/255：materials 1/1/1，transform 0/0/1，toycar 0/0/1），ctest 3/3 | ✅ |
| F.2 | 以 emissive 切开 backend | backend | 现代端恢复 per-draw uniform + 独立 mip 纹理 + per-material SRB；emissive（factor + 贴图）作为首个分叉层真实需求；GL 保留 attribute + array 复刻；此时才抽 `RenderPath` 策略接口（双实现真实出现） | F.1 | ✅ **2026-09-11 完成**（F.2a+F.2b）：`RenderPath` 分叉 + 现代端 per-draw uniform 槽（顶点 stride 44）+ 独立 mip 纹理 + per-material SRB + `Material.sampler` + emissive 两端落地；三场景四端对拍 PASS（现代三端 max=0；GL↔VK 超限占比 ≤1.5%，限 2%），`--threads 0/4` 均通过 | ✅ |
| F.3 | 槽位通道 + 材质带宽 | backend | per-draw 数据走**槽位通道**（每路径多块 64KB，按需增长 → 每 draw 写槽 → SRB 引用槽位 offset）；⚠️ **勿退回"每 draw 独立小 UBO 创建/绑定"旧路**；材质球矩阵扫描验证参数带宽 | F.2 | ✅ **2026-09-11 完成**：容量 256 → **16384 draw/路径**（`grid 40` = 1600 draw 跨 7 块 PASS，现代三端 max=0）；吞吐可测（D3D12 1600 draw：单线程 17.3ms/帧 → 4 worker 6.4ms/帧）；回归五场景四端 PASS；ctest 3/3 | ✅ |
| F.4a | Shader 契约基础设施 + 走甲 | backend + docs | 契约**单一真源**（`backend/shader_contract.h`）+ `load_shader`（asg 自展开 `#include` + 契约校验）+ `AsgPSInput` 结构体（**走甲**：PS 不再声明 `DrawItem`；成员名为契约、语义索引各端自定）；权威文档 `reference/shader_contract.md` | F.2 | ✅ **2026-09-11 完成**：三场景四端 PASS（现代三端 max=0；GL↔VK 0.0000% / 0.0000% / 0.3827%），GL 端与 F.2b 归档产物**逐位相同**；ctest 3/3 | ✅ |
| F.4b-1 | 单文件双入口（P1） | backend + shaders | `load_shader_program`：按 `#pragma vertex`/`#pragma fragment` 切分为 VS/PS 两份源（各含公共区、各自过契约校验）；现代端 shader 改用单文件 `record.hlsl`（即用户书写样板） | F.4a | ✅ **2026-09-11 完成**：三场景四端 PASS 且与改造前**逐位相同**（12/12 端 PNG 哈希一致）；ctest 3/3 | ✅ |
| F.4b-2 | 外源 shader 接入开放（T2a） | backend + tools | `Material::shader`（文件名，相对 `shaders/`）→ `ModernPipeline::pso_for` 建独立 PSO（VS 复用内置）+ SRB 缓存键含 PSO；GL 端**显式拒绝**并回退内置；include 支持相对 includer 解析 | F.4b-1 | ✅ **2026-09-11 完成**：`scene_diff --scene custom` 现代三端 max=0；回归三场景四端 PASS；ctest 3/3 | ✅ |
| F.4b-3 | 外源 shader 接入开放（T2b：完整 VS+PS） | backend + tools | **同一** `Material::shader` 字段按文件形态自动分轨：有 `#pragma vertex` = T2b（用户 VS + 用户 PS），否则 = T2a；`load_shader_program` 放宽为三形态；`create_pso` 参数化 VS；轨道打日志（否则"生效"与"回退内置"无法区分） | F.4b-2 | ✅ **2026-09-11 完成**：`scene_diff --scene customvs` 现代三端 max=0（t=0/4）；**A/B 证明用户 VS 生效**（仅改 VS 形变 → 图像哈希改变、content 8.71%→8.66%；复原后哈希回到基线）；回归五场景四端 PASS；ctest 3/3 | ✅ |

| F.4b-4 | 外源 shader 接入开放（T1 契约轨） | backend + shaders + tools | **`pls_*()` ABI 四端通用**：契约真源 T1 常量 + 加载器 T1 形态（判据取用户源原文 / 展开前-后分工校验 / 用户源+包装源拼接）+ 4 个 ABI/包装文件 + GL 端 `t1_pso_for`（复用内置 GL VS + PSO 模板只换 PS）+ `GlCompatPath` 接受 T1 | F.4b-3 | ✅ **2026-09-11 完成**：T1 四端 PASS（现代三端 max=0；GL↔VK max=1 / 0.0000%）；**T1 复刻内置四端逐位一致（BIT-IDENTICAL）**；两条负例精确拦截；回归四场景×t0/4 与 F.3 逐项一致；ctest 3/3。设计/审查记录见 `planning/t1_contract_abi.md` | ✅ |

> **共享槽位填充逻辑**：分叉只在"槽位内容如何抵达 shader"（现代端 offset 引用 vs GL 折顶点）——
> 双轨只维护一份填充代码，见 `docs/decisions/backlog.md` 后端分道条目第 2 步。

### 2.3 里程碑验收汇总

- 对拍报告：现代三端（VK/D3D11/D3D12，共享同一提交路径）逐场景**同源档**通过；
- 对拍报告：GL（独立复刻实现：attribute 折入 + TextureArray）与 VK 逐场景**跨实现档**通过
  （容差独立实测校准，不套用同源档，§3 MD6）；
- 四端同等构建、同等可运行（`-m` 运行期自动切换；无 dev 入口、无构建期排除）；
- 共享层（`collect_draw_items` / 材质 / 光照）在分叉前后保持**单一实现**，无散落的
  `if (backend == GL)` 双路径；
- ctest 全绿；无新增 lint。

---

## 3. 关键技术决策（需在里程碑内逐项确认）

> 编号为**里程碑内局部编号**（`MD` = Milestone Decision），与 `docs/decisions/decisions.md`
> 的项目级决策编号（`D1~D82`）**独立**，引用时须注明来源。

| # | 决策 | 选项 | 参考/约束 |
|---|------|------|-----------|
| MD1 | 分叉层边界划定 | 共享层与分叉层各覆盖什么 | 提案：共享＝collect / 材质纯数据 / 光照语义；分叉＝「每 draw 可变状态送达方式」+ 纹理组织 + PSO/SRB 绑定 |
| MD2 | 现代端资源组织 | 独立 mip 纹理 + per-material SRB vs bindless / descriptor indexing | 首期独立纹理即可；bindless 后置（DG 支持度再评估）→ **2026-09-11 已实测**（`docs/verification/dg_resource_arrays.md`）：**bindless / 资源数组四端均不成立**，维持"独立 mip 纹理 + per-material SRB" |
| MD3 | GL 的长期定位 | 独立复刻实现（保留，参与对拍）vs 未来移除 | 已定（MD5）：保留为一等复刻实现，与 VK 双轨对拍；不做 dev 降级 / 构建期排除 |
| MD4 | 对拍工具形态 | example（如 `model_diff`）vs 独立 tools | 已定：独立 `examples/scene_diff`（四端单进程离屏 + 两阶段互比，参考 `model_viewer --quad` 既有模式）。**现状（2026-09-11）：已迁至 `tools/scene_diff`**，`mt_stress` / `material_diff` / `gl_minimal` 一并归入 `tools/`；`examples/` 只留演示且将来独立成工程 → `decisions.md` D79 |
| MD5 | GL 定位与验收口径 | 四端运行期自动切换、不做 dev 入口 / 构建期排除；对拍以 VK 为基准 | 2026-09-11 决议（取代原 F.0「GL 降为 dev-only + `--backend=gl-dev`」口径） |
| MD6 | 对拍容差档位 | **同源档**（VK/D3D11/D3D12）：逐像素严格 —— 超限像素占比必须为 0（等价 max ≤ `--modern-tol` 3/255）；**跨实现档**（GL↔VK）：**超限像素占比 ≤ `--gl-over` 2%**（单像素差阈值 `--gl-tol` 8/255 仅用于统计）；`exact` ≤1/255 仅同机同端回归；跨端 golden 图不入库 | 2026-09-11 实测校准：两条路径的浮点顺序不同 → **几何边缘像素**必然落在不同三角形覆盖上（max 可达 255），但占比 <1.5%、视觉无感；GL 无 mip 也计入该档 |
| MD7 | 离屏渲染实现路线 | backend 自建 `RenderTarget` 抽象（窗口 / 离屏目标解耦）+ staging 读回；不引入 DG `GraphicsTools` | 对齐 VSG「`RenderGraph` 的 framebuffer 优先」（`RenderGraph.cpp:123-135`）；DG GL 后端无无窗口创建设备 API（须借隐藏窗口取 GL context，`GLContextWindows.cpp:59-209`） |

---

## 4. 排期建议

1. **F.0 + F.1 已完成**（口径与地基；对拍基建见 `tools/scene_diff`，容差分档实测校准为
   同源档逐像素严格、跨实现档「超限占比 ≤ 2%」）；
2. **F.2 已完成**（F.2a 分叉骨架 + 现代端 uniform 槽；F.2b 独立 mip 纹理 + per-material SRB +
   `Material.sampler` + emissive 两端落地）。下一步 **F.3**：槽位通道（环形/持久映射）+
   材质参数带宽验证；
2.1 **F.4a / F.4b 全部完成**（2026-09-11，含 **F.4b-4 T1 契约轨**）：shader 契约基础设施（单一真源 +
   加载期校验 + `AsgPSInput` 走甲）与外部 shader 接入（P1 单文件双入口 + T2a 仅 PS + T2b 完整 VS+PS +
   **T1 四端通用 ABI**；GL 端对 T2 显式拒绝并回退内置）。权威文档 `docs/reference/shader_contract.md`，
   设计/审查记录 `docs/planning/t1_contract_abi.md`；
2.2 **F.4 收尾项（文首"下一步"的落地清单）**：~~① `scene_diff` 单次运行双材质对照模式~~ →
   ✅ **已完成**（作为 **T1-P1 前置**落地：`--scene t1` 自动启用阶段③「同一次运行内双材质对照」，
   每后端各渲内置与 T1 两版后按 `exact` 档互比，输出 `[replica] builtin vs t1: …`；
   见 `planning/t1_contract_abi.md` §6。2026-09-11 起 F.4 收尾的 `--expect-replica` 亦复用该阶段）；
   ~~② T1-P4 契约扩展（额外纹理 / 自定义 uniform）~~ → **已收敛（2026-09-11，经对抗审查）**：
   **额外纹理不做**（与 F.2b「独立纹理 + per-material SRB」是输出契约类型差异，且整体 array 化 = 回退
   F.2b / MD1 架构红线）；**ABI core 冻结，扩展能力走 T2 自声明轨**；仅落地 §3「自定义 uniform」，
   定位**验证实例**（非需求驱动）。→ `decisions.md` **D82**、`planning/t1_contract_abi.md` §6/§8；
  ③ ~~shader 热重载~~ → ⛔ **正式关闭（2026-09-11）**：评估判定**当前无用**（改 shader 重跑一条
   `scene_diff` 只需数秒，而热重载要付"监听文件 + 重走 `load_shader` + 重建 PSO/SRB + 四端 PSO
  缓存失效"的代价），**后续出现真实需求再启用** → `decisions.md` **D83**。至此 **F 系列全部完成**。
2.3 **§3 自定义 uniform 验证实例 ✅ 已落地（2026-09-11）**——R4 的实测数字：**19 个文件 + GL 端
   stride 64→80（+25% 顶点带宽）**、现代端近乎零成本（槽 176→192B，余 64B）。默认恒等下**零扰动**
   （`gpu` 17/17、全量 20/20），改参数四端皆变、反证成立 → `CHANGELOG.md` 同名节、
   `reference/shader_contract.md` §13；
   **已完成（2026-09-11）**：✅ **⑤ 外源 shader 静默回退判据**（后端暴露 `UserShaderState` 三态
   not-requested / active / rejected + `scene_diff --expect active|rejected`，堵掉"被拒后回退内置仍报
   PASS"的假绿通道）+ ✅ **④ `scene_diff` 接入 CTest**（`gpu` 组 15 条：T1/T2 正例 + 2 条契约负例 +
   GL 拒 T2 用 `WILL_FAIL` 断言 + 4 场景 × t0/4 回归；fixture 入库 `tools/scene_diff/fixtures/`；
   `enable_testing()` 上提到源码根）。⑤ 是 ④ 的前提——缺判据时注册只会得到"永远绿的空测试"。
   详见 `CHANGELOG.md` v4 F.4 收尾节、`docs/verification/README.md`；
3. F.3 与 backlog「动态场景分级」的槽位设计保持一致，勿脱节；
4. 每个 F 步完成即更新本文件状态列与 `CHANGELOG.md`。

5. **v4 收官判定（2026-09-12）**：里程碑 F **全部完成**且 §2.3 五条验收汇总**逐条复核通过**——
   ① 现代三端同源档（逐像素严格 max=0）✅；② GL↔VK 跨实现档（超限占比 ≤2%，实测 ≤1.5%）✅；
   ③ 四端同等构建/运行（`-m` 运行期切换，无 dev 入口、无构建期排除）✅；
   ④ **共享层单一实现**——`src/` 全仓复核：`scene_collect` / `material` / `lights` **零 `if (backend == GL)`**，
   仅存的按后端分支都在 `render_engine.cpp` 的**能力差异**（fence 支持 / 无 deferred context / 读回行序）
   与一处**一次性 stamp**（`:409 legacy_gl`）✅；⑤ `ctest` **25/25** + **lint 零诊断** ✅。
   → 本文件自 2026-09-12 起为**已收官**档；下一里程碑 = 四库拆分（`decisions.md` **D80**，未排期）。

6. **§1 承接清单的唯一欠账已补齐（2026-09-12）**：`double_sided` 落地（此前 ①②③④⑤ 均已处置，
   仅它写着"随 F.2 落地"而未落）。补齐后 **v4 全部条件闭合**，现有对拍场景已覆盖两条分支
   （程序化盒体 = 单面剔除 / ToyCar glTF `doubleSided:true` = 双面不剔除）→ `CHANGELOG.md` 同名节。
   ⚠️ **GL 端边界（同日实测）**：DG 的 GL 后端**不应用** PSO 的 `CullMode`（反证不变画面）⇒ 双面
   开关在 GL 端**无视觉效果**（等价始终双面 = 零回归）。属 §8.10 记录的"legacy 后端能力不完整"，
   **不影响 v4 收官判定**（GL 定位为一等**复刻**实现，其验收口径不含剔除收益）；
7. **逐 draw 管线状态的能力边界已归档（2026-09-12）**：DG 无运行期光栅状态 API ⇒ 四端只能"多份
   PSO"；`double_sided` 的变体数有界（`2 × shader 数`）故"逐 draw 改剔除"**已可用**。四端原生
   dynamic state 能力对照与触发条件见 `decisions/backlog.md` 2026-09-12 同日条（**未排期**）。

---

## 5. 决策与映射归档

- **架构决策**记入 `docs/decisions/architecture.md`：本轮新增 **ADR-011**（后端策略分叉：现代端一等 +
  GL 一等复刻，2026-09-11）；
- **分叉层的实测约束/坑**统一维护在 `docs/troubleshooting/gl_backend.md`（v4 各步为 **§8.6~§8.10**），
  勿在多处分散；
- ~~关键差异/坑记入 `docs/reference/vsg_migration/16_backend_mapping.md`~~ —— 该目录自 2026-09-07 起
  **冻结**（见 `docs/README.md` §3：只做 VSG 差异档案、不维护当前实现状态），**v4 不再回填**；
- GL 后端能力边界事实统一维护在 `gl_backend.md`，勿在多处分散。
- **本档已收官（2026-09-12）**；后续里程碑立项为 `planning/roadmap_v5.md`（**四库拆分**，`decisions.md` D80）。
