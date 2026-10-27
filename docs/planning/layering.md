# V7.3 分层 / 多 bin 渲染队列 + 透明排序合并 —— 评估页

> **状态**：评估（2026-10-22）｜**待拍板 `L1`~`L4`**｜不碰 PSO、不碰 shader 契约（见 §4）
> **来源**：`roadmap_v7.md` V7.3 + `audit/state` P1-2（透明排序）+ `alpha_blending.md` §7 的"不做"边界

---

## 1. 现状（已逐行核对）

| 环节 | 现状 | 证据 |
|---|---|---|
| 收集 | `collect_draw_items()` 手工递归 `MatrixTransform` 累乘世界矩阵，叶子 push | `scene_collect.h-235, 249-254` |
| 容器 | `RecordTraversal::record()` 内**栈上** `std::vector<DrawGeometry>`（本帧生命周期） | `record_traversal.cpp-222` |
| 排序 | **只有一处**：`sort_transparent_to_back()` —— 先 `stable_partition`（是否 alpha blend），透明段再按**到相机距离**远→近 `stable_sort` | `record_traversal.cpp-90` |
| 不透明段 | **完全不排序**（保持收集顺序 = 场景图遍历序） | 同上 |
| 按材质/PSO 排序 | **没有** | 全仓无相关 sort |
| 批处理 | **没有**；SRB 逐 draw `CommitShaderResources`，只有"相邻同 PSO 不重复 Set"的最小合并 | `modern_path.cpp-891, 918` |
| 透明 | 不是双 pass，仍是**一条线性列表**（透明排尾部）+ per-draw PSO 变体 | `modern_path.cpp-820` |
| 槽缓冲 | 每 256 draw 写一块（64KB = D3D11 上限），块内只改动态偏移 | `draw_item_slots.cpp-23, 119-129` |

**结论**：当前"透明正确"只靠"排到尾部 + 远→近"，**不透明段没有任何空间/状态一致性保证，也没有性能优化**。

---

## 2. 目标（分三档，逐档独立可交付）

| 档 | 内容 | 价值 | 成本 |
|---|---|---|---|
| **A（层标签 + 分桶）** | 绘制项带 `layer` 标签 → 按层分桶 → 逐桶独立遍历 | 支撑"先地面后物体""UI/叠加层最后"等**正确性**诉求；也是后续多 bin/并行提交的骨架 | 小（纯 CPU） |
| **B（桶内不透明排序）** | 桶内不透明按 **PSO → 材质 SRB → 距离** 排序，减少状态切换 | **性能**：实测开关次数是唯一可量化指标 | 小~中 |
| **C（透明与分层合并）** | 透明排序键加入层号（先层后距离），并保证桶不跨 worker 切块 | 修正"分层后透明顺序被破坏"的隐患 | 中（动并行切块） |

> 与 `alpha_blending.md` §7 的边界一致：**不做**顺序无关透明（OIT）、不做材质级透明策略。

---

## 3. 关键设计约束（本次调研发现的硬点）

1. **槽号 = 路径局部 draw 序号**：`draw_item()` 取 `items[first + k]` 与 `slot_data[first + k]`
   （`modern_path.cpp-527`）⇒ 任何重排必须让 **`DrawGeometry` 与 `DrawItemData` 同步置换**，
   否则"世界矩阵配错几何"（这类错**四端会一致地错**，对拍发现不了）。
   **✅ 规避方式（照 DG）**：**不重排原容器**，只排一个 `order[]` 索引数组，绘制时统一用
   `items[order[k]]` / `slot_data[order[k]]` ⇒ 结构上不可能错配。

1b. **每桶自带排序方向**（照 VSG 的 `SortOrder`）：不透明桶按状态升序、透明桶按距离降序 —— 同一套代码。
2. **并行按连续区间切块**（`modern_path.cpp-998`）⇒ 分桶后必须**按桶边界切**，否则透明顺序被破坏。
3. **`DrawItem` 槽已满**：payload = 256B = 16×16B，最后一块顶到边界（`draw_item.h-110`）；
   仅剩 spare 分量 `g_surface.zw`、`g_gl_slices.w` 三个 float。
4. **并行 worker 提交顺序** = 命令表顺序 ⇒ 桶的先后必须与提交顺序一致（不能靠"桶号小先交"自行成立）。

---

## 4. 契约影响：**A 档零成本**（这是本页最重要的结论）

| 方案 | 需要动什么 | 结论 |
|---|---|---|
| **层标签只在 CPU 侧分桶**（不送 shader） | 只加 `DrawGeometry` 一个字段 | ✅ **不碰 `DrawItem` / 6 份 cbuffer / T1 ABI / `shader_contract.md`** |
| 层标签送进 shader（如"层内自发光/遮罩"） | `draw_item.h` 偏移 + `pack_draw_item` + **6 份** `cbuffer DrawItem` 声明 + 契约文档 | ❌ 会破 256B，须先复用 spare 或另开通道 |

