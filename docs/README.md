# PLS 文档地图 / Documentation Map

> 本文件是 **docs 的单一入口**：目录按「性质」物理分类，文档按「生命期」标注。
> 维护规则（权威源分工 / 里程碑回写清单 / 证据留存）见 `AGENTS.md` §9。
> **文档增删或性质变化时，必须回来更新本表。**

---

## 1. 分类维度

**维度 A · 性质**（= 物理目录，决定内容形态与维护者）

| 目录 | 类别 | 回答的问题 | 更新模式 |
|---|---|---|---|
| `standards/` | ① 约束 | 必须遵守什么 | 低频，改动慎重 |
| `decisions/` | ② 决策 | 为什么这样定 | **只追加，落定即冻结** |
| `planning/` | ③ 规划状态 | 做到哪、下一步做什么 | 随里程碑滚动 |
| `reference/` | ④ 事实参考 | 当前事实是什么（登记表） | 有变动即更新 |
| `troubleshooting/` | ⑤ 排障 | 踩过什么坑 | 只追加，保留痕迹 |
| `verification/` | ⑥ 验证 | 凭什么说它对 / 快 | 随验收更新，须长期可查 |
| `audit/` | ⑦ 审计 | 与参照物的逐项对照事实 + 行动清单 | 审计产出 / 实施后回填 |

**维度 B · 生命期**：`现行`（不更新即视为 bug）/ `归档`（冻结只读）/ `参考`（低频查阅）

> 根目录文件**不参与分类**（位置固定：AI 工具与人类都默认从根目录进）。

---

## 2. 目录结构

```
docs/
├── README.md               # 本文件（文档地图）
├── standards/              # ① 约束
│   └── cpp_project_standard.md
├── decisions/              # ② 决策
│   ├── architecture.md     #   分层架构 + ADR-001~011
│   ├── backlog.md          #   未决决策 / 方向性想法
│   └── decisions.md        #   项目级决策总账（D1~D84 + 待定 P1~P7）
├── planning/               # ③ 规划状态
│   ├── roadmap_v5.md       #   当前规划：四库拆分（2026-09-12 立项，§3 待拍板）
│   ├── roadmap_v4.md       #   已收官（2026-09-12）
│   ├── t1_contract_abi.md  #   T1（pls_*() ABI）设计草案，待拍板
│   └── archive/
│       ├── roadmap.md      #   v1
│       ├── roadmap_v2.md   #   v2
│       └── roadmap_v3.md   #   v3
├── reference/              # ④ 事实参考
│   ├── env_variables.md
│   ├── shader_contract.md  #   外部 shader 接入契约（方案甲）
│   └── vsg_migration/      #   VSG→PLS 差异档案（冻结）
├── troubleshooting/        # ⑤ 排障
│   └── gl_backend.md
├── verification/           # ⑥ 验证
│   ├── README.md
│   └── dg_resource_arrays.md
└── audit/                  # ⑦ 审计（活的工作区，实施后回填）
    └── core/               #   core 域 ↔ VSG 逐项对照审计
```

### 根目录（项目级入口，位置固定）

| 文件 | 性质 | 生命期 | 说明 |
|---|---|---|---|
| `README.md` | 入口 | 现行 | 项目概览 + 快速开始 |
| `AGENTS.md` | 约束 | 现行 | **AI 协作唯一入口**：准则 / 分层 / 编码约定 / 工作约定 / 文档维护规则 |
| `CHANGELOG.md` | 状态 | 现行 | 按里程碑的变更流水（**每步 ≤30 行**，D84）：变更要点 + 验收一行结论 + 指向权威文档；**数据表写进 `verification/`** |
| `tests/README.md` | 验证 | 现行 | 单测组织 / 命名 / tag / 运行规范 |

---

## 3. 文档清单

### `standards/` ① 约束

| 文件 | 生命期 | 说明 |
|---|---|---|
| `cpp_project_standard.md` | 参考 | 通用 C++ 规范（低频查阅，非 PLS 专属；PLS 特有约定以 `AGENTS.md` §6 为准） |

### `decisions/` ② 决策

| 文件 | 生命期 | 说明 |
|---|---|---|
| `architecture.md` | 现行（追加） | 分层架构 + ADR-001~011 |
| `backlog.md` | 现行 | 方向性想法 + 归档移交项（未排期） |
| `decisions.md` | 现行（追加） | **项目级决策总账**（D1~D84 + 待定 P1~P7，附与权威文档的交叉索引）；编号独立于各里程碑内部的局部编号 |

