# state 域缺口明细（材质 / PBR 切片）

**基线**：asg 2026-09-15 工作区（未提交），HEAD = `8098780`。图例与处置口径同 `audit/core/README.md`。
**处置字段**：`保留-设计如此` / `保留-asg 优化` / `应补` / `待定-评估`。本页每条**必填其一**。

## 范围与结论速览

用户提问（2026-09-15）：「PBR 支持是不是还不完善？比如透明？凹凸纹理什么的？」
**结论：是，不完善** —— 但**缺的性质分两类**（详见各条「性质」行）：
① **整链缺**（材质→桥→顶点/属性→PS 四段全无）：~~法线贴图~~ ✅ **C62**、~~AO~~ ✅ **C60**、clearcoat、ior/specular；
② ~~值有、渲染层丢：材质 opacity（桥已乘进 `base_color_factor.a`，PS 只取 `.rgb`、alpha 恒 1.0）~~
   ⇒ **已接上**（2026-10-10 C51）：BLEND 档 PS 输出 `albedo.a × 系数.a`，配 PSO 混合。
③ ~~切线 `TANGENT` 整链缺~~ ⇒ **决定不做**（取屏幕导数 `B` 路线推 TBN，见 G-2 / `normal_ao.md` §3 `N1` ①）。
**且这些都不是"不做"**：`planning/capability_plan.md` §1.3 把 PBR 材质（含 **normal / occlusion 贴图**）与
**半透明**列为**一期计划项**；§4「边界 14 条」里**一条都没涉及它们** ⇒ 属"该做、只是没做"。

## G-1 半透明 / alpha（缺：alphaMode + alphaCutoff + 混合 + 排序）→ ✅ **已补齐（2026-10-09 C50 + 2026-10-10 C51）**

- **现状**：~~四项（材质字段、cutoff、blend、排序）全无~~ ⇒ **四项均已落地**，见 `state_mapping.md` §2（四项各行已标 ✅ + 判据用例）。
  - 落地内容：材质 `alpha_mode` / `alpha_cutoff` 字段 + 桥读 + glTF 往返；MASK 档 PS `clip` / GL `discard`
    （`cutoff=0` 零扰动）；BLEND 档 PS 输出真 alpha + PSO `BlendDesc` 维度（开混合 + **关深度写**）
    + 透明队列**远→近**排序（`record_traversal.cpp::sort_transparent_to_back`，共享编排层）。
  - ⚠️ 排序键最终是**库内自算相机距离**（原设想"由消费方提供"未采纳，见 `planning/alpha_blending.md` §5 `A2`）。
- **性质**：**值有、渲染层丢**（不是"完全没数据"）⇒ 起点比看上去近。
- **消费者影响**：① 透明资产（玻璃/水/发片/叶）**画成不透明**，可能整块挡住后面 ⇒ **画错**，不只是"不好看"；
  ② 文本/UI 明确"**依赖半透明，顺序上不可前置**"（`capability_plan.md:162`）⇒ 它挡着 UI 那条线。
- **处置**：✅ **已补**（2026-10-09 C50 MASK / 2026-10-10 C51 BLEND；条目见 `backlog.md` P1 第 4 项）。
  **剩余边界**：双面透明两次绘制（未做，登记在 `planning/alpha_blending.md` §7）。
- **附加判断（成本分岔，供动手前评估）**：
  - **alpha MASK（`clip`）成本最低且不新增 PSO 维度** —— 把 `alphaCutoff` 折入顶点（cutoff=0 时
    `clip(a-0)` 恒不触发 ⇒ 天然退化为 no-op），与既有"折入"惯例一致（同 `material_util.h` 的
    `double_sided` / `address_mode`）；数据桥补读 `alphaMode` / `alphaCutoff` 两键即可。
  - **alpha BLEND 成本高**：PSO 需加 **BlendDesc 维度**（= 继"剔除 × 阵列寻址"之后的**第 4 个**
    PSO 维度，见 `troubleshooting/gl_backend.md` §8.16 的变体机制）+ 收集期**透明队列 + 从远到近排序**
    （**两条路径都要改**，不只 GL）。

