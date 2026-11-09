# Mesh 层与 Shape 拆分 —— 树结构对齐 glTF 2.1（已实现）

**日期**：2026-10-31（定稿）→ **2026-11-01（已实现）** ｜ **性质**：架构设计 + 已落地
**决策登记**：`decisions.md` **D110** ｜ **变更日志**：`CHANGELOG.md` **v8 C5**
**验收**：全量 **213 用例 / 15596 断言**通过（`[nodes]` 165 / `[io]` 2284 / `[core]` 669）；`asg_data_bridge` 编译通过。

---

## 1. 问题定位

asg 树结构沿用 VSG 思路（`Shape : Geometry`，几何优先），**没跟上 glTF 2.1 目标**（`shape` 是包围体参数、不是渲染几何）。两个具体症状：

1. **Shape 混淆**：`Shape : Inherit<Geometry, Shape>`（`shape.h:42`）——shape 既是"参数"又是"可渲染几何"，而 glTF 2.1 的 `shapes[]` 是**纯参数包围体**（只服务 `boundingVolume`，node 无 shape 字段）；
2. **无"物体"层**：多材质物体（OBJ/glTF 多 primitive）读入后被**按材质拆散**成多个 `Geometry` 挂 `Group`（`data_bridge/model.cpp:163` 扁平遍历 `aiMesh`），丢了"这是同一个物体"的概念——用户实测痛点。

## 2. 现状继承树

```
Object → Asset → Node
  ├── Group → MatrixTransform / LOD → PagedLOD / InstancingNode / View / AnimationGroup
  ├── Geometry → Shape → BoxShape/SphereShape/CapsuleShape/CylinderShape/PlaneShape
  ├── Light（Ambient/Directional/Point/Spot）
  └── Camera
```

关键事实（已核实）：`Node : Inherit<Asset, Node>`（node.h:41）；`Geometry : Inherit<Node, Geometry>`（geometry.h:33）；`Shape : Inherit<Geometry, Shape>`（shape.h:42）。

## 3. 多方对照（市场惯例）

| | 物体层 | 材质部分层 | 几何是否 Node |
|---|---|---|---|
| OSG | ❌ 无（Geode 散） | `Drawable`(Geometry) + StateSet | `Drawable : Node` ✅ |
| VSG | ❌ 无（散） | `Geometry`(Command) + StateGroup | `Command : Compilable : Node` ✅ |
| **Unity** | ✅ `Mesh` | `submesh`（索引区间 + material） | — |
| **UE** | ✅ `StaticMesh` | `material section`（slot） | — |
| **Godot** | ✅ `Mesh` | `surface`（独立 array + material） | — |
| **glTF** | ✅ `mesh` | `primitive`（独立 accessor + material） | — |
| **assimp** | ✅ `aiNode`（mMeshes[]） | `aiMesh`（mMaterialIndex） | — |

**结论**：
- **OSG/VSG 是"散开派"**（历史包袱，无物体层，多材质物体被拆散）；
- **Unity/UE/Godot/glTF/assimp 是"聚合派"**（都有物体层，材质部分聚合在一个物体里）——现代主流。
- **OSG/VSG 的 `Geometry` 归根结底也是 `Node` 子类**（`Drawable : Node`、`Command : Compilable : Node`），所以 asg 的 `Geometry : Node` **不偏离惯例**，保持。

## 4. 核心决策（4 条）

| # | 决策 | 依据 |
|---|---|---|
| D1 | **`Geometry` 保持 `Node`**（直接挂，不拆成非 Node） | OSG/VSG 的 Geometry 也都是 Node 子类，符合惯例；示例 8 处直接挂是既有习惯 |
| D2 | **引入 `Mesh` 层**（物体 = 含多个 primitive） | 对齐 glTF/assimp/Unity/UE/Godot 五方共识；解决"多材质物体被拆散"痛点 |
| D3 | **`Shape` 拆成 `Asset` 纯参数**（保留 5 细分，挂 `Geometry::shape`） | glTF `shapes[]` 是会被写出的实体（D93 判据）⇒ Asset；OSG 的 `osg::Shape` 也是 Object 系纯参数 |
| D4 | **材质选项 A**：`Mesh` 聚合多个 `Geometry`，每 `Geometry` 自带 `material` | 最小改动（Geometry 保留 material），贴合 glTF"每 primitive 独立 material"；渲染内核（`material_util.h` 以 `const Geometry&` 取值）不动 |

