# 遗留问题总表（open issues）

> 建立：2026-10-27（文档审计 Pi 阶段）。目的：把散落在 `backlog.md`、`shadows.md` §12、
> `api_ergonomics.md` §2、以及实测中发现的"问题/TODO/遗留 BUG"汇成**一张索引**。
> 每条只给"一句话 + 出处 + 状态"，详情以出处文档为准，**这里不复制正文**（避免二次漂移）。
>
> 状态含义：🔴 真 bug（正确性/稳定性）· 🟡 待做能力项 · ⚪ 工程/外部可用性 · 🔵 已知非缺陷（暂缓）。

## 1. 真 bug（正确性 / 稳定性）

| # | 问题 | 证据 | 出处 | 状态 |
|---|---|---|---|---|
| 1 | `gpu_msaa_diff_toycar`：VK vs D3D12 在 MSAA 4× 下有 **1 像素 max=5** 差 | 用"摘掉阴影衰减"的 shader 对照跑，读数一字不差 ⇒ 与阴影无关 | 实测（无专条） | 🔴 未修 |
| 2 | ~~`gpu_rg_*` **并行跑偶发失败**，单独跑通过~~ | GPU 争用（多后端同时占卡） | 实测；`shadows.md` §12-3 注明"不含 rg_*" | ✅ **已处置（2026-11-04）**：`asg_verification/CMakeLists.txt` 给整个 `gpu` 组加 `RESOURCE_LOCK asg_gpu_device`（CTest 互斥 ⇒ 组内串行）；要吃满卡用 `-DASG_GPU_TESTS_PARALLEL=ON` 恢复并行（已知会偶发）。属测试编排，非产品代码 |
| 3 | GL 端一条 `SampleCmpLevelZero` stub 日志噪音 | DG HLSL→GLSL 转换器对函数体内 `#if` 不生效 ⇒ `#else` 分支也被扫到 | `shadows.md` §12-1 | 🔵 不影响渲染，待"两套比较拆两个 shader 文件" |
| 4 | ~~GL 与三端**整体颜色/明暗**差异~~（历史：掠射视角 IBL 曾达 14.5%） | ✅ **2026-11-04 实测无差异**：`gpu_two_textures`（vk,gl × 3 视角）与 `gpu_rg_materials_t0`（四端 × 3 视角）均 `max=1 / mean=0.000 / over(8)=0.0000%`；四端 `mean rgb` **逐位相同**（如视角0 全为 `(171.28, 184.69, 205.84)`） | `backlog.md` 2026-10-22 | ✅ **当前无差异**。⚠️ 覆盖范围 = `materials` / `two_quad` 两场景 × 3 环绕视角；**没有**专门的「掠射视角 IBL」场景，若将来复现需另建该场景再验 |
| 5 | ~~**`DatabasePager::loading_` 裸指针 key 的 UAF**~~（`std::map<const PagedLOD*, std::future<...>>` 的 key 是裸指针，PagedLOD 在加载期间被销毁 ⇒ `merge_completed()` 解引用悬空指针） | — | 2026-10-29 发现 | ✅ **已修（2026-11-04）**：分页调度重构为「线程池 + 队列」后，`loading_`（`std::map<const PagedLOD*, future>`）**整个删除**，取而代之的 `LoadTask` / `LoadResult` 的 `lod` 字段都是 `ref_ptr<PagedLOD>`（强引用）⇒ 不存在「key 悬垂」的路径。**注**：原计划是「单开工单、不随布局改造顺手改」，实际是随分页重构消除的（重构替换了该数据结构本身），已在 `CHANGELOG` 记录 |

## 2. 待做能力项（V7 收尾 + V8 候选）

