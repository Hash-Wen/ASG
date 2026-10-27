# 文档索引（单一状态真源）

> 本文件是"**这份文档现在还有没有用、要不要核对**"的唯一真源，避免 102 份文档各自标状态、
> 再次漂移。**任何文档的"过时/归档/删除"决定都记在这里**，不要只在文档内改。
>
> 最后核对：2026-10-27。核对方：代码引用零悬空检查（`doc_code_refs`）+ 人工抽查。

## 状态定义

| 状态 | 含义 | 处置 |
|---|---|---|
| `现行` | 描述的内容与代码一致，排期/查资料可引用 | 保持 |
| `待核对` | 结论可能仍对，但引用已漂移、或很久没核 | 按触发条件重核 |
| `归档候选` | 一次性产物 / 历史里程碑，不再被现行引用 | 移 `docs/archive/` |
| `历史` | 已归档，仅存档 | 不扫描（豁免） |

## 按目录的分布与状态（2026-10-27 快照）

| 目录 | 份数 | 行数 | 状态 | 处置 |
|---|---|---|---|---|
| `docs/planning` | 30 | 7,183 | 混合（见下表） | 活跃主战场，逐份核对 |
| `docs/decisions` | 3 | 2,281 | `backlog.md` 待核对 / 其余现行 | backlog 逐条标状态 |
| `docs/reference` | 13 | 2,131 | `shader_contract` 待核对 / vsg_migration 归档候选 | 见下 |
| `docs/audit` | 12 | 831 | **归档候选**（一次性审计产物，09-25 后再没动） | 移 archive |
| `docs/verification` | 10 | 1,374 | 现行（各配一个 probe） | 抽查 |
| `docs/standards` | 1 | 1,992 | 现行（规范，与代码无耦合） | 保持 |
| `docs/troubleshooting` | 1 | 903 | 现行（排障记录，历史性） | 抽查引用 |
| `docs/planning/archive` | 3 | 628 | 历史 | 已豁免 |
| 各包子目录 README（31 份） | 31 | ~1,300 | 现行（短、贴代码） | 随代码改 |

## 重点文档核对状态（Tier A/B）

| 文档 | 状态 | 最后核对 | 触发更新条件 |
|---|---|---|---|
| `reference/shader_contract.md` | ⚠️ 待核对（对外 ABI 契约，18 处失效引用） | 待 P1 | 任何 shader 变量/布局改动 |
| `decisions/backlog.md` | ⚠️ 待核对（11 处失效引用 + 已修条目未标） | 待 P1 | 每收口一个能力项 |
| `planning/capability_plan.md` | ⚠️ 待核对（能力矩阵已变） | 待 P1 | 每收口一个能力项 |
| `planning/shadows.md` | 🟡 已部分回写（§11/§12），§2/§5 行号待换 | 待 P1 | 阴影改动 |
| `planning/gltf_roundtrip.md` | 🟡 已回写 R1~R4，§2 表行号待换 | 待 P1 | 往返改动 |
| `planning/morph.md` | ⚠️ 过时（写"评估/待拍板"，实际已落地） | 待 P1 | — |
| `planning/roadmap_v7.md` | ✅ 现行（本轮多轮回写） | 2026-10-27 | 每个里程碑 |
| `planning/api_ergonomics.md` | ✅ 现行 | 2026-10-27 | API 改动 |
| `planning/roadmap_v5.md` / `v6.md` | 归档候选（里程碑已收口） | — | — |
| `planning/roadmap_v4.md` | 历史（已豁免） | — | — |

## 归档候选清单（P2 处理）

- `docs/audit/**`（12 份：core/nodes/state 的 mapping + todo_list + README）
- `docs/reference/vsg_migration/**`（12 份：迁移期映射表）
- `docs/planning/roadmap_v5.md`（已收口）、`roadmap_v6.md`（已收口）

## 遗留问题总表

见 `docs/decisions/open_issues.md`（P_i 生成，含 TODO/FIXME/已知 bug/暂缓项）。
