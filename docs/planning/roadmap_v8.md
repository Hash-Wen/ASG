# ASG 路线图 v8：node 域对齐 × glTF 2.1 结构（候选清单，草案）

> **立项**：2026-10-27（V7 收官后）。**性质**：候选清单，**未排期**。
> **方向（用户拍板）**：node 域从**两个面**补齐 —— ① VSG 特有 node 还没对齐的（如 `PagedLOD`）；
> ② glTF 2.1 新增结构还没实现的（如内置 `shapes`：box/sphere/…）。**两者必须融合**：
> **每新增一个 asset，都得同时回答"它在 glTF 里怎么落"**。
>
> **口径不变**：机制给机制、不给策略（无消费者不补）；**评估 → 拍板 → 动手**；
> 门禁 = 判据。上游依据：`nodes_todo_list.md`（草案）、`target_format_mapping.md` §11、
> `backlog.md` 2026-10-19（分层/场景数据库）。

## A. 两条主线（用户明确）

| 面 | 内容 | 对应 glTF 2.1 落点（`target_format_mapping.md` §11） |
|---|---|---|
| **一 · VSG node 对齐** | `PagedLOD`、`Switch`/`CullGroup`/`CullNode`/`RegionOfInterest`、`LOD`、变换族（`Transform`/`AbsoluteTransform`/`CoordinateFrame`） | §11.1 External Assets、§11.9 `KHR_node_visibility`、LOD 无标准对应 |
| **二 · glTF 2.1 结构实现** | 内置 `shapes`（box/sphere/capsule/cylinder/plane）、External Assets、`files` 打包 | §11.5 Shapes、§11.1/§11.2/§11.3 |

## B. 候选清单（按依赖分层，未排期）

### B.1 Layer 1 —— 内置形状 `Shapes` 补全（**可先开工，融合最直观**）

| # | 项 | 现状 | 融合要点 |
|---|---|---|---|
| L1-1 | `create_sphere` → `shapes[] sphere` | ❌ 无（`geometry_builder` 只有 `create_box`） | 顶点 + `shapes[]` 引用 + 往返判据 |
| L1-2 | `create_capsule` → `shapes[] capsule` | ❌ 无 | 同上 |
| L1-3 | `create_cylinder` → `shapes[] cylinder` | ❌ 无 | 同上 |
| L1-4 | `create_plane` → `shapes[] plane` | ❌ 无 | 同上 |

> 基准：`create_box` → `shapes[] box` 已落地（`build_box_shape`，按尺寸三元组去重）。
> **动手前先搞清 box 是"靠什么被识别成 shape 而非普通 mesh"**（节点类型标记？还是尺寸去重旁路？），
> 这决定 `create_sphere` 等怎么接同一机制。

### B.2 Layer 2 —— 声明式可见性 / LOD 的 glTF 落点（**先出评估页，不是代码**）

| # | 项 | 现状 | 评估要回答 |
|---|---|---|---|
| L2-1 | `Switch`/`CullGroup`/`CullNode`/`RegionOfInterest` | ⬜ 未做；`KHR_node_visibility` visible 位 ✅ 已落地（C43） | "多选一/按距离选/区域"在 2.1 里**无标准对应** ⇒ 落 `extras` 还是"不做"？ |
| L2-2 | `LOD` | ⬜ 未做 | glTF 无直接对应（`MSFT_lod` 是扩展）⇒ 同上评估 |
| L2-3 | 变换族（`Transform`/`AbsoluteTransform`/`CoordinateFrame`） | ⬜ 未做 | **先定"与 `MatrixTransform` 并存还是收敛"**（架构决策，产出评估结论） |

### B.3 Layer 3 —— External Assets / `PagedLOD`（**最硬，推迟到有消费者**）

| # | 项 | 现状 | 为何推迟 |
|---|---|---|---|
| L3-1 | `PagedLOD` → 2.1 External Assets（声明式引用 + 实例化 + 延迟加载） | ⬜ 未做 | §11.3 警告：2.1 `files` 数组 + 引用 与 asg `External` 现有"双文件往返"**形态不一致**，落地可能**重写**，且 `External` 目前**零消费者** |
| L3-2 | `files` 打包（虚拟文件系统） | ⬜ 未做 | 同上，属分发形态 |

### B.4 其余 V8 候选（本次方向之外，仅登记）

| 项 | 出处 |
|---|---|
| 场景数据库（OSGB 组织形式）——与 L3 的 `PagedLOD`/分页 VFS **强相关**，评估页待出 | `roadmap_v7.md` §B.4、`backlog.md` 2026-10-19 |
| V7 收尾 4 项（README quickstart / UBSAN·TSAN / glTF R5 / 托管 CI） | `roadmap_v7.md` §F |
| glTF 2.1 材质 clearcoat/ior/specular | `target_format_mapping.md` §11.10、`state_todo_list.md` P2-2 |

## C. 融合原则（**验收口径，写死**）

每新增一个 node / asset / 形状，必须**同时回答三问**，缺一即"没做完"：

1. **asg 侧怎么表达**（哪个类 / 哪个 `create_*` / 数据放哪）；
2. **glTF 侧怎么落**（`Native` 档标准字段 / `extras` / 明确"不做"并写理由）；
3. **往返判据**（读→写→读逐字段相等，或官方校验器，或明确"派生字段不落盘"）。

## D. 依赖与前置

- L1 依赖：`build_box_shape` 的识别机制（先查清）；`create_*` 的顶点生成（`geometry_builder`）。
- L2 依赖：L2-3 的架构决策先行（变换族并存/收敛）；L2-1/L2-2 与 `audit/state` 透明排序**合并设计**（`Layer`/`DepthSorted` 是同一件事的两侧）。
- L3 依赖：真正出现"跨文件 / 延迟加载"消费者；`External` 形态重写评估（§11.3）。
