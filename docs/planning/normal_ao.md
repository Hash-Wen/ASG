# 法线贴图 / 切线 / AO 落地方案评估 —— Normal / Tangent / AO Assessment

> **归属**：`roadmap_v6.md` **§C.1 批次 3**（`V6.2` 法线·切线·AO → `V6.9` `normalTexture` / `occlusionTexture` 落盘）｜**日期**：2026-10-12 ｜
> **状态**：**已拍板**（`N1`~`N5` 全部按「建议」列执行，见 §6）—— ✅ **步 1「AO 整链」已落地（`CHANGELOG` `C60`）**；**步 2 法线（`B` 路线）= 下一步**；步 3 切线按需
>
> **性质**：`roadmap_v6.md:111` 的**评估门槛**项（"碰 T1 冻结契约 / 有已实测成本 / 改变 PSO 维度"三条它占两条）⇒
> **先出评估页 → 用户拍板 → 再动代码**（同 `D65` / `D66`）。
>
> **依据**：① `audit/state/state_gaps.md` **G-2**（法线/切线整链缺）· **G-3**（AO 整链缺）；② `target_format_mapping.md`
> **§3.1**（`normalTexture` / `occlusionTexture`）；③ `planning/t1_contract_abi.md` **T1-P4** + `decisions.md` **D82**
> （ABI core 冻结 / 额外纹理**不做** / 扩展走 T2 自声明）；④ `verification/uniform_cost.md`（折入成本口径）。
> **证据一律给 `文件:行`**，本页不复制 `audit/` 的现状论证（单向派生）。

---

## 0. 结论摘要（先看这个）

1. **⚠️ 本项可以设计成"不碰 T1 冻结契约"** —— 这是本页最重要的结论，也是门槛消解点：
   `state_gaps.md:47-48` 的前提是"**任何新增材质输入若进 `asg_abi.hlsli`**"。而实测 **内置 PS 既不 include ABI 头、
   也不经 ABI 采样函数**（`resources/shaders/record.hlsl` / `record_ps_gl*.hlsl` 自持资源声明；只有
   `user/t1_replica.hlsl:16` 有 `#include "asg_abi.hlsli"`）⇒ **法线/AO 只喂内置材质 ⇒ ABI 面一行不改**。
   D82 已定"额外纹理不做、扩展走 T2" ⇒ 与"不暴露"是同一个决策。
2. **三件分期，成本差一个数量级**：**AO 最便宜**（一张贴图 + PS 乘一项）→ **法线（B 路线）次之** → **切线（A 路线）最贵**。
   ✅ **步 1「AO 整链」已落地（2026-10-12，`C60`）** —— 含 glTF 读 / 写往返（`V6.9` 前半）、GL 第 4 条 array + 合并 `float2` 折入、
   零扰动 + 四端对拍门禁；**步 2 法线 = 下一步**。
3. **TBN 路线建议先 **B（`ddx/ddy` 兜底）**：零顶点带宽、不读 glTF `TANGENT`、不吃 GL 属性余量；
   瑕疵集中在硬边 / 大 UV —— 正好用试金石 `female02` 实测决定是否升级到 A。
4. **GL 端不增 PSO 维度**（新增贴图跟随材质采样器，仍 `2×3×2 = 12` 份）；代价只在**顶点 slice 属性**上。
5. **glTF 侧（V6.9）与引擎侧同期做**：否则往返丢信息（roadmap 本就是 V6.2 → V6.9 串行）。

---

## 1. 现状（**C59 评估时快照**）：glTF 侧五段全无 ⇒ 这是一条**全新通道**（无处可"接"）

> ⚠️ **本节的"现状"读作 C59（评估当日）的快照** —— 步 1 AO 落地（2026-10-12，`C60`）后，下表每行的
> `occlusion` 部分**已不适用**（材质字段 / 现代端 SRB / GL 第 4 条 array + `ATTRIB11` / PS 乘环境项 / glTF 读写**五段全通**）；
> 法线（`normal`）与切线（`TANGENT`）部分**仍然有效**。逐项落地状态以 §9 步 1 / §6 结论列为准，不在本表改动（评估页留原貌）。

