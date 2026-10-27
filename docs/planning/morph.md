# morph targets 评估（v7 `V7.5` 最后一块，2026-10-23）

> **状态**：✅ **已实现（2026-10-23 `V7.5 P2/P3`）** —— 解析 → `apply_morph`（CPU 展开）→
> `apply_morph_weights`（权重通道）→ 权重变化时"稳定指针 + revision"重展开，配 `gpu_morph_*` 门禁。
> 下面的 §1/§2 是**动手前**的评估快照，已过时，仅供追溯"当初为什么这么定"；实现现状以代码为准。
> **背景**：V7.5 的 animation(TRS) 与 skinning 已收官；`morph targets` 是这条线上最后一块能力缺口。

## 1. 现状（已核实）

| 项 | 事实 | 证据 |
|---|---|---|
| 读侧 `primitive.targets` / `mesh.weights` | **零处理** | `gltf_read.cpp` 中 `"targets"`/`"weights"` 命中数 = **0** |
| 顶点语义占用 | **10 / 16**（`0..3` = pos/uv/color/normal，`8/9` = joints/weights；`4..7` = 逐实例） | `modern_pipeline.cpp` 的 `LayoutElement` 表 |
| 布局数组余量 | `merged_elements[12]`，当前用 10 ⇒ **只剩 2 格** | 同上 |
| `DrawItem` spare | `g_surface.zw` **仍空闲** | `draw_item.h:104` |
| 动画基础设施 | 已具备：`AnimationPath` 尚无 `Weights`，但解析/求值/管理器已就位 | `animation.h` |

## 2. 数据面（glTF 事实，决定方案形状）

```
mesh.weights            : [w0, w1, ...]            缺省权重（每 target 一个）
primitive.targets[i]    : { POSITION?, NORMAL?, TANGENT? }   **增量（delta）**，可 sparse
animation.channels[].target.path == "weights"       每帧变化的权重（一条通道驱动整个数组）
```

要点：**targets 是增量**（不是一个完整顶点集），且**数量由资产决定**（常见 2~8，没有规范上限）。

## 3. 三条路线

| 路线 | 做法 | 优点 | 代价 / 风险 |
|---|---|---|---|
| **A. 顶点属性** | 每个 target 一个 `vec3` 属性（`ATTRIB10..`），VS 里 `pos += Σ w_i · delta_i` | 最简单，与 skinning 同构 | **额度不够**：只能容纳 **2 个 target**（12 格）；8 target 的资产直接不可用 ⇒ **不可扩展** |
| **B. GPU 缓冲** | 增量与权重放 SSBO/纹理，VS 里按 `(顶点, target)` 取 | 可扩展（数量不限），主流做法 | 新增绑定 + 采样开销；**每种 target 数要一套 PSO 变体**（或走循环上限）；调试难度高 |
| **C. CPU 展开** | 每帧在 CPU 上算 `pos = base + Σ w · delta`，重新打包该几何的顶点缓冲 | **零 shader / 零 PSO / 零契约改动**（复用全部既有路径） | 每帧重传顶点（10k 顶点 × 52B ≈ 0.5 MB/帧）；需处理顶点缓冲缓存失效 |

### 主流对照（已读/已知）

| 引擎 | 做法 |
|---|---|
| **three.js** | **GPU**：morph 增量作为属性，`morphTargetInfluences` 走 uniform（**数量受 uniform 上限约束**，超出报错） |
| **Filament** | **GPU**：`MorphTargetBuffer`（纹理/缓冲），可扩展数量 |
| **OSG** | **CPU**：`osgAnimation::MorphGeometry` 在 CPU 上混合增量 |
| **VSG** | **无 morph**（`vsgXchange` 不读 `targets`）⇒ 我们若做，是**超出 VSG** 的能力 |

⇒ 两条主流路线都真实存在：**三家 GPU、OSG CPU**。所以 A 的"额度不够"是硬约束，B/C 都可辩护。

## 4. 建议的分期（先低风险，后能力）