⇒ **本页只做 A/B/C 三档，全部限定在 CPU 侧**；送 shader 的需求单独立项。

---

## 4.5 主流对照（**已读源码**，本页设计据此校正）

### VSG（VulkanSceneGraph）

| 机制 | 实现 |
|---|---|
| 分桶 | `vsg::Bin` 节点：`int32_t binNumber` + `SortOrder`（`ASCENDING`/`DESCENDING`），`include/vsg/nodes/Bin.h-37` |
| 桶内排序键 | **单个 `float`**：`_binElements.emplace_back((float)value, index)`，`src/vsg/nodes/Bin.cpp` |
| 排序时机 | 桶 `traverse` 时按 `sortOrder` 选升/降序 `std::sort`（`Bin.cpp-120`）⇒ **逐桶独立排序，天然可并行** |
| 结论 | **"桶号（数据/场景图声明）+ 桶内 float 键 + 每桶排序方向"** —— 与"层标签 + 桶内排序"同构 |

### DG（Hydrogent 渲染器，`HnRenderPass.cpp`）

| 机制 | 实现 |
|---|---|
| 不透明排序 | **比较器链**：`pPSO → pMaterial->GetSRB() → pMaterial → entityID`，`HnRenderPass.cpp-1185` |
| 索引不重排 | 排的是 `m_RenderOrder`（索引数组），`m_DrawList` 原序不动（`:1153-1156`） |
| 结论 | **"状态优先"的批处理排序** —— 正是本页 B 档要的东西 |

### 对本页设计的校正

1. **排序对象用"索引数组"，不重排原容器**（DG 做法）⇒ 直接消掉 §3.1 的
   "`items` 与 `slot_data` 错配"风险：排 `order[]`，绘制时 `items[order[k]]`，两边取同一索引。
2. **每个桶带自己的排序方向**（VSG 的 `SortOrder`）⇒ 不透明桶按状态升序、透明桶按距离**降序**，一个机制两用。
3. **桶号由场景/视图声明**（VSG 是场景图里的 `Bin` 节点）⇒ 我们对应 **L1-a `Geometry::layer`**，属数据而非策略，符合主流。

## 5. 层标签从哪来（**待拍板 `L1`**）

| 选项 | 说明 | 优点 | 代价 |
|---|---|---|---|
| **L1-a：`Geometry` 字段**（`layer` 默认 0） | 作者在数据里指定 | 表达力最强；glTF `extras` 可映射 | 动 `state/geometry.h` + 场景构建 + 可能动序列化 |
| **L1-b：`View` 级"层表"**（把某些材质/节点归到某层） | 运行时策略，不改资产 | 不动 state 层；示例可立即演示 | "机制给机制"口径下更像"策略"，需确认是否越界 |
| **L1-c：只按 `Material` 派生**（如 `alpha_mode` + `blend` ⇒ 层） | 零新增数据 | 最省 | 表达力弱，等于现在的透明分区 |

**我的建议**：**L1-a**（`Geometry::layer`，默认 0），理由：本仓一贯"机制给机制"，层号属于**数据**而非策略；
且默认 0 ⇒ 现有全部场景行为不变（可先落地骨架，后续再让示例用起来）。

## 6. 判据（**待拍板 `L2`**）

现有 `gpu_alpha_*` 只保证"透明度正确"，**对顺序本身没有机器断言**
（`CMakeLists.txt:524-525` 已明说"顺序错时四端会同错，对拍发现不了"）。

| 选项 | 做法 | 评价 |
|---|---|---|
| **L2-a：提交序列探针** | `scene_diff --dump-draw-order`（打印每 draw 的 `layer / pso / srb / 深度`），门禁断言"层号单调不减""同桶内透明远→近" | ✅ 机器可判、零视觉基准、直接测"分桶是否生效" |
| L2-b：CPU 参考色 | 写一个参考光栅器算期望像素 | 成本极高（backlog 已记） |
| L2-c：只靠肉眼 | 现状 | ❌ 不接受 |

**我的建议**：**L2-a**（先有序列断言，再谈像素）。

## 7. 分批落地（**待拍板 `L3`/`L4`**）