> ⚠️ **读取侧只有一条路：原生 glTF 读器**（`asg::io::GltfReaderWriter`，`src/io/gltf_read.cpp`）。
> **数据桥（assimp）不读 glTF**（`k_extensions` = `.obj/.fbx/.dae/.3ds/.ply/.stl/.x`，**不含 glTF**；
> `assimp_reader_writer.cpp:65-68` 注释明写"本桥保留为**非 glTF 格式**的导入器"、glTF 一律走 `GltfReaderWriter`）。
> 而 `occlusionTexture` 是 **glTF 专有键** ⇒ **本项（AO / normal）的读取侧改动全在 `io` 域，与数据桥无关**。

| 段 | 现状 | 位置 |
|---|---|---|
| **数据桥**（⚠️ **与 glTF 路径无关，本项不动**） | 桥**只服务非 glTF 格式**（`.obj/.fbx/.dae/.3ds/.ply/.stl/.x`）⇒ `occlusionTexture` 这类 glTF 专有键**经桥永远读不到**；桥内 `aiTextureType_NORMALS` / `OCCLUSION` **0 命中**、flags **无** `CalcTangentSpace` | `asg_data_bridge/src/assimp_reader_writer.cpp:65-71`（定位 + 扩展名表）、`:93-171`（`load_texture`）、`:184-185`（MR 候选）、`:202-252`（`convert_material`） |
| **材质字段** | 只有 `base_color_image` / `emissive_image` / `metallic_roughness_image`；**无** normal / occlusion / tangent | `include/asg/state/material.h:45` `:51` `:82` |
| **现代端绑定** | per-material SRB；`ensure_srv`(sRGB) / `ensure_srv_linear`(MR)，**返回单个 `ITextureView*`**（非数组） | `src/backend/texture_cache.h:42` `:47`；`src/backend/modern_path.cpp:241-243` `:363-369`；`modern_pipeline.cpp:595`（`material_srb`）`:643-650`（取变量）`:249-259`（资源变量） |
| **GL 端打包** | 3 条 texture array（base / emissive / MR）+ 末层全白兜底；slice **折进顶点**（`ATTRIB4/5/9`），GL 不重放绑定 | `src/backend/texture_array.h:40` `:57-59`；`texture_array.cpp:83-210`；`geometry_cache.cpp:240` `:243` `:245`；`vertex_layout.h:24` `:27` `:39` |
| **PS** | 内置 PS **自持资源声明、不经 ABI**：`record.hlsl:129/133/141`、`record_ps_gl.hlsl:56/61-64/73`、`record_ps_gl_cull.hlsl`、`sky_ps.hlsl` | `resources/shaders/` |
| **glTF 读写** | 只写/读 `baseColorTexture` / `metallicRoughnessTexture` / `emissiveTexture`；`normalTexture` / `occlusionTexture` **0 命中**；`TANGENT` 未落字段 | `src/io/gltf.cpp:701-703` `:724-750`；`gltf_read.cpp:676-682`（注释明写"`TANGENT` 未落字段"）；`include/asg/io/gltf.h:203` |

**含义**：这不是"接上现有字段"，而是**四段全新打通**（**原生 glTF 读器** → 材质 → 顶点/属性 + 资源 → PS），与 `V6.1` 半透明同性质的"整链活"；**数据桥不参与**（它不读 glTF）。

> **顺带发现的小债**（可在本项一并清）：`src/backend/shader_contract.h:107` 的 `k_gl_attribute_count = 10`
> **已滞后**（InputLayout 实为 `ATTRIB0..10` = **11** 元素，见 `scene_pipeline.cpp:220-232`），且该常量**全 backend
> 无引用** ⇒ 要么改 11、要么删。
> 🔶 **步 1 只清了"数字旧"这一半（C60）**：常量已随 `ATTRIB11` 更新为 `12`（`shader_contract.h:113`）；
> **"全 backend 无引用"仍成立**（实测仍只有定义处一处命中）⇒ 死值那半**未清**，留待与法线的属性追加一起处理（否则再改一次）。

