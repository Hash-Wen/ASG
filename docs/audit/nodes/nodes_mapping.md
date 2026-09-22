# nodes 域逐文件总清单（**第一轮草案** — 待逐族确认）

**基线**：VSG **1.1.16** / PLS **2026-09-15 工作区**（HEAD `857f22c`）。**图例**：✅ 已有 · ❌ 无。
**分类口径**：`README.md` §2（**A** 可直接搬 / **B** 须重写语义 / **C** 不进库；⚠️ `roadmap_v5.md` A.4 把
"不搬实现"那批也称"B 档"，字母含义不同，见该节）。
**族划分**（本轮建议，确认后定稿）：1 层次与变换 · 2 可见性/切换/LOD · 3 几何与绘制命令 · 4 批组 ·
5 状态/编译/插桩 · 6 分页瓦片（G4 相关）。

## 族 1 · 层次与变换

| VSG 文件 | 职责 | PLS 现状 | A/B/C | 依据 / 备注 |
|---|---|---|---|---|
| `Node` | 节点基类 | ✅ `nodes/node.h` | — 已实现 | 审计见 `reference/vsg_migration/03_nodes_mapping.md`「对照说明」 |
| `Group` | 子节点容器 | ✅ `nodes/group.h` | — 已实现 | 同上（命名整改 `add_child`/`children_` 已落地） |
| `MatrixTransform` | 矩阵变换节点 | ✅ `nodes/matrix_transform.h` | — 已实现 | ST 里程碑 |
| `Transform` | 变换节点（基类形态） | ❌ | **A** | `capability_plan.md` §1.2「变换族补全」；与 `MatrixTransform` 同族，搬时一并定"是否两类型并存" |
| `AbsoluteTransform` | 绝对变换（**不受父级影响**） | ❌ | **A** | 同上 + `backlog.md` 2026-09-09（Transform 族缺口，点名为遗留项） |
| `CoordinateFrame` | 坐标系框架 | ❌ | **A** | 同上 |

## 族 2 · 可见性 / 切换 / LOD / 剔除

| VSG 文件 | 职责 | PLS 现状 | A/B/C | 依据 / 备注 |
|---|---|---|---|---|
| `Switch` | 开关（按开关显示不同子树） | ❌ | **A** | `capability_plan.md` §1.2；与 `core` 的 `Mask`（**已存在但零使用**）联动评估 |
| `LOD` | 层次细节（按屏幕占比/距离选子节点） | ❌ | **A** | `capability_plan.md` §1.2；morph 另评估 |
| `CullGroup` | 显式剔除组（**声明式机制**） | ❌ | **A** | `capability_plan.md` §1.2；"声明式、非自动策略"口径已定 |
| `CullNode` | 显式剔除节点 | ❌ | **A** | 同上 |
| `RegionOfInterest` | 感兴趣区域 | ❌ | **A** | 同上 |
| `PagedLOD` | 分页 LOD | ❌ | **可缓** | MD8：**不由 G4-GIS 反推**；触发 = G4 分页瓦片立项 |
| `Layer` | 渲染层 | ❌ | **B** | 渲染队列/分层语义 ⇒ 须接 PLS 既有的收集与排序路径，不能照搬 |
| `DepthSorted` | 深度排序 bin | ❌ | **B** | 同上；且与**透明排序**（`audit/state` G-1/P1-2）是同一件事的两侧，须一并设计 |

## 族 3 · 几何与绘制命令

| VSG 文件 | 职责 | PLS 现状 | A/B/C | 依据 / 备注 |
|---|---|---|---|---|
| `Geometry` | 几何节点基类 | ✅ `nodes/geometry.h` | — 已实现 | **D4 决策**：已砍 Command 体系，改继承 `Node`（与 VSG 不同） |
| `VertexDraw` | 顶点绘制命令 | ❌ | **B** | 属 VSG **Command 体系**（D4 已砍）⇒ 语义须重写；`capability_plan.md` §1.2 的"几何表达收敛"正是此评估 |
| `VertexIndexDraw` | 顶点+索引绘制（VSG 几何核心） | ❌ | **B** | 同上 |
| `InstanceNode` | 实例节点 | ❌ | **A**（待评估细节） | `capability_plan.md` §1.5 实例化绘制为 **P2 计划项**；搬"节点"形态可行 |
| `InstanceDraw` | 实例绘制命令 | ❌ | **B** | 命令体系（同 `VertexDraw`）⇒ 实例化落地时与"节点形态"一并决定搬什么 |
| `InstanceDrawIndexed` | 索引实例绘制 | ❌ | **B** | 同上 |
| `Bin` | 渲染 bin | ❌ | **B** | 渲染队列语义（同 `Layer`） |