| 批 | 内容 | 为什么先做它 | 判据 |
|---|---|---|---|
| **P1** | **数据面**：读 `mesh.weights` / `primitive.targets` / `targetNames`，存进 `Geometry`（增量数组 `Vec3Array` × N + 缺省权重） | 不碰渲染，零回归；单测即可验证 | Khronos `AnimatedMorphCube` / `SimpleMorph`：target 数、权重数、增量值（含 sparse）正确 |
| **P2** | **静态权重**（无 `weights` 通道）：**CPU 展开一次**写进顶点缓冲 | 覆盖大多数"静态造型"资产，且**不新增任何渲染路径** | 与"关闭 morph"的对照：静态资产逐像素**必须不同**（证明真生效），且四端一致 |
| **P3** | **动态权重**（`weights` 通道）：**先测** P2 的 CPU 每帧展开成本 | 有数据再选 C 续用 or 转 B | 帧时间/blit 字节进 `ASG_BENCH`；超标才启动 B |
| **P4**（条件） | 若 P3 超标 ⇒ **B 路线**（SSBO + 每 target-count 一套 PSO 变体） | 只有被数据推动才做（本仓口径：无消费者不补） | 探针先行（SSBO 在 VS 读 float 已在 skinning 验证，但"按顶点索引取增量"是新形态） |

## 5. 关键风险（现在就要写清）

| # | 风险 | 缓解 |
|---|---|---|
| 1 | **属性额度**（A 路线最多 2 个 target） | 因此 **A 不作为主路线**；P2 用 C，P4 用 B |
| 2 | **`weights` 通道的通道语义**：一条通道驱动**整个权重数组**（与 T/R/S 完全不同） | `AnimationPath` 加 `Weights`，`AnimationChannel` 需要"多值"载体（现为扁平 float，天然可用） |
| 3 | **sparse delta** | 复用已有 `sparse` 解析（读侧已支持），但要确认"增量 + sparse"组合路径有单测 |
| 4 | **顶点缓冲缓存失效**（C 路线） | `VertexBufferKey` 已含数据指针；变形后指针变 ⇒ 天然失配，但要防"每帧重建 buffer"的显存抖动 ⇒ 用 `USAGE_DEFAULT` + `UpdateBuffer` |
| 5 | **`targetNames` / 命名** | 仅用于调试与选择 API（`AnimationManager` 已有 clip 选择），不参与渲染 |

## 6. 需要拍板的三件事

| # | 问题 | 建议 |
|---|---|---|
| **Q1** | 是否做 morph？ | **做**，但按 P1→P2 的最小闭环（先把"能读、静态能用"做实） |
| **Q2** | 动态权重先走 **CPU 展开**还是直接上 **GPU 缓冲**？ | **先 CPU 展开 + 测量**（P3），超标再转 B —— 与 OSG 同路，且不新增契约 |
| **Q3** | 单目标数量上限 | P2 阶段**不设上限**（CPU 展开天然无上限）；只有转 B 时才需要定"每 PSO 的 target 数" |

## 8. 双 agent 评审结论（2026-10-23，均已对着代码/源码核实）

### 8.1 规范侧：**核心特性，但不是硬性义务**

| 问题 | 结论 | 证据 |
|---|---|---|
| 属于 core 还是扩展 | **core**（`primitive.targets` / `mesh.weights` / `node.weights` / `path="weights"`） | 我方 `kSupportedExtensions` 12 项里**没有** morph —— 因为无从登记；`docs/reference/gltf_support.md:82` 也把它列在"核心规范"表 |
| 会被 `extensionsRequired` 拒读吗 | **不会**（morph 永不进 required） | `gltf_read.cpp:3188-3204` 的拒读逻辑只对 required 生效 |
| 不实现算违约吗 | **不算**：规范不要求实现，也不要求"保留数据以便往返" | 规范口径（仓内无副本）；我方对 core 未实现项**连 warn 都没有** ⇒ 见 8.2 |
| 一致性失配怎么处理 | 规范要求 `weights.count == targets.count`，失配按**本仓惯例**：warn 一次 + 安全兜底（不硬拒） | 先例：`gltf_read.cpp:778-806`（实例化三属性取 min）、`:2079-2082`（texture_transform 忽略） |

