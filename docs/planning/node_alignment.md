# Node 对齐评估（B.2 —— 声明式可见性 / LOD / 变换族）

> **性质**：**评估页**（`roadmap_v8.md` B.2；评估 → 拍板 → 动手；本轮**不写代码**）。
> **上游**：`audit/nodes/nodes_todo_list.md` 族 1 / 族 2；`target_format_mapping.md` §2.3/§2.4/§2.5/§11.6/§11.9；
> `decisions.md` D90 / D93。
> **基线**：VSG 1.1.16 本地源码（`F:\03_WORKSPACE\Clion\.github_codes\VulkanSceneGraph`）；
> asg 2026-10-28 工作区。

## 1. 结论先行

| # | 项 | 结论 | 一句话理由 |
|---|---|---|---|
| L2-1a | `Switch`（per-child `Mask`） | **机制已有，不做专门节点** | asg 的 `Node::mask` + 遍历掩码门已能表达 per-child 开关 |
| L2-1b | `CullGroup` / `CullNode` | **不做** | 无「视锥剔除」消费者；`boundingVolume` 机制已就位 |
| L2-1c | `RegionOfInterest` | **不做** | 数据节点（points），asg 零消费者 |
| L2-2 | `LOD` | **暂缓** | 选择**策略**属消费方；无大场景 / 分页消费者；glTF 2.1 无落点 |
| L2-3 | 变换族（`Transform`/`AbsoluteTransform`/`CoordinateFrame`） | **收敛**（只用 `MatrixTransform`） | 仅一个派生时基类无价值（预防性抽象）；无 HUD / 天文消费者 |

## 2. 现状对照（VSG 语义已逐份源码核实）

| VSG 类型 | VSG 语义（源码） | asg 现状 |
|---|---|---|
| `Transform` | `Inherit<Group, Transform>` **纯虚基类**，`transform(mv)` + `subgraphRequiresLocalFrustum` | ❌ 无（`MatrixTransform` 直接 `Inherit<Group, …>`） |
| `MatrixTransform` | `Transform` 派生，`dmat4 matrix`，`transform(mv) = mv * matrix` | ✅ 有（但直接继承 `Group`，无基类） |
| `AbsoluteTransform` | `Transform` 派生，`matrix`，`transform(mv) = matrix`（**忽略父级**） | ❌ 无 |
| `CoordinateFrame` | `Transform` 派生，`name` + `origin(dvec3)` + `rotation(dquat)`（天文大坐标） | ❌ 无 |
| `Switch` | `Inherit<Node, Switch>`，`children = [{Mask mask, Node}]`，遍历按 `(traversalMask & (overrideMask \| child.mask)) != 0` 决定 | ✅ **机制等价**（`Node::mask` + `Inherit::accept` 掩码门）；❌ 无便捷封装 |
| `LOD` | `Inherit<Node, LOD>`，`dsphere bound` + `children = [{minimumScreenHeightRatio, Node}]`，按屏幕高度比选**至多一个**子节点 | ❌ 无 |
| `CullGroup` | `Inherit<Group, CullGroup>`，`dsphere bound`（视锥剔除多个子节点） | ❌ 无 |
| `CullNode` | `Inherit<Node, CullNode>`，`dsphere bound` + 单 `child` | ❌ 无 |
| `RegionOfInterest` | `Inherit<Node, RegionOfInterest>`，`Mask` + `name` + `vector<dvec3> points`（**数据节点**，供应用/算法） | ❌ 无 |

## 3. L2-1 声明式可见性

### 3.1 `Switch` —— 机制已有，不做专门节点

**关键洞察**：VSG 的 `Switch` 本质 = **每个子节点带一个 `Mask`**，遍历时按位决定显隐。而 asg 的
`Node::mask`（64 位）+ `Inherit::accept` 的**单点掩码门**（`core/inherit.h`）已经能做到同一件事：

