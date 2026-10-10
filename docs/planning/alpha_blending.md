# 半透明（alpha）落地方案评估 —— MASK / BLEND 两档 / Alpha Blending Assessment

> **归属**：`roadmap_v6.md` **§C.1 批次 1**（`V6.1` 半透明）｜**日期**：2026-10-10 ｜ **状态**：**✅ MASK + BLEND 全已落地（`CHANGELOG.md` C50+C51）**
>
> **依据**：① `audit/state/state_gaps.md` **G-1**（四件缺：材质字段 / cutoff / blend / 排序）；② `decisions/backlog.md`
> **2026-09-12 P1-4**（"齐备需四件…**排序键由消费方定**…是文本的前置"）；③ `planning/target_format_mapping.md` **§3.7**
> （glTF 落点 = `alphaMode` + `alphaCutoff`；"排序 —"）；④ `capability_plan.md`（半透明 = **文本 / UI 的前置**，顺序上不可后置）。
>
> **本页从评估页转为实现证据页**：MASK + BLEND 均已实现；§5/§6 记录已执行的拍板与判定锚点，§7 记已知边界。
> **证据一律给 `文件:行`**，本页不复制 `audit/` 的现状论证（单向派生）。

---

## 0. 结论速览

1. **MASK 档便宜**（`alphaMode = MASK` + `alphaCutoff`）：**不新增 PSO 维度**；GL 端折入一个 float ⇒ **+4 B/顶点**（余量充足）；
   现代端走 per-draw 槽 ⇒ **零顶点成本**。⇒ **建议先做**（也正好是"文本"的最小前置）。
2. **BLEND 档贵**，三处硬骨头：① PS **输出真 alpha**（4 份 PS）；② **PSO `BlendDesc` 维度**（现代 ×2 / GL ×2）；
   ③ **两条路径的每帧透明队列 + 从远到近排序**，而**排序键需要新增消费方接口**（现无字段可挂）。
3. 两档**都不触碰 T1 冻结契约** —— **除非**要让 **T1 自定义 shader 也能写 alpha**（那会碰 `asg_abi.hlsli`），
   故 `A4` 单独列出。

---

## 1. 现状（证据）

| 面 | 现状 | 证据 |
|---|---|---|
| **材质数据** | `base_color_factor` 是 **vec4、alpha 完整保留**（读/写/`compare` 都覆盖 4 分量）⇒ **值已在** | `state/material.h:34`；`src/state/material.cpp:117`（读 `.a`）`:140`（写 `.a`）`:169`（compare 全 4 分量） |
| | **无** `alpha_mode` / `alpha_cutoff` 字段 | `state/material.h` 全文无；全仓 `alphaMode` / `alphaCutoff` **0 命中** |
| **着色器** | 现代端 PS **丢弃 alpha**（只取 `.rgb`，输出恒 `1.0`） | `resources/shaders/record.hlsl:61`（`g_base_color.rgb`）`:121` `:210`（恒 1.0） |
| | GL 端同（CPU 只折入 `factor_rgb`） | `resources/shaders/record_ps_gl.hlsl:139`；`src/backend/geometry_cache.cpp:113-114` |
| | **`clip()` 全仓 0 使用**；`discard` 仅两处（背剔除变体） | `asg_ps_gl_cull.hlsl:26`、`record_ps_gl_cull.hlsl:69` |
| **T1 契约面** | `asg_abi.hlsli` 的 `AsgFragmentIn` **无 alpha 成员**；`asg_pbr` 返回 `float3` | `resources/shaders/asg_abi.hlsli:19-34` `:120-198` |
| **PSO** | 变体维度：现代 = **剔除 ×2**；GL = **剔除 ×2 × 阵列寻址 ×3 = 6** | `modern_pipeline.h:197`；`scene_pipeline.h:150` + `:48`（`k_pso_address_variants=3`） |
| | 变体 key：现代 `(shader, double_sided)`；GL `(shader, double_sided, address)` | `modern_pipeline.h:202`；`scene_pipeline.h:160-162` |
| | **`BlendState` 完全未设置**（走 DG 默认 = 不混合）⇒ `BlendDesc` 维度是**新增** | 全仓 `BlendDesc` / `BlendEnable` **0 命中**；创建点 `modern_pipeline.cpp:266-291`、`scene_pipeline.cpp:303-332` |
| | `DepthStencilState`：深度测试 + 写入 **均开**，`Func = GREATER`（反深度） | `modern_pipeline.cpp:285-287`；`scene_pipeline.cpp:285-287` |
| **绘制顺序** | 绘制项 = `{Geometry*, mat4 world}`，**按树序收集、无任何排序**；backend 内唯一 `std::sort` 是贴图层序 | `src/backend/scene_collect.h:76-80` `:123-127`；`record_traversal.cpp:155-157`；`texture_array.cpp:218-222` |
| **GL 折入** | per-draw 量折进顶点（GL 无 per-draw 重放）：主色 / slice / emissive / params / MR / MR slice；**每值 +4 B/顶点**（float4 = +16 B） | `src/backend/geometry_cache.cpp:183-250`；`src/backend/vertex_layout.h:18-38`（stride **92**） |
| | attribute 占用 **`ATTRIB0..9`（10 个）**；上限 16 ⇒ **余量 6** | `scene_pipeline.cpp:215-226`；`record_vs_gl.hlsl:22-34`；`InputLayout.h:40`（`DILIGENT_MAX_LAYOUT_ELEMENTS = 16`） |
| **glTF** | 写 `baseColorFactor` **含第 4 分量**，但**不写** `alphaMode` / `alphaCutoff`；读侧也**不读** | `src/io/gltf.cpp:705-710`（push 4 分量）；`gltf_read.cpp` 全文无 `alphaMode` |
| **文档** | `target_format_mapping.md` §3.7 记 `alphaMode`/`alphaCutoff` 为 ★扩展、排序为"—" | `docs/planning/target_format_mapping.md:62` |

