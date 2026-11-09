# Shapes 补全（L1）实现设计

> **状态**：⚠️ **已过时（2026-11-01）**——本页「`Shape : Geometry`」的机制已被**推翻**：`Shape` 拆成 `Asset` 纯参数、渲染几何由 `create_*` 产出 `Geometry` 并挂 `Geometry::shape`，另引入 `Mesh` 层。详见 **`planning/mesh_design.md`**（现行）与 `decisions.md` **D110**。本页仅保留历史脉络（L1 的 glTF 字段表 §3 仍有效）。
> **上游**：`roadmap_v8.md` B.1；`target_format_mapping.md` §2.7 / §11.5 / §11.6。

## 1. 背景与目标

`roadmap_v8.md` B.1（Layer 1）补全内置形状 `Shapes`：在 `create_box` 之外新增
`create_sphere` / `create_capsule` / `create_cylinder` / `create_plane`，并让它们能落到
glTF 2.1 的顶层 `shapes[]`。

## 2. 机制决策（已拍板，2026-10-28）

**新增 `Shape` 继承 `Geometry`**（抽象基类）+ 五个具体派生。这是用户提出的方案，取代
初版评估里的「`Geometry` 挂 shape 描述字段（A）」与「独立 `Shape` 资产（B）」：

- 用**类型继承**表达"形状"，而非字段描述符 ⇒ 类型安全、`dynamic_cast` 识别；
- `Shape` 是 `Geometry` 派生 ⇒ **自带 mesh，可渲染，backend 零改动**；
- 参数天然是派生类成员（`SphereShape::radius`…），与 glTF 字段一一对应；
- 复用 asg 既有的 `Inherit` 派生模式（`Group`/`MatrixTransform`/`Light` 同款）——**不发明新东西**。

## 3. glTF 2.1 事实（2026-10-28 核实）

- **`shapes[]` 的核心消费者 = `boundingVolume`（BVH）**：node **无** `shape` 字段，
  `node.mesh` 引用 mesh、`node.boundingVolume` 引用 `{shape 索引, TRS}` ⇒ **shape 不能作渲染几何**。
  ⇒ `create_*` 的渲染 mesh 仍走 `node.mesh`，`Shape` 身份只用于落**精确**包围体。
- 五类型字段（cesium-native 0.65.0 对齐）：

| type | 字段 | 语义 |
|---|---|---|
| `box` | `size:[x,y,z]` | 轴对齐、居中局部原点、各轴 >0 |
| `sphere` | `radius`（默认 0.5） | 居中局部原点 |
| `capsule` | `height` + `radiusBottom` + `radiusTop`（默认 1/0.5/0.5） | 两球心沿 **Y** 距离 = height，两端半径可不同 |
| `cylinder` | `height` + `radiusBottom` + `radiusTop`（默认 2/0.5/0.5） | 沿 Y，两端半径可不同（锥台） |
| `plane` | `sizeX` + `sizeZ`（可选，缺省=无限） | 法线 +Y，单面，居中 |

## 4. 类层级设计（`include/asg/nodes/shape.h`）

```cpp
class Shape : public Inherit<Geometry, Shape> {  // 抽象基类 = 统一识别点
protected: ~Shape() override;
};

class BoxShape : public Inherit<Shape, BoxShape> {
public: vec3 size{1,1,1}; vec3 center{0,0,0};  // center=0 ⇒ 居中原点（对齐 shape box）
};
class SphereShape : public Inherit<Shape, SphereShape> {
public: float radius{0.5f};
};
class CapsuleShape : public Inherit<Shape, CapsuleShape> {
public: float height{1.0f}; float radius_bottom{0.5f}; float radius_top{0.5f};
};
class CylinderShape : public Inherit<Shape, CylinderShape> {
public: float height{2.0f}; float radius_bottom{0.5f}; float radius_top{0.5f};
};
class PlaneShape : public Inherit<Shape, PlaneShape> {
public: float size_x{1.0f}; float size_z{1.0f};  // 必填（asg 不做无限平面）
};
```