- 子节点 A 的 `mask` 置 bit1、B 置 bit2；`traversal_mask = bit1` ⇒ 只访问 A，`= bit2` ⇒ 只访问 B。
- 这就是 `Switch` 的「多选一」语义，**零新增节点类型**。

⇒ **结论：`Switch` 不单独做**。asg 已有机制；VSG 的便捷 API（`setSingleChildOn(index)` 等）属"糖"，
无真实消费者前不补（`AGENTS.md` §1.2「不做预防性抽象」）。

**glTF 落点**：`KHR_node_visibility.visible`（**per-node**，C43 已落地）能表达"某个 node 显/隐"；
per-child 掩码位**无标准落点**（`target_format_mapping.md` §11.9 已注明"其余 63 位不落盘"）⇒ 不落盘，或
必要时编 `extras.asg.mask`（无消费者前不做）。

### 3.2 `CullGroup` / `CullNode` —— 不做

- VSG 语义 = 用 `dsphere bound` 做**视锥剔除**（CullGroup 多子 / CullNode 单子）。
- asg 的 `boundingVolume`（`ComputeBounds` + glTF 2.1 `boundingVolume`）已提供**机制**，但 **backend 渲染遍历
  目前不做视锥剔除**（无剔除消费方）。
- glTF 2.1 里"显式剔除节点"**无标准落点**（`boundingVolume` 是包围体，不是剔除开关）。

⇒ **不做**（`AGENTS.md` §1.2「无消费者不补」）。**触发**：backend 真的引入视锥剔除时，用既有
`boundingVolume` 机制即可，无需 `CullGroup`/`CullNode` 这类专用节点。

### 3.3 `RegionOfInterest` —— 不做

- VSG 语义 = 带 `Mask` + `name` + `vector<dvec3> points` 的**数据节点**，供应用/算法取"感兴趣区域"。
- asg 无任何"算法/应用消费 ROI"的场景；glTF 2.1 **无标准落点**（只能 `extras`）。

⇒ **不做**。**触发**：出现"按区域查询/裁剪"的真实算法需求时，可落 `extras.asg.roi`（`points` 数组）。

## 4. L2-2 `LOD` —— 暂缓

**VSG 语义（源码）**：`dsphere bound` + 每子节点 `minimumScreenHeightRatio`；culling 时按 `bound` 球在屏幕
上的高度比 ≥ 阈值选子节点，**最多遍历一个**（children 按分辨率从高到低排）。

**glTF 2.1 落点**：
- **明确不在核心**（`target_format_mapping.md` §2.5：官方口径 LOD / paging / streaming 是"复杂场景之上的
  未来能力"，已由 3D Tiles 验证）；`MSFT_lod` 是 **Vendor 扩展**（asg 未做）。
- 2.1 只给了 LOD 依赖的 `boundingVolume`（机制），**选择语义不在格式内**。

⇒ **结论：暂缓**，两条理由叠加：
1. **策略 vs 机制**：项目口径"库给机制、策略属消费方"（`AGENTS.md` §1）。LOD 的**阈值/层序/选择规则**是策略；
   但 `LOD` 节点本身（bound 球 + 屏幕高度比）是可复用**机制**。若做，形态 = `LOD` 节点（机制）+ 消费方给阈值。
2. **无消费者**：asg 目前没有大场景 / 分页 / 瓦片，`boundingVolume` 也还**无消费者**（§11.6 已注明）。

若将来做，**渲染侧成本**是主要风险：LOD 需要每帧算 bound 球的屏幕高度比 + 视锥，这是 backend 遍历的新逻辑。

## 5. L2-3 变换族 —— 收敛（不加 `Transform` 基类）

**现状**：asg 的 `MatrixTransform` 直接 `Inherit<Group, MatrixTransform>`（无 `Transform` 基类）。

**决策：是否引入 `Transform` 基类？—— 暂不引入。**