**⚠️ 本次侦查顺带查出的 3 处陈旧文档**（已在本步修，见 §8）。

---

## 2. 档 1：MASK（`alphaMode = MASK` + `alphaCutoff`）

**语义**（glTF 2.0 核心，无需扩展）：`alpha < alphaCutoff ⇒ 丢弃该片元`；`alphaCutoff` 缺省 `0.5`；
**`cutoff = 0` ⇒ 对 `alpha ≥ 0` 恒不触发 ⇒ 天然退化为 no-op**（这条正是"零扰动"判据的支点）。

### 2.1 改动面

| 层 | 改动 | 证据 / 位置 |
|---|---|---|
| 材质 | 加 `alpha_mode`（枚举，默认 `Opaque`）+ `alpha_cutoff`（float，默认 0.5）；**4 处**同步（拷贝构造 / `read` / `write` / `compare`） | `state/material.h`、`src/state/material.cpp:77-91/107-129/131-150/152-211` |
| 桥 | 读 assimp 的 `alphaMode` / `aiMatKey`（MASK 档） | `asg_data_bridge/src/assimp_reader_writer.cpp` |
| GL 路径 | **折入 `cutoff`（ATTRIB10，float）**：`vertex_layout.h` 加 offset（stride 92 → **96**）、`geometry_cache.cpp` 写值并入缓存键、`scene_pipeline.cpp` 加 `LayoutElement`、`record_vs_gl.hlsl` 加 `VSInput` 成员、`asg_psinput_gl.hlsli` 转发 | `vertex_layout.h:18-38`、`geometry_cache.cpp:183-250`、`scene_pipeline.cpp:215-226`、`record_vs_gl.hlsl:22-34` |
| 现代路径 | 走 **per-draw uniform 槽**（**零顶点成本**） | `draw_item.h` / `modern_pipeline.cpp` 的槽布局 |
| 着色器 | 4 份 PS 在**取到 albedo 之后**加一行 `clip(albedo.a - cutoff)`：`record.hlsl`、`record_ps_gl.hlsl`、`record_ps_gl_cull.hlsl`、`asg_ps_gl_cull.hlsl` | 现有 `discard` 位置可参照（背剔除变体） |
| glTF | 写 `alphaMode`：`MASK`（**`OPAQUE` 不写** = 默认值不写，守确定性纪律）；读侧回填 | `src/io/gltf.cpp` / `gltf_read.cpp` |
| 文档 | `target_format_mapping.md` §3.7 就地更新；`audit/state/state_mapping.md` §2 回填 | — |

**成本**：GL 端 **+4 B/顶点**（仅 MASK 材质？—— ⚠️ 折入是**逐顶点冗余**、且**不具备"仅某些材质带"的条件**（布局统一）⇒ 实际是**全局 +4 B/顶点**，
与 `params`（+16 B）/`mr`（+8 B）同款代价；现代端 **0**。**不新增 PSO 维度。**

### 2.2 判据（机器可判定）

1. **零扰动反证**：`cutoff = 0` 的 MASK 材质与 OPAQUE 同场景**逐位一致**（`scene_diff` `max=0`）—— 证明"折入 + `clip(0)`"没有改变任何像素；
2. **裁剪生效**：`cutoff = 0.5` + 半透纹理 ⇒ 与 OPAQUE 同场景**必须不同**（`max > 0` 且被裁像素占比符合预期）—— 排除"静默 no-op"；
3. **四端一致**：现代三端同源档 `max=0`；GL↔VK 跨实现档 ≤ 现口径；
4. **glTF**：官方校验器 `numErrors=0` + **往返**（`MASK` 保持）+ **默认值不写**（`OPAQUE` 时产物无 `alphaMode` 键）；
5. 台账：GL `stride` 常量与 `vertex_layout.h` 同步（`footprint` 类断言）。