---

## 2. 三条候选能力（按成本递增）

### 2.1 AO / occlusion（最便宜、最独立）
一张贴图 + PS 里**乘一项**（IBL / 环境项）。`state_gaps.md:53` 自己也判"最独立、最便宜"，但"**视觉收益最小**"。
- 需要：材质字段 `occlusion_image`（+ `occlusion_strength`）、**原生 glTF 读器**读 `occlusionTexture`（`src/io/gltf_read.cpp`）、
  GL 一条新 array + 一个 slice 属性、现代端一个 SRB 变量、PS 乘 `mix(1, tex.r, strength)`。
- **不碰 T1**（内置 PS 专用）。

### 2.2 法线贴图（要 TBN）
PS 采样后把**几何法线**换成 **TBN 空间的扰动法线**。核心不在采样，而在 **TBN 从哪来**（见 §3）。

### 2.3 切线 / TBN 路线（A 显式 vs B 兜底，见 §3）

---

## 3. TBN 路线 A vs B（**核心拍板点 `N1`**）

| 维度 | **A：显式 `TANGENT`** | **B：`ddx/ddy` 兜底 TBN** |
|---|---|---|
| 顶点带宽 | 现代 `44 → 56`（**+12 B/顶点**）；GL `104 → 116`（**+12 B/顶点**） | **0** |
| GL 属性余量 | `11 → 12`（**余 4**，上限 16 见 `shader_contract.h:108`） | `11`（不变） |
| 顶点切线来源（A 路线） | 需读 glTF `TANGENT` 属性并**新增** `Geometry::tangent_array`（**不走数据桥** —— 桥不读 glTF） | **0**（B 路线不用切线） |
| glTF 读 | 需读 `TANGENT` 属性（当前未读 —— `gltf_read.cpp:677` / `gltf.h:203` = **G11**） | **0** |
| 正确性 | 无瑕疵（真 TBN） | **硬边 / UV  seams / 大 UV 处退化**；镜像 UV 手性需正确处理 |
| 试金石 | `female02` 头发（**UV 达 110**）+ `ToyCar_normal.png` | 同（用来暴露 B 的瑕疵） |

**建议先 B，理由**：① 零顶点带宽（GL 端每值 **+4 B/顶点**是 `uniform_cost.md:14` 的既定口径，能省则省）；
② 不读 `TANGENT`（G11 可整体后置）；③ B 的瑕疵是**可实测**的（`female02` 硬边肉眼 + 四端对拍），
实测不过再升级 A —— 而 A 的额外成本（两条路径各 +12 B/顶点 + 读 `TANGENT`/G11）不必提前付。

> ⚠️ **B 的前置探针**（列为动手前必做）：HLSL `ddx/ddy` → GLSL `dFdx/dFdy` 经 DG 转译后，在
> **GL 端 multi-sample / 非 multi-sample** 两条路径行为是否一致（现无 MSAA，风险低，但需一条断言）。

---

## 4. 契约面：**不碰 T1**（降险结论，对应拍板点 `N4`）

| 事实 | 证据 |
|---|---|
| 内置 PS **不 include** ABI 头、不用 ABI 采样函数（自持 `g_*_tex` 声明） | `record.hlsl:129` `:133` `:141`；`record_ps_gl.hlsl:56` `:61` `:73` |
| ABI 头只服务 `Material::shader` 用户源 | 全仓仅 `user/t1_replica.hlsl:16` include `asg_abi.hlsli` |
| `AsgFragmentIn` 现成员 = `uv` / `color` / `normal_ws` / `world_pos` / `emissive` / `params` / `mr`（**无 normal/AO**） | `resources/shaders/asg_abi.hlsli:19-34`；GL 变体多内部成员 `asg_slices`（`asg_abi_gl.hlsli:27`） |
| D82 已定：额外纹理**不做**、ABI core **冻结**、扩展走 **T2 自声明轨** | `decisions.md` D82；`t1_contract_abi.md:6-7` `:233` |

