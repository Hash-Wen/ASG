# ASG 路线图 v7：渲染能力 / 运行时基建 / 质量基建

> ✅ **状态：V7 已收官（2026-10-27）**。能力线（compute / GPU 剔除 / 分层 / 动画·蒙皮·morph / 阴影 /
> 色调映射 / glTF 往返 R1~R4 / profiler markers）与质量基建（ASAN / fuzzing / 静态分析）全部落地并配门禁。
> **4 项收尾项推后到 V8 / backlog**（不阻塞 V7 收官）：README quickstart（等 API 对照）、UBSAN/TSAN（等 clang）、
> glTF 往返 R5 顶点量化（可选）、托管 CI（`D99` 暂缓）。详见 §F 与 `docs/decisions/open_issues.md`。

> **立项**：2026-10-19（`v6` 条件收官后）。**性质**：下一里程碑 —— 把 ASG 从"能力线收口"推进到
> **"基建级"**：补齐**渲染能力**（compute / GPU-driven / 分层）、**核心能力缺口**（动画 / 蒙皮）、
> **质量基建**（sanitizers / fuzzing / 静态分析）。**上游依据**：`roadmap_v6.md` 收官结论 +
> `backlog.md` 2026-10-17 / 2026-10-19 条（compute / GPU 剔除 / 分层·多 bin / DG GL patch / 场景数据库）。
>
> **口径不变**：**机制给机制、不给策略**（无消费者不补）；**评估 → 拍板 → 动手**（碰 PSO / 契约 /
> 已实测成本的先出评估页）；**门禁 = 判据**（每项落地必须有可重复的判别，不接受"看起来在工作"）。
>
> ⚠️ **本文件是"候选清单 + 排序"，不是承诺**：各项状态 = ⬜ 候选，逐项评估/拍板后才排期。

---

## B. 清单

### B.1 渲染能力线

| # | 项 | 现状 | 前置 / 备注 |
|---|---|---|---|
| **V7.1** | **compute shader 支持**（库本体） | ✅ **评估页（`planning/compute.md`）** · ✅ **`S0` 探针（`C4`）**：四端可用，GL 的"同 PSO 不重放"也覆盖 UAV 换绑 · ✅ **`S1` 契约/加载（`C5`）**：`Stage::compute` + `load_compute_shader` · ✅ **`S2`（`C6`）**：`ComputePass`（`bind_uav` + `dispatch`）+ `RenderEngine::create_compute_pass` · ✅ **帧内插入 + 计数器（`C7`）**：`set_compute_passes` / `last_compute_dispatches()`；⏳ `dispatch_indirect` + 端到端 GPU 判据（并入 `V7.2`） | DG 四端原生（GL 4.3+ / D3D11 CS5.0 / D3D12 / VK）；**是 V7.2 的前置能力层**；不依赖 bindless |
| **V7.2** | **GPU 剔除 demo**（DG 直链，现代三端；库本体不做） | ✅ **已落地（2026-10-19，`C8`~`C19`）**：`RenderSettings::gpu_cull` 开关 · cull CS / args CS / SSBO 驱动 VS / `DrawIndexedIndirect` · 示例 `--gpu-cull` · 门禁 **`gpu_cull_diff`**（四端对拍）；✅ **GL 已采纳**（M3，2026-10-21；原「不重放 SRV/UAV 绑定」的结论已被推翻） | 依赖 V7.1；消费方 demo（仿 `instancing_probe`），不进库本体 |
| **V7.3** | **分层 / 多 bin + 透明排序合并** | ✅ **已收官（2026-10-22）**：`Group::set_render_bin`（子树继承）+ 排序键 `alpha → bin → value → 材质` + `ASG_DUMP_DRAW_ORDER` 探针 + `gpu_draw_order` / `gpu_bins_*` 门禁；**L4 分桶并行**与 **HUD/层间清深度** 经评估**明确不做**（`planning/layering.md` §10/§11） | `draw item` 打层标签 → collect 分桶 → 逐桶排序；**必须与透明排序（`audit/state` P1-2）合并设计** |
| **V7.4**（条件） | **DG GL per-draw patch** | 暂不处理（`backlog.md` 2026-10-17/19） | **先 `S0` 探针坐实根因** → 本地 `gl-fix.patch` → 视补丁量选 patch/thin fork/PR |

### B.2 核心能力缺口