---

## 3. 档 2：BLEND（混合 + 透明队列）

### 3.1 PS 输出真 alpha（4 份 + 契约面）

`record.hlsl:210` 与 `record_ps_gl.hlsl:139` 改为输出真 alpha（`albedo.a × base_color_factor.a`，GL 端主色的
RGB 折入惯例要相应扩到 RGBA —— ⚠️ 折入 `color` 现为 `float3`（`record_vs_gl.hlsl:26`）⇒ 需评估扩为 `float4`（**+4 B/顶点**）或另立一支路）。

⚠️ **T1 契约面**：若"用户 shader 也能写 alpha"要纳入 T1（`AsgFragmentIn` 加成员 / 输出约定变更）⇒ **触碰
`decisions.md` D82 的 ABI core 冻结** ⇒ 必须先按 `planning/t1_contract_abi.md` 定 **T1-P4 vs T2 轨**（**不得顺手加**）。⇒ `A4`。

### 3.2 PSO `BlendDesc` 维度（第 3 / 第 4 个维度）

| 路径 | 现在 | 加 BlendDesc 后 | 注意 |
|---|---|---|---|
| 现代 | 剔除 **×2** | **×2 ×2 = 4** | `pso_[2]` → `pso_[2][2]`（`modern_pipeline.h:197`）；填 `GraphicsPipeline.BlendDesc`（`modern_pipeline.cpp:266-291`） |
| GL | 剔除 ×2 × 寻址 ×3 = **6** | **12** | `pso_[2][3]` → `[2][3][2]`（`scene_pipeline.h:150`）；创建循环 `scene_pipeline.cpp:303-332` |

⚠️ **§8.16 的教训**（`troubleshooting/gl_backend.md:714-718`）："新增维度 = ×N 份 PSO **与 SRB**，且漏配触发 DG 断言崩溃"。
**好消息**：`BlendDesc` **不进 DG 的资源签名**（不像 immutable sampler）⇒ **SRB 不必展开**（T1 缓存键 `scene_pipeline.h:160-162`
也只按 `(shader, double_sided, address)` 展）—— ⚠️ **但这条必须实测确认**（列为 §6 步骤 2 的前置探针）。

### 3.3 透明队列与排序（**两条路径都要改**）

- **插入点**：共享层 `record_traversal.cpp:155-157`（`collect_draw_items` 之后）**或** 各路径内
  （现代 `modern_path.cpp:190-211` 前；GL `gl_compat_path.cpp:331` 与并行分段 `:462-464` 前）。
  ⇒ 建议**放共享层**：一次排序，两条路径共用（并行录制按块下发，排序结果在其中自然生效）。
- **排序键**：按 `world` 平移的世界空间 z / 相机距离（"从远到近"）；**两个面片都透明时的互相覆盖**由该键决定。
- ⚠️ **消费方接口现无落点**：`DrawGeometry` 只有 `{geometry, world}`，`FrameInput` 无键字段
  （`scene_collect.h:76-80`、`src/backend/render_path.h:43-59`）⇒ 需**新增**（见 `A2`）。

### 3.4 深度与双面

- 透明通常需 **depth-test 保留、depth-write 关闭**（否则后画的透明物会挡住先画的）；当前 **写入是开的**（§1）
  ⇒ 需按"是否透明"再分一档（可与 `BlendDesc` 同维，或与排序策略绑定）。
- **双面透明**（`double_sided` + BLEND）需**两次绘制**（先背面后正面）—— `backlog.md:354` 已点名。
  ⇒ 本期**不做**，登记为边界（§7）。

### 3.5 判据

1. **顺序正确**：两个半透明面片（一近一远、颜色可判）⇒ 近者覆盖远者（像素值可判）；把相机绕到背面 ⇒ 覆盖关系反转；
2. **A/B**：同场景"BLEND 关 vs 开"出图**必须不同**（排除静默 no-op）；
3. **不透明零扰动**：全部 `OPAQUE` 场景与改造前**逐位一致**；
4. **四端一致**：现代三端 `max=0`；GL 跨实现档 ≤ 现口径；
5. **PSO 变体不失控**：打印/断言变体份数（现代 4 / GL 12）与 `SRB` 份数未展开。

---

## 4. 成本对照