要点：
- 各派生覆写 `class_name()` / `clone()`（防切片，同 `Geometry` 先例）；`read/write` **继承
  `Geometry`**（只序列化 mesh 数组，shape 参数是**生成属性**、不参与 io round-trip —— 与
  "boundingVolume 派生字段不读回"同口径）。
- `create_*` 签名（`geometry_builder.h`，`create_box` 改返回 `ref_ptr<BoxShape>`）：
  `create_sphere(radius=0.5, segments=32)` / `create_capsule(radius=0.5, height=1, segments=32)` /
  `create_cylinder(radius=0.5, height=2, segments=32)` / `create_plane(size_x=1, size_z=1)`。

## 5. 顶点生成（各 Shape 构造时产出 mesh）

| shape | 网格化 | 参考 |
|---|---|---|
| sphere | 经纬球：`(rings+1)×(segments+1)` 顶点，法线 = 归一化位置，UV 经纬映射 | VSG `Builder::createSphere` |
| capsule | 上下两个半球（`segments × rings/2`）+ 中间圆柱侧面（`segments`） | math.gl capsule tessellator |
| cylinder | 侧面 `segments` + 顶/底圆盘（含中心顶点），法线分侧/顶/底三族 | VSG `Builder::createCylinder` |
| plane | 4 顶点四边形（2 三角形），法线恒 +Y，XZ 平面居中 | VSG `createQuad` |

所有 shape 均产出 `vertex_array`（vec3）/ `normal_array`（vec3）/ `tex_coord_array`（vec2）/
`indices`（uint32，除 plane 外顶点数 >65535 可能 ⇒ 按需用 `UShortArray` 或 `UIntArray`）。

## 6. 写器识别（`gltf_builder_scene.cpp`）

- `build_node` 的 boundingVolume 路径：几何叶子先 `dynamic_cast<const Shape*>`；
  命中 ⇒ `build_shape(*shape)` 落对应类型（参数取成员），否则沿用现有 `node_local_box` → AABB→box。
- `build_box_shape(size)` 泛化为 `build_shape(const Shape&)`：按具体类型写 `{type, 参数子对象}`；
  去重键从「box 尺寸三元组」扩展为「类型码 + 参数」（`shapes_` 成员改存变长参数键，或按类型分容器）。

## 7. 读侧边界

**首期不重建 `Shape`**：boundingVolume 是派生字段、读侧不读回（与现有 box 口径一致）；
glTF 读回的 `node.mesh` 展开为普通 `Geometry`。`Shape` 身份是**写侧生成器的产物**，不参与读侧往返。

## 8. 往返判据（门禁 = 判据）

1. **单元测试**（`tests/nodes/shape_test.cpp`）：各 `create_*` 产出的顶点数 / 索引数 / 局部 AABB
   与参数一致（如 `create_sphere(r)` 的 AABB = `[-r,+r]³`）。
2. **glTF 写出门禁**：`create_*` 场景写 `{Native, *}`，`boundingVolume` 落对应 shape（sphere 落 sphere、
   非一律 box），官方校验器 `numErrors=0`（复用 `gltf_external_validate_*` 系列）。
3. **渲染判据**：`Shape` 即 `Geometry`，渲染路径已被现有四端对拍门禁覆盖；新增一个 `Shape` 场景
   的 smoke（四端渲染无 DG 错误）即可，无需逐像素新门禁。

## 9. 分步实施

| 步 | 内容 | 交付 |
|---|---|---|
| 0 | `shape.h`（`Shape` + 5 派生 + 顶点生成）+ 写器 `build_shape` 泛化（5 种） | 类型体系 + 写器就绪 |
| 1 | L1-1 `create_sphere` → sphere 包围体 | 单测 + glTF 写出门禁 |
| 2 | L1-2 `create_capsule` | 同上 |
| 3 | L1-3 `create_cylinder` | 同上 |
| 4 | L1-4 `create_plane` | 同上 |
| 5（可选） | `create_box` 改返回 `BoxShape`（box 路径走 Shape 识别，替代/并存 AABB→box） | 统一 |

> 每步独立验收；步 0 不动 `create_box`（零破坏），步 5 才统一 box。
