# VSG → asg 迁移档案（总述）
> ⚠️ **已归档（历史快照）**：一次性 VSG 迁移/审计产物，目的已达成，不再维护；仅供追溯，勿再引用。

> **状态（2026-09-10）：已冻结为「差异档案」。** 本目录只记录与 VSG 的**差异 / 裁剪决策**
> （命名整改、bug 修复、设计取舍），**不再维护逐模块的实现状态**——状态类内容随时间必然失真。
> 当前状态的权威来源：`CHANGELOG.md`（交付流水）+ `docs/planning/roadmap_v4.md`（现行规划）。

记录 asg 从 VulkanSceneGraph（VSG）迁移各模块的对照要点：命名整改、bug 修复、设计差异。

## 文档组织

本目录按 VSG 模块拆分迁移档案，一个模块一份文件：

- 本文件 `road_mappings.md`：**总述**，说明图例、约定，并给出各模块索引。
- `xxx_mapping.md`：单个模块的迁移档案，`xxx` 为 VSG 模块名（如 `core`/`io`/`maths`）。

## 图例

每份模块档案中，文件清单表格使用同一图例，每行 `h 文件 | cpp 文件 | 职责 | asg 状态`：

| 符号 | 含义 |
|:----:|------|
| ✅ | 已实现 |
| 🔶 | 部分实现 |
| ⬜ | 待实现 |
| ➖ | 不需要（迁移目标用其他方案替代）|

## 约定说明

- `cpp` 列为空表示该文件为 **header-only**（实现内联在 `.h` 中）。VSG 的 `maths` 模块为纯 header。
- asg 用 **Diligent Engine** 替代 Vulkan 原生，`vk/` 模块通常标注 ➖。
- 各档案定位为**已迁移模块的对照档案**，非完整清单：尚未开始的模块保留文件清单表格（状态列多为 ⬜），已完成的模块附带「对照说明」记录整改细节与 bug 修复。
- 迁移整体计划见 `docs/planning/archive/roadmap.md`；逐文件清单已删除的模块，后续按需从本地 VSG 源码（`F:\03_WORKSPACE\Clion\.github_codes\VulkanSceneGraph`）直接查阅。

## 模块索引

> **状态为归档快照（2026-09-10）**，非实时：本目录已冻结为**差异档案**，只记录与 VSG 的差异 /
> 裁剪决策，**不再逐模块维护当前实现状态**。当前状态权威见 `CHANGELOG.md` 与
> `docs/planning/roadmap_v4.md`。

| 模块 | 档案文件 | 职责 | 迁移状态（归档快照） |
|------|---------|------|:--------:|
| `core` | [01_core_mapping.md](01_core_mapping.md) | 基础设施：引用计数 / 访问者 / 内存分配器 | ✅ 已交付（含「完整 core」§9） |
| `maths` | [02_maths_mapping.md](02_maths_mapping.md) | 数学：向量 / 矩阵 / 四元数 / 变换 | ✅ 已交付 |
| `nodes` | [03_nodes_mapping.md](03_nodes_mapping.md) | 场景图：Node / Group / Geometry / MatrixTransform | ✅ 已交付（`AbsoluteTransform`/`CoordinateFrame` 未做） |
| `state` | [04_state_mapping.md](04_state_mapping.md) | 渲染状态：Image / Sampler / Material | ✅ 已交付（`material.h` 见 v3 E.3） |
| `app` | [06_app_mapping.md](06_app_mapping.md) | 应用 / 视图：Viewer / View / Camera / Window / Trackball | ✅ 已交付 |
| `io` | [08_io_mapping.md](08_io_mapping.md) | 读写 / 序列化：Input / Output / Logger / ascii+binary | ✅ 已交付 |
| `ui` | [13_ui_mapping.md](13_ui_mapping.md) | 事件：UIEvent / WindowEvent / PointerEvent / KeyEvent | ✅ 已交付 |
| `backend` | [16_backend_mapping.md](16_backend_mapping.md) | Diligent 渲染后端（对应 VSG `vk`；多后端 + 踩坑） | ✅ 已交付（deferred 并行录制见 CHANGELOG 里程碑 E） |

**未迁移 / 不迁移模块**（原 `07`/`09`/`10`/`11`/`12`/`14`/`15` 空壳档案只有 VSG 文件清单、
无 asg 状态，已删除，信息汇总于此）：

| 模块 | 处置 | 说明 |
|---|---|---|
| `lighting` | 🔶 部分 | `Light`/`AmbientLight`/`DirectionalLight` 已落地（`include/asg/state/light.h`，v3 E.4）；阴影 / 软阴影未做 |
| `commands` | ➖ 不迁移 | v3 D2 结案：不恢复 CommandGraph / Commands 体系（走 DG deferred context） |
| `threading` | ➖ 不迁移 | 并行录制走 DG deferred context（v3 E.1），不建 VSG 式 Barrier / OperationQueue |
| `utils` | ➖ 不建域 | `Builder::createBox` → `nodes/geometry_builder.h`；其余（Intersector / Profiler…）无消费者 |
| `vk` | ➖ 不迁移 | asg 用 Diligent Engine 替代 Vulkan 原生封装（见 `backend` 档案） |
| `raytracing` | ➖ 不迁移 | 无规划 |
| `text` | ⬜ 未迁移 | 未排期 |
| `animation` | ⬜ 未迁移 | 未排期（Trackball 惯性 / 视点动画随之） |

---

## 顶层头文件（vsg/ 根目录）

| h 文件 | cpp 文件 | 职责 | asg 状态 |
|--------|---------|------|:--------:|
| app.h | | app 模块聚合头 | |
| core.h | | core 模块聚合头 | |
| maths.h | | maths 模块聚合头 | |
| nodes.h | | nodes 模块聚合头 | |
| state.h | | state 模块聚合头 | |
| commands.h | | commands 模块聚合头 | |
| vsg.h | | 全部聚合头 | |