**规范层面的硬约束（实现时必须照做）**：
1. `targets[i]` 是**增量**，`count`/`type`/`componentType` 必须与基础属性一致；混合式 `base + Σ wᵢ·Δᵢ`；
2. 权重优先级 **`node.weights` > `mesh.weights` > 全 0**，三者长度必须 = target 数；
3. `weights` 动画通道 output 是 **SCALAR、count = 关键帧数 × target 数（平铺）** ——
   而我们现在**直接拒绝 FLOAT SCALAR**（`gltf_read.cpp:1169-1174`）且 `AnimationPath` 无 `Weights`、
   `stride()` 硬编码 3/4（`animation.h:83-85`）⇒ 动态档前必须先放开这两处；
4. **morph 先于 skinning** 施加（顺序必须定死，否则蒙皮/表情互相打架）；
5. sparse delta 读侧已支持，必须补"增量 + sparse"单测；写侧最小形态 = dense POSITION delta + `mesh.weights`。

### 8.2 工程侧：**当前是"零信号"的静默错误**（这才是真正的风险）

带 `targets` 的资产现在会**画出基础形状**，而且：
- 不会触发 `extensionsUsed` warn（它不是扩展）；
- 也不会触发任何 `read_gltf` 运行期 warn（`gltf_read.cpp:3541` 只是 `continue`）；
- 只有 `gltf.h:223` 的一行注释提到"未读"。

⇒ 比"打不开"更难排查。**低成本止血 = 加一条一次性 warn（0.5 天，零回归）**。

### 8.3 主流对照：CPU 派与 GPU 派**都真实存在**

| 引擎 | 路线 | 证据 |
|---|---|---|
| **OSG** | **CPU**：`osgAnimation::MorphGeometry` + `MorphTransformSoftware`，每帧逐顶点混合后回写顶点数组（`setUseVertexBufferObjects(true)`） | `include/osgAnimation/MorphGeometry:27,213-238`、`src/osgAnimation/MorphGeometry.cpp:23-32` |
| **VSG / vsgXchange** | **完全不建几何**：`targets` 只当 JSON schema 读，`Builder.cpp` 里只有结构体声明与 `info` 打印计数，**无任何 `assignArray`** | `.deps/vsgXchange/source/src/gltf/Builder.cpp:799,859`（对比 `:1007-1009` 的 JOINTS/WEIGHTS 有 assignArray） |
| **three.js / Filament** | **GPU**（属性 + uniform 权重 / `MorphTargetBuffer`） | 外部知识 |

⇒ "我们做 morph"将**超出 VSG**；但也说明 CPU 路线不是落后方案（OSG 就是）。

### 8.4 三条路线的**实际成本**（评审核实后修正）

| 路线 | 难度 | 工作量 | 关键阻塞 |
|---|---|---|---|
| **只加 warn** | 低 | **0.5 天** | 无 |
| **CPU 展开（静态权重）** | 中 | **3~4 天** | 解析 targets/weights/sparse 是大头；**不动 buffer usage、不动 PSO** |
| **CPU 展开（每帧动态）** | 中偏高 | **再 +2~3 天** | 顶点缓冲现在是 `USAGE_IMMUTABLE`（`geometry_cache_modern.cpp:276`）⇒ 必须换 `DEFAULT + UpdateBuffer`，牵连 `commit/ensure/find_interleaved` + `CachedBuffer` + 上传记账；且 `modern_pipeline.h:22` 那条"D3D11 更新已绑定 buffer 不生效"是**CBV 的实测**，VB 需**新探针** |
| **GPU（顶点属性）** | 高 | 3~5 天 | **额度判死**：现代端语义已用 **10/16**（`modern_pipeline.cpp:373-397`：顶点 0/1/2/3/8/9 + 实例 4/5/6/7），`merged_elements[12]`（`:560`）只剩 **2 格** ⇒ 最多 2 个 target。⚠️ 本表早期写的"GL 已满 16（ATTRIB13/14/15）"是**过时结论**，见 §9.6 |
| **GPU（SSBO + 固定上限）** | 高 | **≈2 周** | "VS 按 `SV_VertexID` 取增量"**全仓无先例**（`record_vs_skinned.hlsl` / `record_vs_ssbo_instanced.hlsl` 都走 `ATTRIB*`）；PSO 组合爆炸（4 × N）⇒ 只能"固定上限 4 + 未用权重置 0" |