| # | 项 | 现状 | 备注 |
|---|---|---|---|
| **V7.5** | **动画 / 蒙皮 / morph targets** | ✅ **全部收官（2026-10-22/23）**：解析（T/R/S × STEP/LINEAR/CUBICSPLINE）· 求值器 · **动画随模型进场景图**（AnimationGroup）· 写出+往返 · 播放控制（ONCE/REPEAT/往返）· 蒙皮（JOINTS_0/WEIGHTS_0、SkeletonData 挂节点、CPU LBS + 矩阵自由 SSBO、skinned PSO、绑定姿态恒等门）· **morph targets**（解析 → `apply_morph` CPU 展开 → `apply_morph_weights` 权重通道 → 权重变化时稳定指针+revision 重展开 → `gpu_morph_*` 门禁）。详见 `planning/animation.md` / `planning/morph.md` | 阴影（`D105`）/ 位通道的**前置**，已解锁并落地 |

### B.3 质量基建（低成本、高价值）

| # | 项 | 现状 | 备注 |
|---|---|---|---|
| **V7.6** | **Sanitizers（ASAN / UBSAN / TSAN）** | ✅ **ASAN 已落地（2026-10-19，`C1`）**：`-DASG_SANITIZE=address` + 实测两坑（注解不匹配 / 运行时 DLL）。**UBSAN**：接线已就绪（`CMakeLists.txt:74-77` 的 clang 分支），卡在**本机无 clang 工具链**（2026-10-27 实测）；估计半天~1 天、风险在 vcpkg 重编与预编译 DG 的 ABI 注解。**TSAN**：Windows + MSVC STL 组合下不可用，放弃，改用 stress 判据替代（详见 §F 第 7 条） |
| **V7.7** | **glTF reader fuzzing** | ✅ **已落地（2026-10-19，`C2`）**：`asg_verification/gltf_fuzz`（便携变异驱动，300 次迭代门禁；2000 次实测无崩溃） | libFuzzer harness；解析不可信文件 |
| **V7.8** | **静态分析 / profiler markers** | ✅ **静态分析已落地（2026-10-19，`C3`）**：`.clang-tidy` + `nodes` 域 0 warning；✅ **profiler markers 已落地（2026-10-27）**：`RenderSettings::gpu_markers` → 帧内 `InsertDebugLabel`（`asg/prep`/`asg/shadow`/`asg/sky`）+ 3 条门禁（⚠️ RenderDoc 抓帧级验证待做，本机未装） | clang-tidy（clang 旁路）+ Tracy/RenderDoc markers |
| **V7.9** | README quickstart + 截图 | 缺 | 低成本；换机/交接有用 |

### B.4 远期候选（**不占 V7 档期**）

- **场景数据库（OSGB 组织形式）**：`TileDatabase` + `PagedLOD` + `DatabasePager` + `StateGroup` 等价物 +
  分页 VFS + 格式选型 ⇒ **V8 候选**，评估页待出（见 `backlog.md` 2026-10-19 条）。

---

## C. 执行批次（建议）

| 批次 | 项 | 理由 |
|---|---|---|
| **批次 1（质量基建，快见效）** | V7.6 sanitizers → V7.7 fuzzing → V7.8 static/profiler | 成本低、价值高；不碰渲染主路径 |
| **批次 2（渲染能力）** | V7.1 compute → V7.2 GPU 剔除 demo | compute 是能力层前置 |
| **批次 3（渲染质量）** | V7.3 分层 / 多 bin | 与透明排序合并 |
| **批次 4（核心能力）** | V7.5 动画 / 蒙皮 / morph | 周级，最大；解锁阴影 |
| **条件触发** | V7.4 DG GL patch | `S0` 探针坐实根因后 |

---

## D. 完成定义

- 每项：**评估（如需要）→ 拍板 → 落地 → 判据全绿 → `CHANGELOG` + 回写本文件**。
- 门禁：现有 **116** 条（`gpu` 93 + 非 GPU 23）为基线；新增项各自补门禁（compute / fuzzing / sanitizer 各一条）。
- **零扰动**：不改变既有场景画面的项（compute / 质量基建）必须证明"整组门禁不变"；改渲染的项（分层、动画）走对拍。

---

## E. 交接说明

- **v6 → v7 的边界**：v6 剩余（阴影 / 位通道 / V6.10 / V6.14 等）全部"按需 / 暂缓 / 待触发"，不在 v7 强行拉入。
- **v7 不做的**：托管 CI（`D99` 暂缓）、拆仓发布（`D98` 暂缓）、ABI 兼容承诺（`AGENTS.md` §1.1 明确不保证）。

---

## F. 2026-10-27 回写：V7 **收口状态**（能力线全部落地；收尾项推后）