**否掉的两条**（已评估）：
- ❌ Shape 归 `maths` 域：glTF `shapes[]` 要写盘 ⇒ 是 Asset（有 metadata/uuid + io），不是 maths 值类型（`dbox`/`dsphere` 那种不参与 glTF）；
- ❌ 材质下移到 Mesh 层（slots）/ 共享顶点 + submesh 索引：asg 是"分离数组"，硬套要改几何数据模型，收益不匹配代价。

## 5. 最终形态

```
Object → Asset → Node
  ├── Group（通用分组：场景/变换层级）─ MatrixTransform / LOD → PagedLOD / InstancingNode / View
  ├── Mesh（物体节点：含多个 primitive）              ← 新增（D2）
  │     └── primitives: [Geometry, Geometry, ...]      每 Geometry 自带 material
  ├── Geometry（primitive 叶子：vertex/indices + material + shape）   ← 保持 Node（D1）
  ├── Light / Camera
Shape（Asset 纯参数，保留 5 细分）                      ← 拆出（D3）
  ├── BoxShape{size,center} / SphereShape{radius} / CapsuleShape{height,radius_bottom,radius_top}
  ├── CylinderShape{height,radius_bottom,radius_top} / PlaneShape{size_x,size_z}
Geometry::shape（ref_ptr<Shape>，可选）                  ← 挂参数
```

`bounds` 不变：`maths::dbox`/`dsphere`（值类型，已在 maths 域）。

## 6. glTF 2.1 对应关系

| asg | glTF | Unity | UE | Godot | assimp |
|---|---|---|---|---|---|
| `Mesh` | `mesh` | `Mesh` | `StaticMesh` | `Mesh` | `aiNode` |
| `Geometry`（= primitive） | `primitive` | `submesh` | `section` | `surface` | `aiMesh` |
| `Geometry.material` | `primitive.material` | material | slot material | surface material | `aiMaterial` |
| `Geometry.shape` | `boundingVolume.shape` | — | — | — | — |
| `Group` | `node`（children） | — | — | — | `aiNode`（children） |

写 glTF：`Mesh` → 一个 `mesh`（多 primitive 保真）；`Group` → node（children）；`Geometry.shape` → `boundingVolume.shape`。

## 7. 破坏面清单（引入 Mesh + Shape 拆分）

| 破坏点 | 性质 |
|---|---|
| `shape.h`/`shape.cpp`：`Shape` 改 `Inherit<Asset, Shape>`，5 派生去 Geometry 依赖 | 拆继承 |
| `geometry.h`/`geometry.cpp`：加 `ref_ptr<Shape> shape` + 拷贝/read/write/compare | 加字段 |
| `geometry_builder.cpp`：`create_*` 返回 `Geometry`（挂 shape） | 改返回类型 |
| 新增 `Mesh` 类（nodes/mesh.h/.cpp）+ `primitives` 容器 | 新增 |
| `gltf_read.cpp`：`build_mesh` 多 primitive 改返回 `Mesh`（现包 Group）；读 `shapes[]`/`boundingVolume` 重建 shape | 读器 |
| `gltf_builder_scene.cpp`：`build_mesh` 写 `Mesh` 多 primitive（现只写单 primitive）；`build_shape` 改从 `geometry->shape` 读 | 写器 |
| `data_bridge/model.cpp`：递归 `aiNode` 树，一个 aiNode 的多 aiMesh → 一个 Mesh | 数据桥 |
| `compute_bounds.cpp`：`apply(const Geometry&)`（ConstVisitor）加 shape 参数算盒分支；**`Mesh` 覆写 `traverse(Visitor&)`/`traverse(ConstVisitor&)`** | 包围体 |
| `visitor.h`/`const_visitor.h`/`visitor.cpp`：补 `apply(Shape&)`、`apply(Mesh&)` | Visitor |
| `object_factory.cpp`：注册 `Mesh` + 5 个 Shape | 序列化 |
| `Mesh` 自身 `read/write/compare` + 5 个 Shape 的 `read/write/compare`（拆分后 Shape 是 Asset，推翻 `shape.h:16-18`"生成属性不参与 io"口径） | 序列化 |
| **`scene_collect.h`：必须加 `Mesh` 分支**——`collect_draw_node`（手工分派 :272-321）不识别 Mesh ⇒ 整棵 Mesh 不渲染；`GeometryCollector`（贴图键 :48-78）也要覆盖 Mesh | 收集层 |
| `gltf_builder_internal.h::node_local_box`（:313-352）：写 boundingVolume 时要下钻 Mesh | 包围体 |
| `gltf_builder_scene.cpp::build_node`（:11-25）：类型 guard 加 Mesh 分支 | 写器 |
| `gltf_read.cpp::subtree_has_custom_shader`（:638-655）、`animation_player.h::apply_morph_weights`（:157-179）：递归 helper 下钻 Mesh | 递归 |
| 渲染路径 `material_util.h`/`draw_item.h`/`modern_path.cpp`：**不动**（`DrawGeometry.geometry` 仍是 `Geometry*`，材质取值仍以 Geometry 为单位） | 低 |