| 方案 | 形态 | 评价 |
|---|---|---|
| **并存**（引入 `Transform` 基类） | `Transform`（纯虚 `transform(mv)`）+ `MatrixTransform`/`AbsoluteTransform`/`CoordinateFrame` 派生 | 只有 `MatrixTransform` 一个派生时，基类**无额外价值**（纯虚接口只有一个实现）⇒ **预防性抽象**，违背 `AGENTS.md` §1.2 |
| **收敛**（现状） | 只用 `MatrixTransform` | 最简；`backend` 直接读 `matrix` 累乘，无需虚调用 |

**`AbsoluteTransform` / `CoordinateFrame` 的消费者**：
- `AbsoluteTransform`（绝对变换，忽略父级）的典型用途 = HUD / 天空盒 / 固定屏幕元素 —— asg 无此场景。
- `CoordinateFrame`（`origin` + `rotation`，天文大坐标）的典型用途 = GIS / 天文 —— asg 无此场景。

⇒ **结论：收敛，不加 `Transform` 基类、不加 `AbsoluteTransform`/`CoordinateFrame`。**

**若将来要做**（触发条件见 §7）：正确形态 = 引入 `Transform` 基类（`transform(mv)` 纯虚）+ 把
`MatrixTransform` 改为 `Inherit<Transform, MatrixTransform>`，同时 backend 的 `scene_collect` 从"直接读
`matrix` 累乘"改为"调 `transform(mv)`"。这是一次**架构改造**，不是"加个类"。

## 6. 融合三问（`roadmap_v8.md` §C 验收口径）

对**本轮结论"不做/暂缓"的项**，仍需回答"若做，三问怎么答"，避免将来重新走一遍：

| 项 | ① asg 侧怎么表达 | ② glTF 侧怎么落 | ③ 往返判据 |
|---|---|---|---|
| Switch | `Node::mask`（已有） | `KHR_node_visibility.visible`（per-node）；per-child 位无标准 | 官方校验器 + visible 往返（C43 已有） |
| LOD | `LOD` 节点（bound + 阈值）**若做** | **无标准**（2.1 不含 LOD）⇒ `extras.asg.lod` | extras 往返（若做） |
| CullGroup/CullNode | 无需专用节点（`boundingVolume` 足够） | `boundingVolume`（机制） | 派生字段不读回 |
| RegionOfInterest | `RegionOfInterest` 节点**若做** | **无标准** ⇒ `extras.asg.roi` | extras 往返（若做） |
| Transform 族 | `Transform` 基类**若做** | `matrix` / TRS（核心，已有） | 往返已有（R3） |

## 7. 触发条件（回到"评估 → 动手"）

| 项 | 触发条件 |
|---|---|
| Switch 便捷 API | 出现"per-child 开关"的真实需求（多套配置切换 / 变体选择），且 `Node::mask` 直用太啰嗦 |
| CullGroup/CullNode | backend 真正引入**视锥剔除**（届时用 `boundingVolume`，未必需要专用节点） |
| LOD | 出现**大场景 / 分页 / 瓦片**消费者（与 `PagedLOD`/`External` 同批） |
| RegionOfInterest | 出现"按区域查询 / 裁剪"的算法需求 |
| Transform 族 | 出现 **HUD / 天空盒 / 固定屏幕元素**（`AbsoluteTransform`）或 **GIS / 天文大坐标**（`CoordinateFrame`）需求 |

## 8. 与既有决策的关系

- **不碰 T1 冻结契约**：以上全部是 nodes 域 / 遍历层改动，与 shader ABI（D82/T1）无关。
- **`KHR_node_visibility` 已落地（C43）**：per-node 可见性已有标准落点，`Switch` 的"多选一"用掩码位即可，
  无需新扩展。
- **`boundingVolume` 已落地但零消费者**（§11.6）：CullGroup/CullNode 与 LOD 都依赖它，但**机制就位 ≠ 该补节点**
  —— 谁先出现消费方，谁才排期。