## 族 4 · 批组

| VSG 文件 | 职责 | PLS 现状 | A/B/C | 依据 / 备注 |
|---|---|---|---|---|
| `QuadGroup` | 四叉分组（同材质多网格合并） | ❌ | **B** | `capability_plan.md` §1.2「合并/批组几何」；须按 PLS 的收集/槽位形态重写（VSG 形态绑其命令体系） |

## 族 5 · 状态 / 编译 / 插桩（撞 v4 RenderPath 红线）

| VSG 文件 | 职责 | PLS 现状 | A/B/C | 依据 / 备注 |
|---|---|---|---|---|
| `StateGroup` | 状态组节点 | ❌ | **C**（A.4 称 B 档） | `roadmap_v5.md` A.4：**不搬实现**（绑 Vulkan 状态与管线语义，撞 v4 `RenderPath` 红线） |
| `Compilable` | 可编译节点基类（建 GPU 资源） | ❌ | **C**（A.4 称 B 档） | 同上 |
| `InstrumentationNode` | 插桩节点 | ❌ | **C**（A.4 称 B 档） | 同上 |

## 族 6 · 分页瓦片（G4 相关）

| VSG 文件 | 职责 | PLS 现状 | A/B/C | 依据 / 备注 |
|---|---|---|---|---|
| `TileDatabase` | 瓦片数据库 | ❌ | **可缓** | MD8 + `roadmap_v5.md` C.4：分页瓦片属 **G4-GIS**，**不反推** G2（触发 = G4 立项） |

## PLS 扩展（无 VSG 直接对应）

| PLS 文件 | 说明 | 来源 |
|---|---|---|
| `nodes/geometry_builder.h`（`create_box`）| VSG 的 `Builder` 在 `utils` 域；PLS 无 utils 域 ⇒ 落 nodes（对齐 `capability_plan.md` §1.2 的域标注） | 设计拆分（见 `03_nodes_mapping.md`「几何体生成器」节） |
| `nodes/compute_bounds.h`（`ComputeBounds`）| VSG 的 `ComputeBounds` 在 **`utils` 域 + `Inherit<ConstVisitor>` + 依赖 `ArrayState`/Command 体系**；PLS 无 utils 域、`ConstVisitor` 不派生 `Object`、`Geometry` 是纯数据叶子 ⇒ 落 **nodes**、为普通栈对象、直读 `vertex_array`/`indices`。**矩阵与顶点口径与渲染路径逐位同源**（`collect_draw_children` + `geometry_cache` 顶点烘焙） | 设计拆分（2026-09-16 落地；`planning/target_format_mapping.md` §11.6「缺 `ComputeBounds`」/ §15 落地顺序第 3 项 / **TF14**） |

## 汇总（第一轮计数）

| 分类 | 计数 | 文件 |
|---|---|---|
| 已实现 | **4** | Node / Group / MatrixTransform / Geometry（+ PLS 扩展 `geometry_builder` / `compute_bounds`） |
| **A** 可直接搬 | **9** | Transform / AbsoluteTransform / CoordinateFrame / Switch / LOD / CullGroup / CullNode / RegionOfInterest / InstanceNode（细节待评估） |
| **B** 须重写语义 | **8** | Layer / DepthSorted / VertexDraw / VertexIndexDraw / InstanceDraw / InstanceDrawIndexed / Bin / QuadGroup |
| **C** 不进库 | **3** | StateGroup / Compilable / InstrumentationNode |
| 可缓（G4 触发） | **2** | PagedLOD / TileDatabase |

**合计 26 = 已实现 4 + A 9 + B 8 + C 3 + 可缓 2** ✓（与 `03_nodes_mapping.md` 文件清单条数一致；定稿前逐族复核）。