**结论**：把 normal / AO 限定在**内置材质**（不进 `AsgFragmentIn`、不加 `asg_sample_*`）⇒ **ABI 面零改动、
不触发 T1-P4 复议**。若将来要暴露给用户 shader，那是**另一件事**（走 T2 自声明轨，且要重新评估 GL 折入通道）。

---

## 5. 成本对照（现代端 / GL 端）

**共性**（三件都付）：材质字段 + **原生 glTF 读器**（`src/io/gltf_read.cpp`，**不走数据桥**）+ glTF 读写（V6.9）+ 判据场景。

| 项 | 现代端（per-material SRB，1 张 = 1 变量） | GL 端（texture array + 顶点折入） |
|---|---|---|
| **AO** | +1 SRB 变量（t4）；payload 不变（走 SRB 不走槽） | +1 array + **+4 B/顶点**（一个 slice float） |
| **normal（B）** | +1 SRB 变量（t3）；PS 加 TBN 计算 | +1 array + **+4 B/顶点** |
| **normal（A）** | 再 +tangent 顶点属性：**+12 B/顶点**（`44 → 56`） | 再 **+12 B/顶点**（`104 → 116`） |
| **PSO 变体** | **不变**（2 双面 × 2 透明） | **不变** —— 新增贴图跟随**材质采样器**（`address_mode_u`），仍 `2×3×2 = 12`（`scene_pipeline.h:153`） |
| **GL 属性数** | — | B：`11 → 13`（余 3）；A：`11 → 14`（**余 2**，吃紧） |

> **可选优化**：normal 与 AO 两个 slice 可合并进**一个 `float2` 属性** ⇒ `+8 B/顶点`、`+1` 属性
> （而非 `+4 B × 2` / `+2` 属性）。既有三条 slice（`ATTRIB4/5/9`）不动，只新增通道用合并式。

---

## 6. 待拍板点

| # | 问 | 选项 | 结论（✅ = 已采纳，含落地证据） |
|---|---|---|---|
| **N1** | **TBN 路线** | ① 先 B（`ddx/ddy`）② 直接 A（显式 `TANGENT`） | ✅ **①** —— 零带宽起步，`female02` 实测不过再升 A（**步 2 待执行**；开工前先做 §3 的 `ddx/ddy` GL 端探针） |
| **N2** | **分期** | ① AO 先 → normal(B) → tangent ② 三件一起 | ✅ **①** —— 步 1 AO 已落地（**`C60`**，2026-10-12）；步 2 法线 = 下一步 |
| **N3** | **`normalScale` / `occlusionStrength`** | ① 落字段 + 落盘（默认 1.0 不写）② 只取默认值 | ✅ **①** —— 已落：`Material::occlusion_strength`（默认 1.0）+ glTF 读写往返（`C60`）；`normalScale` 随步 2 |
| **N4** | **是否暴露给 T1 用户 shader** | ① 不暴露（内置专用）② 扩 `AsgFragmentIn` | ✅ **①** —— 已按此落地：`asg_abi.hlsli` / `AsgFragmentIn` **一行未改**；② 仍是另一件事（T2 轨） |
| **N5** | **slice 属性合并** | ① normal+AO 合并 `float2` ② 各占一个属性 | ✅ **①** —— 已按合并落地（`ATTRIB11` = slice + 强度，stride `104 → 112`、GL 属性 `11 → 12`）；**步 2 的 normal slice 与强度沿用同一合并** ⇒ 再 `+8 B/顶点`、`12 → 13` |
| **N6** | **V6.9 是否同期** | ① 同期（引擎字段落了就落盘）② 引擎先行、落盘另排 | ✅ **①** —— `occlusionTexture` 读 / 写 / 往返已同期（`C60`）= `V6.9` 前半；`normalTexture` 随步 2 |

