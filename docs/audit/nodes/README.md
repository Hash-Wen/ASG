# nodes 审计工作区 —— nodes 域 ↔ VSG 逐文件对照（G2 域真迁移 · P-b 前置）
> ⚠️ **已归档（历史快照）**：一次性 VSG 迁移/审计产物，目的已达成，不再维护；仅供追溯，勿再引用。

本目录承载 **`nodes` 域真迁移**的审计资产。**流程、检查模板、图例、优先级、关闭机制一律沿用
`docs/audit/core/README.md`**（本项目审计规程样板）——本文档只记 nodes 域**特有的范围、基线与分类口径**。

## 0. 本目录文件

| 文件 | 职责 | 何时更新 |
|---|---|---|
| `README.md` | 范围 / 基线 / 分类口径（本文件） | 口径变更时 |
| `nodes_mapping.md` | **逐文件总清单**（26 个 VSG nodes 文件 ↔ asg 现状 + 族 + **A/B/C 分类草案** + 依据） | 每族确认后回填定稿；动 nodes 代码时同步 |
| `nodes_different.md` | 差异明细（逐族 + 全局发现，每条含处置） | **待建**（族审计产出时建，照 `core_different.md` 形态） |
| `nodes_todo_list.md` | 待办（P0/P1/P2）+ 关闭机制 | 族确认后回填 |
| `nodes_test.md` | 测试盘点（现有用例 + 各族差距） | **待建** |

## 1. 基线与本轮范围

- **VSG 基线**：**1.1.16**（本地基准 `F:\03_WORKSPACE\Clion\.github_codes\VulkanSceneGraph`）。
- **asg 基线**：**2026-09-15 工作区**（HEAD = `857f22c`；当日四条提交见 `CHANGELOG.md`）。
- **范围**：VSG `nodes` 域全部 h/cpp —— 文件清单取证自 `reference/vsg_migration/03_nodes_mapping.md`
  （**历史迁移档、冻结只读**，只作对照底稿，**不回填**）。
- **本轮性质**：**第一轮（草案）** —— 按 MD7/P-b 出"逐文件 A/B/C 分类草案 + 族划分"，
  **逐族与用户确认后才定稿**（同 `audit/core/README.md` §2 第 4 条"每族完成确认后再推进下一族"）。

## 2. 分类口径（P-b）

`roadmap_v5.md` B 节 **P-b** 要求逐文件定三类：

| 档 | 含义 | 处置 |
|---|---|---|
| **A** | **可直接搬**（VSG 形态原样可用，含改名/命名规范整改） | 逐族排期搬 |
| **B** | **须重写语义**（形态可参照，但语义撞 asg 既有架构 ⇒ 不能照搬） | 先出重写方案再动手 |
| **C** | **不进库**（撞红线 / 无消费者 / 属其它域职责） | 记录即关闭，**不排期** |

⚠️ **口径不一致（待你统一）**：`roadmap_v5.md` **A.4** 写"G2：**B 档不搬实现**（`StateGroup` /
`Compilable` / `InstrumentationNode` / `io/glsl` / `io/spirv` ……）"，而 **P-b** 定义 **B = 须重写语义、
C = 不进库** ⇒ **同一个字母在两处含义不同**（A.4 的"B"实际等于 P-b 的"C"）。本目录按 **P-b 的字母定义**
执行（A 搬 / B 重写 / C 不进库），冲突处**在依据列显式标注"A.4 称 B 档"**，避免下游误读。

## 3. 与其它文档的分工（避免双维护）

- **计划面** → `planning/capability_plan.md` §1.2「场景图（nodes）」7 项（本目录只给分类与现状，不复制计划）。
- **历史档** → `reference/vsg_migration/03_nodes_mapping.md`（冻结，不回填）。
- **后端侧**（顶点布局 / 实例化提交 / 剔除实现）→ `audit/backend/`、`troubleshooting/gl_backend.md`。
- **迁移约束**（许可合规 P-c / 拆仓时机）→ `roadmap_v5.md` A.2（真迁移会大改 `include/`+`src/`）、B 节 P-c。
