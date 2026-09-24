# nodes 域待办清单（**第一轮草案** — 待逐族确认后定稿）

**基线**：VSG 1.1.16 / asg 2026-09-15 工作区（HEAD `857f22c`）。
**优先级口径**（同 `audit/core/README.md` §6）：**P0** 正确性/缺项/隐患 · **P1** 一致性/规范 · **P2** 优化/现代化。
**状态**：⬜ 未排期（本轮只登记分类草案，未动手）。
**来源**：`nodes_mapping.md` 第一轮分类 + `roadmap_v5.md` MD7/MD8/A.4 + `planning/capability_plan.md` §1.2/§1.5。

## 待办（草案）

### 族 1 · 层次与变换（A 档，形态最纯，风险最低）
- **P1-1 变换族补全**：`Transform` / `AbsoluteTransform` / `CoordinateFrame` 三件。
  依据：`capability_plan.md` §1.2（计划项）+ `backlog.md` 2026-09-09（点名的遗留缺口）。
  待定：与既有 `MatrixTransform` 的**并存关系**（是否两类型并用 / 是否收敛）——**动手前先定**。
- **P2-1** `Group` 的 `set_child/get_child/remove_child`、模板迭代器构造（现标"暂缓"，见
  `03_nodes_mapping.md`）——出现消费者再补。

### 族 2 · 可见性 / 切换 / LOD / 剔除（A 档为主）
- **P1-2 声明式可见性机制**：`Switch` + `CullGroup` / `CullNode` / `RegionOfInterest`，并与 `core` 的
  `Mask`（**已存在、零使用**）联动定"剪枝机制"口径（`capability_plan.md` §1.2 三条合并考虑）。
- **P1-3 LOD**：按屏幕占比/距离选子节点；morph 另评估。
- **P2-2 `Layer` / `DepthSorted`（B 档）**：与 **透明排序**（`audit/state/state_todo_list.md` P1-2）**同一件事
  的两侧** ⇒ **必须合并设计**，不得各做一套（否则两套排序语义共存）。
- **可缓**：`PagedLOD` —— 触发 = G4 分页瓦片立项（MD8：不由 G4 反推）。

### 族 3/4 · 几何表达与批组（B 档为主，须先出方案）
- **P1-4 几何表达收敛评估**（`VertexDraw` / `VertexIndexDraw`）：D4 已砍 VSG 的 Command 体系 ⇒
  这三个文件**不能照搬**；`capability_plan.md` §1.2 已把"独立顶点/索引绘制与现有 `Geometry` 分离数组的
  并存或收敛"列为**评估项** ⇒ **本条的产出是"评估结论"，不是代码**。
- **P2-3 实例化绘制**（`InstanceNode` A + `InstanceDraw`/`InstanceDrawIndexed` B）：
  `capability_plan.md` §1.5 列 **P2**；落地方案须回答"搬节点形态 + 用什么提交路径"（VSG 的命令体系不可用）。
- **P2-4 批组合并**（`QuadGroup` B）：§1.2「合并/批组几何（同材质多网格一次提交）」⇒ 与槽位通道/实例化
  同批设计（`backlog.md` 2026-09-12 P2 第 8 项相邻）。

### 族 5 · 状态 / 编译 / 插桩
- **已关闭（记录即关闭，不排期）**：`StateGroup` / `Compilable` / `InstrumentationNode` = **C 档**
  （`roadmap_v5.md` A.4 明确不搬实现，撞 v4 `RenderPath` 红线）。

### 族 6 · 分页瓦片
- **可缓**：`TileDatabase` —— 触发 = G4 立项。

## 跨域依赖（做 nodes 时必须一起看）

| 依赖 | 位置 | 关系 |
|---|---|---|
| `Mask` 已存在零使用 | `core`（`include/asg/core/mask.h`） | 族 2 的剪枝机制要用它 ⇒ 属"消费者出现"的典型 |
| 透明排序 / 渲染队列 | `audit/state/state_todo_list.md` **P1-2** | 与 `Layer`/`DepthSorted` 是同一设计的两侧 |
| 实例化提交路径 | `audit/backend`（待建）+ `backlog.md` 2026-09-12 P2 第 8 项 | `InstanceNode` 落地依赖它 |
| 许可合规 **P-c** | `roadmap_v5.md` B 节 | **第一次搬之前**先定"逐文件标注来源 + 保留 VSG 版权声明"的模板（MIT 要求，漏了即违规） |

## 关闭机制

同 `audit/core/README.md` §5：实施后回填 `[✅ <date> 已实施]` / `[❌ 评估后保留]`，不改优先级标题；
关闭依据 = `nodes_different.md` 对应条目处置更新 + `nodes_mapping.md` 对应行同步。

> ⚠️ 本清单是**第一轮草案**：族划分与 A/B/C 分类**需逐族与用户确认后才定稿**；确认前**不得据此排期开工**。