**红利（修正后）**：材质取值函数（`material_util.h`）都以 `const Geometry&` 为入参，`Geometry` 保留 material ⇒ 材质取值/绑定层不动；**但收集层 `scene_collect.h` 必须加 Mesh 分支**，否则 Mesh 的 primitive 不渲染、贴图键漏收。

## 8. 材质共享机制（已核实，无需额外池）

- **对象共享**：`ref_ptr<Material>` 引用计数，多个 Geometry 共享同一对象 ⇒ 内存只一份；
- **读 glTF**：`build_material` 按索引缓存（`gltf_read.cpp:1549-1552`），相同索引复用同一对象；贴图 `image_at` 同理；
- **写 glTF**：按对象指针去重（`materials_`），相同对象写一个索引；
- **值去重**（值相同但对象不同合并）：**工具范畴，不做**，记 `backlog.md` 2026-10-31（语义风险 + 性能成本）。

## 9. 分步落地路径

| 步 | 内容 | 验收 |
|---|---|---|
| 1 | `Shape` 拆 `Asset` 纯参数 + 5 派生去 Geometry + 5 个 Shape 的 `read/write/compare` + `Geometry::shape` 字段 | `shape_test` 重写（参数 + io round-trip）；`footprint` |
| 2 | `geometry_builder` 返回 `Geometry`（挂 shape） | `geometry_builder_test` |
| 3 | 新增 `Mesh`（含 primitives）+ `Mesh::read/write/compare` + `traverse` + visitor/factory 接入 + `scene_collect` 加 Mesh 分支 | `mesh_test`（聚合多 Geometry 可渲染、可序列化） |
| 4 | 写器：`build_mesh` 写 Mesh 多 primitive + `build_shape` 读 `geometry->shape` + `build_node`/`node_local_box` 下钻 Mesh | `gltf_test` 多 primitive 保真 |
| 5 | 读器：`build_mesh` 返回 Mesh + 读 `shapes[]`/`boundingVolume` 重建 shape + `subtree_has_custom_shader` 下钻 Mesh | `gltf_test` round-trip 保真 |
| 6 | `data_bridge`：递归 aiNode，aiNode→Mesh | OBJ 多材质聚合验证 |
| 7 | `compute_bounds` 按 shape 参数算盒 + `apply_morph_weights` 下钻 Mesh | `compute_bounds_test` |

## 10. 风险

- **R1**：`create_*` 返回类型是公开 API 破坏（示例/测试约 10+ 处直接挂 Geometry，需适配）；
- **R2**：shape 参数与 mesh 漂移（`create_*` 同源生成消除；手改参数 = 改包围体声明，文档口径）；
- **R3**：多 primitive 的 `mesh.extras` 读侧现在 warn 忽略，引入 Mesh 后可挂 `Mesh::metadata`，需确认落点；
- **R4**：`PlaneShape` 无限平面（glTF plane sizeX/Z 可选 = 无限）仍未解决，独立工单；
- **R5**：改动量大（Shape 拆分 + Mesh 新增 + 读写器 + 数据桥），建议严格按步 1→7 逐项验收，不一口气全改。
