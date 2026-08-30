# VSG → PLS 迁移档案（总述）

记录 PLS 从 VulkanSceneGraph（VSG）迁移各模块的对照要点：命名整改、bug 修复、设计差异。

## 文档组织

本目录按 VSG 模块拆分迁移档案，一个模块一份文件：

- 本文件 `road_mappings.md`：**总述**，说明图例、约定，并给出各模块索引。
- `xxx_mapping.md`：单个模块的迁移档案，`xxx` 为 VSG 模块名（如 `core`/`io`/`maths`）。

## 图例

每份模块档案中，文件清单表格使用同一图例，每行 `h 文件 | cpp 文件 | 职责 | PLS 状态`：

| 符号 | 含义 |
|:----:|------|
| ✅ | 已实现 |
| 🔶 | 部分实现 |
| ⬜ | 待实现 |
| ➖ | 不需要（迁移目标用其他方案替代）|

## 约定说明

- `cpp` 列为空表示该文件为 **header-only**（实现内联在 `.h` 中）。VSG 的 `maths` 模块为纯 header。
- PLS 用 **Diligent Engine** 替代 Vulkan 原生，`vk/` 模块通常标注 ➖。
- 各档案定位为**已迁移模块的对照档案**，非完整清单：尚未开始的模块保留文件清单表格（状态列多为 ⬜），已完成的模块附带「对照说明」记录整改细节与 bug 修复。
- 迁移整体计划见 `docs/roadmap.md`；逐文件清单已删除的模块，后续按需从本地 VSG 源码（`F:\03_WORKSPACE\Clion\.github_codes\VulkanSceneGraph`）直接查阅。

## 模块索引

| 模块 | 档案文件 | 职责 | 迁移状态 |
|------|---------|------|:--------:|
| `core` | [01_core_mapping.md](01_core_mapping.md) | 基础设施：引用计数 / 访问者 / 内存分配器 | 🔶 |
| `maths` | [02_maths_mapping.md](02_maths_mapping.md) | 数学：向量 / 矩阵 / 四元数 / 变换 | 🔶 |
| `nodes` | [03_nodes_mapping.md](03_nodes_mapping.md) | 场景图节点：Node / Group / Geometry | ⬜ |
| `state` | [04_state_mapping.md](04_state_mapping.md) | 渲染状态：Buffer / Image / Pipeline | ⬜ |
| `commands` | [05_commands_mapping.md](05_commands_mapping.md) | 渲染命令：Draw / Dispatch / Clear | ⬜ |
| `app` | [06_app_mapping.md](06_app_mapping.md) | 应用 / 视图 / 渲染图：Viewer / Camera / Window | ⬜ |
| `animation` | [07_animation_mapping.md](07_animation_mapping.md) | 动画：Animation / Joint / Sampler | ⬜ |
| `io` | [08_io_mapping.md](08_io_mapping.md) | 读写 / 序列化：Input / Output / Logger | ⬜ |
| `lighting` | [09_lighting_mapping.md](09_lighting_mapping.md) | 光照：Light / Shadow | ⬜ |
| `raytracing` | [10_raytracing_mapping.md](10_raytracing_mapping.md) | 光线追踪：加速结构 / 光追管线 | ⬜ |
| `text` | [11_text_mapping.md](11_text_mapping.md) | 文本渲染：Font / Text / TextLayout | ⬜ |
| `threading` | [12_threading_mapping.md](12_threading_mapping.md) | 线程：Barrier / OperationQueue | ⬜ |
| `ui` | [13_ui_mapping.md](13_ui_mapping.md) | 事件 / UI：UIEvent / Keyboard | ⬜ |
| `utils` | [14_utils_mapping.md](14_utils_mapping.md) | 工具：Builder / Intersector | ⬜ |
| `vk` | [15_vk_mapping.md](15_vk_mapping.md) | Vulkan 封装（PLS 用 Diligent 替代，见 [16_backend_mapping.md](16_backend_mapping.md)）| ➖ |
| `backend` | [16_backend_mapping.md](16_backend_mapping.md) | Diligent 渲染后端（对应 VSG `vk`，含多后端踩坑记录）| 🔶 |

---

## 顶层头文件（vsg/ 根目录）

| h 文件 | cpp 文件 | 职责 | PLS 状态 |
|--------|---------|------|:--------:|
| app.h | | app 模块聚合头 | |
| core.h | | core 模块聚合头 | |
| maths.h | | maths 模块聚合头 | |
| nodes.h | | nodes 模块聚合头 | |
| state.h | | state 模块聚合头 | |
| commands.h | | commands 模块聚合头 | |
| vsg.h | | 全部聚合头 | |