### 8.5 两个必须提前知道的坑

1. **`VertexBufferKey` 不含脏计数**：它是 6 个裸指针，且 `begin_interleaved` 命中即"数据视为静态、永久复用"
   （`geometry_cache_modern.cpp:214-219`）⇒ **原地改顶点数组 = 改了看不见**。
   CPU 展开必须让结果落在**新数组对象**上（指针变，天然失配），或给缓存加脏版本。
2. **PSO 组合**：若走 GPU，`每 target 数一套 VS` 会变成 4×N（N=2~8 ⇒ 8~32 个 PSO）；
   只有"**固定上限 + 未用权重 0**"（4 个）可辩护，且"加 0 = 逐位不变"是构造性保证。

### 8.6 收益（诚实版）

| 项 | 结论 |
|---|---|
| 仓内当前资产 | **0 个带 `targets`**（全仓 5 个 `.gltf` 均无）⇒ **今天实现，画面收益 = 0** |
| 真正的收益 | **能正确打开更多外部资产**（Khronos morph 样本、美术的面部/表情资产） |
| 未来消费者 | 面部表情 / 布料褶皱；**阴影不依赖 morph** |
| 与"只加 warn"相比 | 静态权重档有价值（多数造型资产权重是常量）；**动态档边际价值最低**（唯一消费者是表情动画，而我们没有可用资产做判据） |

### 8.7 定案建议（待你点头）

**分期：① 立刻加 warn 止损 → ② 读侧数据面 + 单测 → ③ 静态权重 CPU 展开 + 门禁；动态档与 GPU 档按测量再定。**

| 批 | 内容 | 判据 |
|---|---|---|
| **W1** | 一条 warn（"检测到 N 个 morph target / W 条 weights 通道 ⇒ 已忽略，按基础形状渲染"） | 警告出现且只出现一次；既有门禁零变化 |
| **P1** | `Geometry` 加 `morph_targets`（增量 `Vec3Array`×N）+ `default_weights`；解析 `targets`/`weights`/`node.weights`（含 sparse） | `SimpleMorph`（极小）/`AnimatedMorphCube`：target 数、权重数、增量值正确 |
| **P2** | 静态权重：在 `begin_interleaved` **之前**生成派生顶点数组（指针变 ⇒ 天然绕开缓存复用），走既有 `pack_vertices` | ① `--time 0` 与 `ASG_NO_MORPH=1` 像素差 ≤2（恒等门）② 有权重时差异面积 >1%（真生效）③ 四端一致 |
| **P3**（条件） | 动态权重（`weights` 通道）：先测 CPU 每帧展开成本 | 帧时间/上行字节进 `ASG_BENCH`；超标才考虑 GPU |

**不建议现在做**：GPU 缓冲路线（无资产、无测量、无消费者，且 VL/属性额度已判死）。

---


## 7. 不在本页范围

- `TANGENT` delta（我方目前不使用切线，读了也没有消费者）；
- `targetNames` 的 UI 呈现；
- 与蒙皮的**同时**生效（morph 先于 skinning 施加，属实现细节，P4 再定）。

---

## 9. 本机资产盘点（2026-10-23）：**消费者是有的**

全机扫 `*.gltf` / `*.glb`（`F:\03_WORKSPACE\Clion` 995+113、`F:\00_ENV` 184+28），
含 morph 特征的 **15 个**，全部来自依赖的测试数据（assimp / draco / three.js），
去重后 5 个独立资产 —— **都可直接入仓当判据**（均无 `extensionsRequired`、**均无 sparse**）：