| 项 | MASK 档 | BLEND 档（在 MASK 之上） |
|---|---|---|
| 材质字段 | +2（`alpha_mode` / `alpha_cutoff`） | 复用 |
| GL 顶点带宽 | **+4 B/顶点**（全局，ATTRIB10） | 再 **+4 B/顶点**（主色折入扩到 RGBA） |
| PSO 变体 | **不变** | 现代 2 → **4**；GL 6 → **12**（SRB 预期不变，**待实测**） |
| 绘制排序 | 不需要 | **两条路径**新增每帧排序 + **消费方排序键接口** |
| 深度策略 | 不需要 | 透明档 **depth-write off** |
| T1 契约 | 不触碰 | **可能触碰**（`asg_abi.hlsli`）⇒ `A4` |
| 改 PS 份数 | 4（加 `clip`） | 4（输出 alpha）+ 可能的 T1 入口 |
| 判据强度 | 零扰动反证 + 裁剪生效 | 顺序正确 + A/B + 变体份数 |

---

## 5. 已执行的拍板（`A1`~`A6`）

| # | 问 | 选项 | **执行选择** |
|---|---|---|---|
| **A1** | 分期 | ① 先 MASK ② MASK+BLEND 一起 | **① → 已落地**：MASK 先做（C50），BLEND 单独一步（C51） |
| **A2** | **排序键口径** | ① 消费方提供 `sort_key` ② `View` 回调 ③ 库内自算（相机距离） | **③**：实际在 `record_traversal.cpp` 用**当前 View 的 camera** 自算视空间距离。原因：消费方尚未提出排序键诉求，`View` 又足够；默认"不排序"由"无 BLEND"自然保证 |
| **A3** | 混合公式与深度策略 | ① 固定 `SrcAlpha / InvSrcAlpha` + depth-write off ② 公式全暴露 | **①**：符合 glTF 默认；深度写关闭是 BLEND 正确叠加的必要条件 |
| **A4** | T1 是否暴露 alpha | ① 本期不 ② 现在扩 `AsgFragmentIn` | **①**：T1 自定义 PS 自带输出 alpha，内部 PS 的 BLEND 只保证内置材质 |
| **A5** | GL 端 alpha 通道 | ① 折入 `ATTRIB10` ② 塞进 `params` | **①**：`ATTRIB10` float2（MASK）→ float3（BLEND），stride 100→104 |
| **A6** | 双面透明两次绘制 | ① 本期不做 ② 顺带做 | **①**：仍记边界（见 §7） |

---

## 6. 分步实施（拍板后执行；每步独立可验收）

**步骤 1（MASK）✅**：材质 2 字段 → 桥 → GL 折入 `ATTRIB10`（+4B/顶点）+ 现代 per-draw 槽 → 4 份 PS 加 `clip`/GL `discard` → glTF 读写
⇒ 判据 = C50：`gpu_alpha_mask*` + 单测 + 官方校验器（`cutoff=0` 零扰动反证）。
**步骤 2（BLEND）✅**：
　2.1 PS 输出真 alpha（4 份；GL 主色折入 alpha 通道保留）；
　2.2 PSO `BlendDesc` 维度（现代端 `[双面2]×[透明2]`、GL `[双面2]×[寻址3]×[透明2]`）；
　2.3 透明队列 + 视空间远→近排序（`record_traversal.cpp::sort_transparent_to_back`）；
　2.4 深度写策略：**透明档关深度写**（测试发现关写 + 双面几何会自重叠出脏像素 ⇒ 判据场景用单面凸立方体规避）；
　⇒ 判据 = C51：`gpu_alpha_blend`（四端一致）+ `gpu_alpha_blend_identity`（alpha=1 与不透明逐位相同）+ `gpu_alpha_blend_diff`（alpha=0.5 不同）。

---

## 7. 明确不做（边界，写清以便反驳）

顺序无关透明（OIT / 权重混合）· 折射 / 透射（`KHR_materials_transmission` 等）· 材质级排序策略（库只给队列与接口，
**策略归消费方**）· 双面透明两次绘制（`A6`）· TAA / 时域相关 · 与文本渲染一体化（那是消费方的事，本库只保证"能表达半透明"）。

---

## 8. 本次侦查顺带查出的陈旧文档（已在本步修）

1. ⚠️ `reference/shader_contract.md` §2.4 写「GL 端占 **8** 个（`ATTRIB0..7`）」**已陈旧** —— 实测
   `ATTRIB0..9`（**10 个**，见 `scene_pipeline.cpp:215-226` 与 `record_vs_gl.hlsl:22-34`）⇒ 余量 = **6**（非 8）。
2. ⚠️ `audit/state/state_mapping.md` 里的 `pls_abi.hlsli` 是**旧前缀**（实际文件 = `resources/shaders/asg_abi.hlsli`）。
3. ⚠️ `audit/state/state_mapping.md` 的「1 个 per-draw 标量 = **+16 B/顶点**」口径不精确 —— 正确口径（`vertex_layout.h:28-38`）=
   **float = +4 B / float4 = +16 B**（"每个值 +4 B/顶点"）。