| 批 | 内容 | 判据 |
|---|---|---|
| **1** | `Geometry::layer` + `DrawGeometry` 带上层号 + 按层 `stable_partition`（**不排序**，仅分桶）+ `--dump-draw-order` | 现网画面**逐像素不变**（层号全 0 ⇒ 顺序同现状）+ 探针显示层号单调 |
| **2** | 桶内不透明按 `PSO → SRB` 排序（`stable_sort`，同键保持原序） | 画面不变 + 探针显示状态切换次数下降（记录 before/after） |
| **3** | 透明排序键 = (层, 距离)；并行切块按桶边界 | `gpu_alpha_*` 全绿 + 探针显示跨桶不交错 |

**L4（可选）**：是否顺带做"分桶并行"（多 bin 独立提交），或先只做顺序正确性。

---

## 8. 风险清单

| 风险 | 说明 | 缓解 |
|---|---|---|
| 重排导致 `items` 与 `slot_data` 错配 | 见 §3.1 | 分桶/排序**只在一处**做，且两者用同一置换 |
| 并行切块破坏透明顺序 | 见 §3.2 | 切块按桶边界；先落地单线程路径再开并行 |
| 层号进序列化 | 若选 L1-a 且资产要携带 | 先只做运行时字段，序列化另议 |
| 无机器判据 ⇒ 回归不可见 | 见 §6 | 第 1 批就必须带 `--dump-draw-order` |

---

## 9. 待拍板汇总

| # | 问题 | 建议 |
|---|---|---|
| **L1** | 层标签来源 | **L1-a**：`Geometry::layer`（默认 0） |
| **L2** | 判据 | **L2-a**：`--dump-draw-order` + 顺序断言门禁 |
| **L3** | 三批顺序 | 按 §7（1→2→3），每批单独提交/单独验 |
| **L4** | 是否做分桶并行 | **不做**（理由见 §10） |

---

## 10. L4「分桶并行提交」—— 决策：**不做**（2026-10-22）

### 主流对照（已读源码）

| 引擎 | bin 是否并行 | 并行单位 |
|---|---|---|
| **VSG** | ❌ **串行**：`record_traversal.cpp` 就是 `for (auto& bin : bins)` | **CommandGraph（视图/窗口）**：`Viewer.cpp/761` 主图 `run_primary` + 其余图 `run_secondary` 并行**录制**，提交仍按序 |
| **DG** | 无 bin 概念 | 应用侧自定（deferred context 分块） |
| **本仓现状** | 串行（一条线性列表） | 按**连续区间**切给 worker（`modern_path.cpp-998`），提交顺序 = worker 顺序 ⇒ 全局序**天然正确** |

⇒ **"按 bin 并行"不是主流**；主流是"按视图/命令图并行，bin 只作排序单位"。

### 收益 / 风险

| 收益 | 现实评估 |
|---|---|
| 负载均衡更细 | 现在按区间切**已均衡**，≈0 |
| 状态局部性 | 未测量，无法证明 |
| 为"层间 barrier / 层独立 pass"铺路 | 真价值，但**当前无消费者**（本仓口径：无消费者不补） |

| 风险 | 后果 |
|---|---|
| 提交顺序不再免费 | 顺序错时**四端一致地错**，像素门禁抓不到 |
| 透明层被切散 | bin 内必须严格远→近 |
| deferred context 数量随 bin 增长 | 开销可能抵消收益 |

### 结论

**不做。** 第 1/2 批已经拿到"顺序正确 + 状态聚簇"；L4 收益未测量、风险确定，且与主流方向不一致。

### 将来若要做，前置条件

1. 先量化：`record` 占帧时间比例（`ASG_BENCH`）+ PSO/SRB 切换次数；
2. `gpu_draw_order` 扩展"跨 bin 不交错"的机器断言；
3. **按视图/命令图并行**（VSG 的做法），而不是按 bin；bin 只作排序单位。

---

## 11. HUD / 层间清深度 —— 决策：**不做，留给独立视图**

**结论**：不给 bin 加"清深度 / 关光照 / 正交"之类的开关。

**理由（主流对照）**：
- OSG 的 HUD 配方是 **独立 osg::Camera 子图**：ABSOLUTE_RF + setClearMask(GL_DEPTH_BUFFER_BIT) +
  POST_RENDER + ortho2D（examples/osgdeferred/osgdeferred.cpp 的 createHUDCamera）。
  注意 OSG **没有** HUDCamera 类，那只是示例里的一个辅助函数。
- VSG 同理：HUD 属于**独立 CommandGraph**（Viewer.cpp/761 的 primary/secondary 图），
  与 bin 无关。
- ⇒ **HUD 是"渲染趟 / 视图"层面的东西，不是"排序"层面的**。塞进 bin 会把两个概念耦合。

**将来要做时**：按"多趟渲染"立项（第二视图 + 独立相机 + 独立清深度），
本页的 bin 只负责**同一趟内的顺序**，不承担视图编排。