| 资产 | 体积 | primitive | target 数 | weights 通道 | 缺省权重 | 用途 |
|---|---|---|---|---|---|---|
| **SimpleMorph** | **4.9 KB** | 1 | 2 | **1** | 0.5, 0.5 | 恒等门 + 最小样本 |
| **AnimatedMorphCube** | **10.7 KB** | 1 | 2 | **1** | 0, 0 | 动态权重（动画门） |
| MorphPrimitivesTest | 58.9 KB | **2** | 2 | 0 | 0.5 | 多 primitive + **静态权重**（P2 正解） |
| MorphStressTest | 583.4 KB | 2 | **16** | **3** | 8x0 | **规模判据**（见下） |
| AnimatedMorphSphere | 218.6 KB | 1 | 2 | 1 | 0, 0 | 带贴图（可选，体积大后置） |

来源：`.vcpkg\buildtrees\assimp\src\v6.0.4-*\test\models\glTF2\<name>`
（另有一份在 `F:\00_ENV\00_VCPKG_LOCAL\buildtrees\assimp\...`、`three.js-r185\examples\models\gltf\`）。

### 9.1 这直接改变了两条结论

| 原结论 | 修正后 |
|---|---|
| "仓内 0 个 morph 资产 ⇒ 今天实现收益 0" | **本机有 5 个可直接入仓的判据资产**（最小 4.9 KB）⇒ **判据成本几乎为零**，"没资产所以不做"不再成立 |
| "属性路线只能 2 个 target" | **MorphStressTest 有 16 个 target** ⇒ 属性路线**被真实资产证伪**；CPU 展开（数量无关）是唯一可扩展选择 |

### 9.2 判据矩阵（用现成资产，不必外网下载）

| 门禁 | 资产 | 断言 |
|---|---|---|
| `gpu_morph_bind_pose` | SimpleMorph（0.5/0.5） | 与 `ASG_NO_MORPH=1` 对照：像素差 <= 2（恒等门） |
| `gpu_morph_static` | MorphPrimitivesTest（静态 0.5） | 与 `ASG_NO_MORPH=1` **必须不同**（MinBigPct >= 1%） |
| `gpu_morph_animates` | AnimatedMorphCube `--time 0/1` | 两帧**必须不同**（证明 weights 通道驱动了顶点） |
| `gpu_morph_diff` | AnimatedMorphCube `--time 1` | 四端逐像素一致（CPU 展开 ⇒ 同源） |
| `gpu_morph_stress` | MorphStressTest（16 target） | 不崩、四端一致（数量无关判据） |

入仓体积：前 4 个 ~ **75 KB**；MorphStressTest 583 KB 可选（建议入：它是唯一守住"数量无关"的资产）。

### 9.3 修正后的建议

**做**，并从 **W1（warn）+ P1（数据面）** 直接开始 —— 判据资产就在本机，P1 的单测当天能写、P2 的门禁当天能跑。
"## 10 不做 GPU 路线"的理由也随之收窄为"**成本/收益**"而非"没有资产/没有消费者"。
---

## 9.4 GLB 实测统计（2026-10-23，脚本 `.asserts\_tools\glb_inspect.ps1`）

.asserts 里 **GLB 也必须解析**（二进制，不能直接 ConvertFrom-Json）⇒ 写了个只读脚本读 GLB 的 JSON chunk。结果：

| 资产 | 体积 | skin | anim | prim | **targets** | **weights 通道** | extensionsRequired |
|---|---|---|---|---|---|---|---|
| **facecap** | 325 KB | 1 | 4 | 4 | **52** | 1 | meshopt / quantization / basisu（**我们全支持**） |
| Horse | 178 KB | 1 | 1 | 1 | 15 | 1 | - |
| Flamingo | 76 KB | 1 | 1 | 1 | 14 | 1 | - |
| Stork | 75 KB | 1 | 1 | 1 | 13 | 1 | - |
| Parrot | 95 KB | 1 | 1 | 1 | 12 | 1 | - |
| readyplayer.me | 1.8 MB | 1 | 1 | 10 | 10 | **0**（静态） | - |
| **RobotExpressive** | 453 KB | **2** | **14** | 19 | 9 | **14** | - |
| AnimatedMorphSphere | 5 KB | 1 | 1 | 1 | 2 | 1 | - |

### 三条**决定性**结论

1. **acecap 有 52 个 target** ⇒ 这就是 ARKit 那套面部 blendshape。**morph 的真实消费者存在**，
   而且不是"玩具级"——是真实生产用量的面部资产。
2. **52 个 target 彻底判死"顶点属性路线"**（额度只够 2 个），**也判死"GPU 固定上限 4"**。
   ⇒ **CPU 展开（数量无关）是唯一能覆盖真实资产的路线**，P3 的"是否转 GPU"应改为"是否按**分块**转"。
3. **RobotExpressive 是天然的组合门禁资产**：2 套骨架 + 19 个 primitive + 9 个 target + **14 条 weights 通道**
   ⇒ 一条资产同时压 skin × morph × 动画 × 多 primitive，比我们自己拼场景强得多。

### 9.5 据此调整实施重点

| 原计划 | 调整 |
|---|---|
| P2 用 MorphPrimitivesTest（静态 0.5）做静态档 | **保留**（静态档仍要最小样本） |
| P2 只考虑 2~8 个 target | **按 52 个 target 设计**（数量无上限、内存按需） |
| P3 "超标才转 GPU（固定上限 4）" | 改为"**超标才考虑 GPU 分块**"——固定上限 4 连 facecap 都跑不了 |
| 门禁只测小样本 | **加一条真实资产门禁**：acecap（52 target）在 --time 下四端一致 + 不崩 |

**结论：morph 不只是"能打开更多资产"，而是"能否胜任真实面部表情"。优先级应上调。**
---

## 9.6 数字核验（2026-10-23，被质疑后逐条回代码查）

| 之前给的说法 | 核验结果 | 证据 |
|---|---|---|
| 现代端语义 **10/16**（顶点  /1/2/3 + 8/9，实例 4..7） | ✅ **成立** | modern_pipeline.cpp:373-383（6 个顶点元素）+ :388-397（4 个实例元素） |
| `merged_elements[12]` 只剩 **2 格** | ✅ **成立** | modern_pipeline.cpp:560，6 + 4 = 10 |
| **GL 端 16/16 已满（ATTRIB13/14/15）** | ❌ **过时，不成立** | 全仓 `*.h/*.cpp/*hlsl` 里 ATTRIB1[0-5] **没有任何非注释使用**；旧 `GlCompatPath` 相关文件**已不存在**；GL 现在与其余三端走同一条 `ModernPath`（同一份布局） |
| `facecap` **52 个 target** | ✅ **成立**（复测） | .asserts\_tools\glb_inspect.ps1；顺带确认其 `extensionsRequired` = meshopt / quantization / basisu，**我们全部支持** |

### 9.6.1 为什么那条会过时（教训）

ertex_layout.h 里仍留着**旧 GL 兼容路径**的常量（`k_vertex_stride = 120`、`k_alpha_offset` 等，注释写着 `ATTRIB10..15`、`stride 120`），
而 **`geometry_cache.{h,cpp}`（旧 `GeometryCache` 类）仍在参与编译** —— 但**全仓没有任何地方实例化它**（`modern_path.cpp:76` 用的是 `GeometryCacheModern`）。

⇒ 结论：那套"GL 用满 16 个属性"的布局是**死代码**，实际的活管线四端同布局。
**真正的约束是 `merged_elements[12]`（只剩 2 格）**，不是"GL 满了"。

### 9.6.2 由此产生的清理项（待排期，不影响 morph 决策）

| 项 | 影响 |
|---|---|
| 删除 `geometry_cache.{h,cpp}`（旧 `GeometryCache`，120 字节布局） | 少一个编译单元；消除"看起来还在用"的误导 |
| 清 `vertex_layout.h` 里 `k_vertex_stride` / `k_alpha_offset` 等旧常量 | 同理（这次就误导了我，也会误导后来人） |

⚠️ 注意：删之前要确认真没有外部消费者（当前证据：仅 `geometry_cache.cpp` 自身在用）。