### `planning/` ③ 规划状态

| 文件 | 生命期 | 说明 |
|---|---|---|
| `roadmap_v5.md` | **进行中（2026-09-12 立项）** | **四库拆分与开源发布**：`pls` 总集以 FetchContent 链接 `pls_scenegraph` + `pls_examples` + `pls_data_bridge`；§3 六项决策待拍板，**拍板前不动工** |
| `roadmap_v4.md` | **已收官**（2026-09-12） | GL 与现代化的分离（后端策略分叉）——里程碑 F 全部完成；下一里程碑 = 四库拆分（`decisions.md` **D80**，未排期） |
| `t1_contract_abi.md` | 现行（待拍板） | **T1 契约轨（`pls_*()` ABI）设计草案**：一份 HLSL 跑四端（含 GL）的唯一剩余路径；含 ABI 表面、GL 实现要点、校验规则、分阶段、决策表与前置验证项。落定后并入 `reference/shader_contract.md` |
| `archive/roadmap.md` | 归档 | v1：里程碑 A（最小可用 Viewer + 多后端） |
| `archive/roadmap_v2.md` | 归档 | v2：架构纠正 + 里程碑 B/C/D + 完整 core |
| `archive/roadmap_v3.md` | 归档 | v3：里程碑 E 渲染演进 + ST 场景变换 |

### `reference/` ④ 事实参考

| 文件 | 生命期 | 说明 |
|---|---|---|
| `env_variables.md` | 现行 | 运行期环境变量登记 |
| `shader_contract.md` | **现行** | **外部 shader 接入契约**（方案甲：PLS 约定名）：硬/软约束、顶点语义 `ATTRIB<N>`、四条接入轨（T0/T1/T2a/T2b）、入口点拆分、命名对照表。实现状态见 `CHANGELOG.md` |
| `vsg_migration/` | **归档（冻结）** | VSG→PLS 迁移**差异档案**：只记录差异 / 裁剪决策，**不维护当前实现状态**（状态权威在 `CHANGELOG.md`） |

### `troubleshooting/` ⑤ 排障

| 文件 | 生命期 | 说明 |
|---|---|---|
| `gl_backend.md` | 现行（追加） | GL/DG 后端能力边界与踩坑（**原 `debug_black_screen.md` 已并入本文件 §9**——该文件本身已不存在，勿当成失效链接） |

### `verification/` ⑥ 验证

| 文件 | 生命期 | 说明 |
|---|---|---|
| `README.md` | 现行 | 验证证据登记（性能基线 / 对拍基准的存放位置与结论） |
| `dg_resource_arrays.md` | 现行 | **DG 资源数组 / descriptor indexing 支持度实测**（四后端 × 5 量级 + 失败原因原文；对应 5 条 `gpu_dgarrays_*` 断言） |

### `audit/` ⑦ 审计

| 文件 | 生命期 | 说明 |
|---|---|---|
| `core/` | 现行 | core 域 ↔ VSG 逐项对照审计工作区：规程（`README.md`）/ 26 文件映射总清单（`core_mapping.md`）/ 差异明细含全局发现 G-1（`core_different.md`）/ P0-P2 待办（`core_todo_list.md`）/ 测试盘点（`core_test.md`）。**以本目录为准**；`reference/vsg_migration/01_core_mapping.md` 为历史迁移档（不回填） |

---

## 4. 归档时间线

| 版本 | 范围 | 归档日期 |
|---|---|---|
| `roadmap.md` | 里程碑 A（最小可用 Viewer + 多后端渲染） | 2026-08-30 |
| `roadmap_v2.md` | 架构纠正 + 里程碑 B/C/D + 完整 core | 2026-09-07 |
| `roadmap_v3.md` | 里程碑 E（多线程录制 / HLSL 外置 / 材质 / 光照）+ ST 场景变换 | 2026-09-10 |
| `roadmap_v4.md` | GL 与现代化的分离（后端策略分叉）——里程碑 F 全部完成，**已收官** | 2026-09-12 |

---

## 5. 维护约定（摘要，权威见 `AGENTS.md` §9）

- **同一信息只在一处维护**，其他位置用引用；
- **里程碑结束必须回写**：当前 roadmap 状态列 + `CHANGELOG.md` + `reference/env_variables.md` +
  `troubleshooting/gl_backend.md`；
- **证据不引用 `.ai_scratch/`**（临时、不入库、随时可清）：需长期留存的数据写进正文或 `verification/`；
- 文档增删或性质变化 → 回来更新本表。