| # | 项 | 出处 | 状态 |
|---|---|---|---|
| 1 | **场景级材质合并**（`material_switches` 有数据支撑，优先级低于能力线） | `backlog.md` 2026-10-22 | 🟡 未排期 |
| 2 | shader 路径收敛 **per-engine**（当前"太散"） | `backlog.md` 2026-10-19 | 🟡 已认可、未排期，估 ≈1.5h |
| 3 | ~~**分层 / 多 bin（渲染队列）+ 透明排序合并**~~ | `roadmap_v7.md` V7.3 | ✅ **已收官（2026-10-22）**：`Group::set_render_bin` + 排序键 + `gpu_draw_order`/`gpu_bins_*` 门禁（本条此前误抄 `backlog.md` 2026-10-19 旧条目为"待做"，2026-10-27 核对更正） |
| 4 | **场景数据库（OSGB 组织形式）** | `backlog.md` 2026-10-19 B | 🟡 V8 候选，评估页待出 |
| 5 | ~~**DG GL per-draw 缓存失效 bug**~~ | `roadmap_v7.md` §F | ❌ **已作废**（GL 统一走 `ModernPath` 后不需要，`GlCompatPath` 已物理删除；本条此前误抄 `backlog.md` 旧条目，2026-10-27 核对更正） |
| 6 | ~~`DrawItem` 容量即将填满（256 B / 槽 256 B）~~ | `backlog.md` 2026-10-20 | ✅ **已解除（`dda5d49`，2026-11-24）**：迁 `StructuredBuffer`，现 payload **272** / 槽 **512**；容量不再是瓶颈（加字段零布局成本）|
| 7 | 逐 draw 管线状态（剔除类）的**四端能力边界** | `backlog.md` 2026-09-12 | 🟡 未排期 |
| 8 | 动态场景分级策略 | `backlog.md` 2026-09-09 | 🟡 备忘 |
| 9 | glTF 往返 **R5 顶点量化保真**（当前"解量化成 float"语义无损，仅文件更大） | `gltf_roundtrip.md` §3 | 🟡 可选 |
| 10 | 影子边缘软化（3×3 PCF → 5×5/泊松 / 放宽视锥 / `--shadow-soft`） | `shadows.md` §12-2 | 🔵 观感，暂缓 |

## 3. 工程卫生 / 外部可用性（"三座老山"）

| # | 项 | 状态 |
|---|---|---|
| 1 | ~~**零 CI**（无 `.github`）~~ | ✅ **workflow 已落地（2026-11-05）**：`.github/workflows/ci.yml` —— 自托管 `[self-hosted, windows, x64, gpu]`，两层门禁（CPU 单元测试五组 → `ctest -L gpu` 四端对拍），失败时上传 `.dmp` 与测试产物；`concurrency` 取消同分支旧任务（GPU 是独占资源）。**托管 runner 不可行**（无 GPU + 无 Diligent install，配置期硬依赖 `DILIGENT_INSTALL_DIR`）。⚠️ **尚未实跑**：需在自托管机器上用 `workflow_dispatch` 触发一次确认 |
| 2 | **Windows-only**（未验证其它平台） | ⚪ 未动 |
| 3 | **文档漂移** | ✅ 本轮已治：`doc_code_refs` 硬门 + `INDEX.md` + 归档标记（293→0 悬空） |
| 4 | **UBSAN/TSAN** 被 clang 工具链阻塞（本机无 clang） | ⚪ 接线已就绪，触发条件与风险点见 `roadmap_v7.md` §B/§F 第 7 条 |
| 5 | **API 易用性**（8 条摩擦点：`PixelFormat` 魔法数 37、`set_view` 灯重载、几何工具、`Result<T>` 等） | ⚪ 等对照基准（用户拍板"要有对照"，见 `api_ergonomics.md` §5） |

## 4. 已知非缺陷（暂缓，有需求再做）

| # | 项 | 出处 |
|---|---|---|
| 1 | GL stub 日志噪音、影子边缘硬（同上表 §1-3 / §2-10） | `shadows.md` §12 |
| 2 | `gpu_rg_*` 并行偶发（同上 §1-2） | — |