## G-2 法线贴图 / 切线（整链缺）→ ✅ **已补齐（2026-10-12 C62；切线按需不做）**

- ~~**现状**：材质无字段、桥不读 `aiTextureType_NORMALS`、顶点布局无 tangent/bitangent、PS 不采样不改法线；
  资产侧的 `ToyCar_normal.png` 被静默丢弃（`state_mapping.md` §4）。~~
  ⇒ **已补齐**：`Material::normal_image` / `normal_scale` + 原生 glTF 读器（`gltf_read.cpp` 读 `normalTexture` + `scale`）
  + GL 第 5 条 array + `ATTRIB12` 折入 / 现代端独立 SRB + 槽 `g_surface.y` + `asg_tbn.hlsli` 的 `B` 路线 TBN；
  ToyCar 的 **2 张**法线图四端一致（见 `state_mapping.md` §1 / §4）。
- **性质**：**整链缺** ⇒ 已按"四段"补齐；**TBN 取 `B`（屏幕导数）** ⇒ **不读 `TANGENT`、零顶点带宽**（`planning/normal_ao.md` §3 `N1` ①）。
- **流程前置（已按此走完）**：不碰 T1 冻结契约 —— 实测**内置 PS 不 include ABI 头** ⇒ 新输入只喂内置材质
  （`N4` ① / `D82`），`asg_abi.hlsli` **一行未改**。
- **附加判断（成本分岔，已实算）**：`B` 路线把成本压到"三段 + GL 一条合并 `float2` 属性（+8 B/顶点）"；
  ⚠️ 已知会在大 UV 拉伸 / 硬边处出瑕疵 —— `female02`（头发 UV 110）的**人眼目视**仍是未做的复核项（`normal_ao.md` §7-1、`backlog`）。

## G-3 AO / occlusion（整链缺）→ ✅ **已补齐（2026-10-12 C60）**

- ~~**现状**：桥不读 `aiTextureType_OCCLUSION`、材质无字段、PS 无遮蔽乘法（IBL 项直接相加）。~~
  ⇒ **已补齐**：`Material::occlusion_image` / `occlusion_strength` + glTF 读 `occlusionTexture`（`strength` 域校验）
  + GL 第 4 条 array + `ATTRIB11` / 现代端 SRB + 槽 + PS **只乘环境 / 间接光项** `lerp(1, tex.r, strength)`。
- **性质**：整链缺；**最独立、最便宜**（一张贴图 + PS 乘一项），但**视觉收益最小** —— 落地后仍成立。
- **判据**：`gpu_ao_diff`（A/B **必须不同**）+ `gpu_ao_asset`（FlightHelmet 真资产四端一致）+ `gltf_external_validate_occlusion`。

## G-4 其它登记（本轮只记，不排期）

| 项 | 现状 | 处置 |
|---|---|---|
| clearcoat（`KHR_materials_clearcoat`） | 全仓 0 命中；资产 ToyCar 带 `ToyCar_clearcoat.png` 被丢弃 | `待定-评估`（评估触发条件：出现**真实资产需求**，同 `backlog.md:114` 口径） |
| ior / specular（F0） | F0 硬编码 0.04 | `待定-评估`（同上） |
| emissive 强度（`KHR_materials_emissive_strength`） | 仅 RGB | `待定-评估` |
| 材质参数带宽（GL 折入 +16B/顶点/标量） | 约束已实测 | `保留-设计如此`（`uniform_cost.md` 为口径；新增字段前须**先算后做**） |

## 与既有文档的关系（不双维护）

- 计划面 → `planning/capability_plan.md` §1.3（本页只给"现状 + 证据 + 处置"）。
- 待办面 → `decisions/backlog.md`（P1 半透明已有条目；本页 G-1 只记关系，不复制条目）。
- 后端边界 → `troubleshooting/gl_backend.md`（§8.10 剔除、§8.16 采样器寻址模式与 PSO/SRB 变体代价）。