| # | 项 | 性质 | 规模 | 是否被阻塞 |
|---|---|---|---|---|
| **1** | ~~**morph targets**~~ | ✅ **已完成（2026-10-23 `V7.5 P2/P3`）**：解析 → CPU 展开（`apply_morph`）→ 权重通道驱动（`apply_morph_weights`）→ 权重变化时"稳定指针 + revision"重展开（`geometry_cache_modern.cpp`）→ 门禁 `gpu_morph_*`。⚠️ 本条长期滞留为"能力缺口"＝**文档漂移**，2026-10-27 回写 | — | — |
| **2** | ~~**阴影**（D105，v6 遗留）~~ | ✅ **已完成（2026-10-27）**：四端可用（VK/D3D11/D3D12 逐像素一致；GL 阈值档以"手写比较"绕开 DG 的 `SampleCmp` 路径）+ 6 条门禁（含 GL 跨端、元断言）+ `viewer --scene shadow` 交互场景。详见 `planning/shadows.md` §11/§12 | — | — |
| **3** | ~~**glTF 往返**~~ | ✅ **R1~R4 已完成（2026-10-27）**：蒙皮写出（R1）、matrix→TRS（R2）早已实现；warn 归零判据（R3）、材质扩展逐字段 + 实例化无损判据（R4）本次补齐。**仅剩 R5 顶点量化保真（可选）**——当前"解量化成 float"语义无损、只是文件更大 | — | — |
| **4** | ~~**色调映射**~~ | ✅ **已完成（2026-10-27，V7.10）**：`render/tonemap.h`（ACES / Reinhard，纯函数 + 6 例单测）→ `RenderSettings` 三参数 → 帧级 16B cbuffer → PS 尾部；关闭档**逐位零扰动**（`reinhard w=1` 与关闭逐位相同，实测 max=0）；8 条门禁。详见 `decisions/backlog.md` 2026-10-22 条 | — | — |
| **5** | ~~**V7.8 profiler markers**~~ | ✅ **已完成（2026-10-27）**：`RenderSettings::gpu_markers`（默认 false = 零开销）→ 帧内 `InsertDebugLabel`（`asg/prep`、`asg/shadow`、`asg/sky`）；判据 `gpu_markers_off/on/no_pixel_change`（开关**零像素影响** + 一次性日志证明路径真的执行）。⚠️ **RenderDoc 抓帧级验证待做**（本机未安装 RenderDoc，无法自动化） | — | — |
| **6** | **V7.9 README quickstart** | 交付面 | 半天 | ⏸ **等 API 对照基准**（用户拍板：API 易用性"要有对照"再动，见 `api_ergonomics.md` §5；`quickstart` 那层已落地，README 暂缓，避免写成"样板教学"） |
| **7** | **V7.6 UBSAN/TSAN** | 质量基建 | 半天~1 天（**主要是排构建环境**） | ⛔ **被工具链阻塞**（本机无 clang，实测 `clang-cl/clang/clang++` 全部未安装）。**接线已就绪**：`CMakeLists.txt:50-79` 的 `else()` 分支就是给 clang 的（`-DASG_SANITIZE=address,undefined` 直接可用），MSVC 下是**故意** `FATAL_ERROR` 挡住。**风险点**：①vcpkg 依赖（Catch2/rapidjson/stb）是否需用 clang 重编；②Diligent 是**预编译 MSVC 产物**，`annotate_vector/string` 这类 ABI 注解可能重演 ASAN 当年的 `LNK2038`（928 处）；③`/utf-8`、`/permissive-` 等 MSVC 专有开关要按编译器分支。**建议**：延后到"要改并发/数学代码前后"再上（那时收益最大），且**只编 `asg_tests`**（不编 examples/verification）把构建面压到最小；**TSAN 直接放弃**（clang TSAN 不兼容 MSVC STL），改用 `gpu_upload_stress_*` / `mt_stress` 的"跑 100 次不失败"作替代判据 |

**已明确不做 / 作废**：V7.4（DG GL patch，GL 统一后不需要）、V7.3 的 L4 与 HUD 清深度、AnimationManager 完整版（无消费者）、场景数据库（V8 候选）。

**结论**：V7 的"渲染能力线 + 质量基建"实质已完成。**能力线（morph / 阴影 / 往返 R1~R4 / 色调映射 / profiler markers）全部收口**；剩下的是：①README quickstart（等 API 对照）；②UBSAN/TSAN（等 clang 工具链）；③glTF 往返 R5 顶点量化（可选）；④零 CI（自托管 runner，见下）。

### 文档卫生（2026-10-27 收口，独立于 V7 里程碑）

- **文档漂移已治**：新增 `cmake/check_doc_code_refs.cmake`（`doc_code_refs` 硬门），悬空 `file:line` 引用 **293 → 0**；
- **文档状态真源**：`docs/INDEX.md`（102 份四档分类 + 核对状态 + 归档结果）；
- **遗留问题总表**：`docs/decisions/open_issues.md`（真 bug / 待做能力项 / 工程卫生 / 已知非缺陷）；
- **归档**：`docs/audit/**`、`vsg_migration/**` 原地软归档（`roadmap_v5/v6` 保留为决策溯源）。