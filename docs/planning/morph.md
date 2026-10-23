# morph targets 评估（v7 `V7.5` 最后一块，2026-10-23）

> **状态**：评估 / 待拍板。本页只摊方案与判据，不动代码。
> **背景**：V7.5 的 animation(TRS) 与 skinning 已收官；`morph targets` 是这条线上**唯一剩下的能力缺口**，
> 也是"面部表情 / 布料褶皱"这类效果的前提（阴影之后的表现力上限）。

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

## 7. 不在本页范围

- `TANGENT` delta（我方目前不使用切线，读了也没有消费者）；
- `targetNames` 的 UI 呈现；
- 与蒙皮的**同时**生效（morph 先于 skinning 施加，属实现细节，P4 再定）。