> ⚠️ **步 2 的属性位 / 带宽预算（据 §5 + 已落地实测）**：AO 已独占一个**合并** `float2`（`ATTRIB11`，stride `104 → 112`）
> ⇒ 法线（`B`）新增一个 slice 属性后 GL 属性 `12 → 13`（DG 上限 16 ⇒ 余 3，与 §5 的 `11 → 13` 一致）；
> 若法线也走「slice + `normalScale` 合并」，顶点为 **+8 B**（而非 +4 B）—— 两种形态都要求 `vertex_layout.h` /
> `geometry_cache` / `texture_array` **同一处改**（双轨漂移是这类追加的历史坑）。

---

## 7. 判据（DoD，`roadmap_v6.md:105-109` 三件齐）

1. **试金石**：`ToyCar_normal.png`（现存唯一 normal 资产）+ **`female02` 头发硬边 / UV 110**（暴露 B 路线瑕疵）—— ⏳ **步 2**；
2. **四端对拍**：新建 `normal` / `ao` 场景（同场景"开 vs 关"必须不同 ⇒ 排除静默 no-op，同 C51 的 `A/B` 手法）—— ✅ **AO 档已落地**（`gpu_ao_diff` + `gpu_ao_asset`）；`normal` 档待步 2；
3. **零扰动**：无 normal / AO 贴图 ⇒ 与改造前**逐位一致**（用 `effective_*` 手法做成**构造性**保证，
   同 `material_util.h:103-110` 的 `effective_alpha_cutoff`）—— ✅ **AO 已由"白层 ×1（浮点精确）"构造性保证**（全部既有场景 `gpu_rg_*` 逐位不变）；
4. **官方校验器** + **往返**：`normalTexture` / `occlusionTexture` + `scale` / `strength` 过 Khronos 校验器并往返保真 —— ✅ **`occlusionTexture` + `strength` 已过**（`gltf_external_validate_occlusion` + `[gltf]` 读写往返）；`normalTexture` / `scale` 待步 2；
5. **断言优先**（`D84`）：把"B 路线在 `female02` 上的差异量"固化成一条会主动报警的断言 —— ⏳ **步 2**。

---

## 8. 明确不做（写清以便反驳）

`KHR_materials_clearcoat` · `KHR_materials_ior` / `specular` · `KHR_materials_anisotropy` · 视差 / height 贴图 ·
`TEXCOORD_1` 第二套 UV（G11 的另一半）· T1 暴露 · 顶点阶段自定义（T1-P3 已排除）· 切线自算（A 路线若做，
优先读 glTF `TANGENT` 属性，不自己从 UV 反推 —— 自算易与规范手性/接缝分歧）。

---

## 9. 分期建议（若 `N2` 取 ①）

| 步 | 内容 | 判据 |
|---|---|---|
| **步 1** | ✅ **已完成（2026-10-12，`CHANGELOG` `C60`）** —— **AO 整链**：**原生 glTF 读器**（`gltf_read.cpp` 读 `occlusionTexture` + `strength` 域校验）→ 材质（`occlusion_image` / `occlusion_strength`）→ GL 第 4 条 array + 合并 `float2` 折入 / 现代端独立 SRB + per-draw 槽 → PS **只乘环境项** → glTF 落盘（`V6.9` 前半） | ✅ 四端对拍（`gpu_ao_diff` A/B **differ** + `gpu_ao_asset` FlightHelmet 真资产）+ ✅ 零扰动（无 AO 贴图场景逐位不变）+ ✅ 往返（`[gltf]` 24 用例 / 835 断言）+ ✅ 校验器（`gltf_external_validate_occlusion`）；门禁 **GPU 39/39 + 非 GPU 19/19** |
| **步 2** | **法线（B 路线）**：**原生 glTF 读器**（读 `normalTexture`）→ 材质（`normal_image` / `normal_scale`）→ slice / SRB → PS `ddx/ddy` TBN → glTF 落盘（V6.9 另一半） | 同上 + `female02` 硬边实测 |
| **步 3**（按需） | **切线上限**：若步 2 实测不过 ⇒ 升级 A（读 glTF `TANGENT` + `Geometry::tangent_array` + 顶点属性） | 差异量断言转 PASS |
