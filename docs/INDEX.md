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
| `docs/planning` | 33 | ~7,620 | 混合（见下表） | 活跃主战场，逐份核对 |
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
| `reference/shader_contract.md` | ✅ 已修（P1a：引用改为现文件名） | 2026-10-27 | 任何 shader 变量/布局改动 |
| `decisions/backlog.md` | ✅ 已修（P1a：失效引用清零） | 2026-10-27 | 每收口一个能力项 |
| `planning/capability_plan.md` | 🟡 待核对（能力矩阵已变，未逐项重核） | 待 P2 | 每收口一个能力项 |
| `planning/shadows.md` | ✅ 已修（P1a：§3 历史口径 + 引用更新） | 2026-10-27 | 阴影改动 |
| `planning/gltf_roundtrip.md` | ✅ 已修（P1a：§2 表改为现文件名） | 2026-10-27 | 往返改动 |
| `planning/morph.md` | ✅ 已修（P1a：状态改"已实现"+历史快照标注） | 2026-10-27 | — |
| `planning/roadmap_v7.md` | ✅ 现行（V7 已收官 2026-10-27） | 2026-10-27 | 每个里程碑 |
| `planning/roadmap_v8.md` | ✅ 现行（候选清单草案，未排期） | 2026-10-27 | node 域 / glTF 2.1 方向确定时 |
| `planning/api_ergonomics.md` | ✅ 现行 | 2026-10-27 | API 改动 |
| `planning/shapes.md` | ⚠️ 已过时（`Shape : Geometry` 被推翻，保留历史；§3 字段表仍有效） | 2026-11-01 | 见 `mesh_design.md` |
| `planning/mesh_design.md` | ✅ 现行（Shape 拆 Asset + Mesh 层 + 材质选项 A，已实现 **D110**） | 2026-11-01 | Shape/Mesh/Geometry 语义变化时 |
| `planning/node_alignment.md` | ✅ 现行（B.2 评估页：Switch/LOD/变换族结论 + 触发条件） | 2026-10-28 | node 域对齐方向变化时 |
| `planning/top_level_ux.md` | ✅ 现行（B.5 审核页：U-1/U-2/U-3 现状 + 差距 + 建议） | 2026-10-28 | 顶层 API / 示例角色变化时 |
| `planning/paged_lod.md` | ✅ 现行（B.3 实现设计：LOD/PagedLOD/DatabasePager，机制层已落地 v8 C2） | 2026-10-29 | OSGB 对接 / 分页机制变化时 |
| `planning/roadmap_v5.md` / `v6.md` | ✅ 历史（已收官，**保留**：被 ~30 处决策溯源引用） | — | — |
| `planning/roadmap_v4.md` | 历史（已豁免） | — | — |

## 归档结果（P2，原地软归档）

> 结论：**不移动文件** —— `roadmap_v5/v6` 被 ~30 处作为"决策出处"引用（`D98`/`D100`/`MD9`/`V5.x`），
> 移动会断可追溯性；`audit/**`、`vsg_migration/**` 被 backlog/decisions 等 ~10 处引用，移动也会断链。
> 故采用**原地软归档**：文件留在原位、头部加"已归档"标记、从两个检查脚本豁免（历史快照的失效引用属预期）。

| 目录 | 处置 | 状态 |
|---|---|---|
| `docs/audit/**`（12 份） | 头部加"已归档"标记 + 检查豁免 | ✅ 已软归档 |
| `docs/reference/vsg_migration/**`（12 份） | 同上 | ✅ 已软归档 |
| `docs/planning/roadmap_v5.md` / `v6.md` | **不归档**（决策溯源），保留原状 | ✅ 保留 |
| `docs/planning/roadmap_v4.md` | 维持已豁免 | ✅ |

## 遗留问题总表

见 `docs/decisions/open_issues.md`（✅ 已建立，2026-10-27）：真 bug / 待做能力项 / 工程卫生 / 已知非缺陷四类索引。
