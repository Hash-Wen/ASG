# state 域待办清单（材料 / PBR 切片）

**基线**：asg 2026-09-15 工作区（未提交），HEAD = `8098780`。
**优先级口径**（同 `audit/core/README.md` §6）：P0 正确性/缺项/隐患 → P1 一致性/规范 → P2 优化/现代化。
**状态**：⬜ 未排期（本轮只登记，未动手）｜关闭机制见文末。

## P1

### P1-1 alpha MASK（`alphaCutoff` + `clip`）—— **最便宜的一刀，且不新增 PSO 维度**
- 依据：`state_gaps.md` **G-1**（材质 opacity 值已在、只被渲染层丢；`alphaMode`/`alphaCutoff` 0 命中）。
- 动作：① 数据桥补读 glTF `alphaMode` / `alphaCutoff`；② 材质加字段；③ cutoff **折入顶点**（cutoff=0 ⇒
  `clip(a-0)` 恒不触发 ⇒ 无行为变化）；④ PS 加一行 `clip`。
- 为什么单列（而不是并进 P1-2）：**不需要** blend state、**不需要**透明排序、**不新增 PSO 维度** ⇒
  可独立验收（资产：树叶/栅栏/发片类 `alphaMode: MASK`）。
- ⚠️ 流程前置：新增材质输入进 `pls_abi.hlsli` 触碰 **T1 冻结契约面** ⇒ 先定 T1-P4 / T2 轨（`state_gaps.md` G-2 末段同）。

### P1-2 半透明（alpha BLEND：BlendDesc + 透明队列 + 排序）
- 依据：`state_gaps.md` **G-1**；既有条目 `backlog.md` 2026-09-12 **P1 第 4 项**（本页不重复条目）。
- 成本要点（动手前评估）：PSO 加 **BlendDesc 维度**（第 4 个 PSO 维度）+ 收集期透明队列 + 从远到近排序
  —— **两条路径都要改**；与 `double_sided` 的交互须一并定（透明双面常见）。
- 互锁：文本/UI"**依赖半透明，顺序上不可前置**"（`capability_plan.md:162`）。

### P1-3 法线贴图链路（含切线/TBN）→ ✅ **已完成（2026-10-12，v6 批次 3 步 2 = `CHANGELOG` C62）**
- 依据：`state_gaps.md` **G-2**；计划项 `capability_plan.md:83`；触发口径 `backlog.md:114`。
- **已取 `B`（屏幕空间导数兜底 TBN，三段）** —— 前置探针（`verification/ddx_convention.md`：**GL 的 `ddy` 整体取反**）
  与评估页（`planning/normal_ao.md` §3 `N1` ①）已定；`female02` 硬边**人眼目视**为唯一未做项（`normal_ao.md` §7-1）。
- **未取 `A`**（不读 `TANGENT`、不加切线顶点属性）—— 无升级信号（ToyCar 2 张法线图四端一致）。
- ⚠️ ABI 冻结面同 P1-1：**实测未碰**（内置 PS 不 include ABI 头）。

## P2

### P2-1 AO / occlusion 贴图 → ✅ **已完成（2026-10-12，v6 批次 3 步 1 = `CHANGELOG` C60）**
- 依据：`state_gaps.md` **G-3**。最独立最便宜（一张贴图 + PS 乘一项），视觉收益最小 ⇒ 排在最后（已按此排）。
- ⚠️ "AO 通道是否与 MR 共用一张图"：按 glTF 语义**独立贴图**（`occlusionTexture` 自持 `index`），未与 MR 合并。

### P2-2 clearcoat / ior / specular / ~~emissive 强度~~
- 依据：`state_gaps.md` **G-4**。处置 = `待定-评估`，触发条件 = **出现真实资产需求**（同 `backlog.md:114` 口径）。
- ✅ **emissive 强度已落地**（2026-10-10，v6 批次 2 / `CHANGELOG` C52）——依据由"待定-评估"改为
  **2.1 合规必需**（`target_format_mapping.md` §11.10）⇒ 不等真实资产，先补。**clearcoat / ior / specular 仍待定**。
- ⚠️ **遗留验证债**：assimp 是否真把 glTF 的 `emissiveStrength` 映射到 `AI_MATKEY_EMISSIVE_INTENSITY`
  **未实测**（仓内无带该扩展的资产可验）⇒ 桥当前"取到才覆盖"、取不到按 1.0（正确且无副作用）。
  **触发**：出现带该扩展的真实资产时补一条桥侧往返断言。

## 关闭机制（同 `audit/core/README.md` §5）

- 每项实施后回填：`[✅ <date> 已实施]` 或 `[❌ 评估后保留]`（附一句结论），**不改动优先级标题**。
- 关闭依据：`state_gaps.md` 对应条目的"处置"更新为已解决，且 `state_mapping.md` 对应行状态同步。
- **本清单不复制 `backlog.md` 的条目正文**：两边是"审计视角（能力缺口）"与"排期视角（未排期想法）"的分工，
  交叉引用即可，避免双维护。
