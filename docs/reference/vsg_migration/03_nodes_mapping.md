# nodes/ —— 场景图节点

VSG `nodes` 模块的迁移档案。

## 文件清单

| h 文件 | cpp 文件 | 职责 | PLS 状态 |
|--------|---------|------|:--------:|
| AbsoluteTransform.h | AbsoluteTransform.cpp | 绝对变换节点 | |
| Bin.h | Bin.cpp | 渲染 bin | |
| Compilable.h | Compilable.cpp | 可编译节点基类（创建 GPU 资源）| |
| CoordinateFrame.h | CoordinateFrame.cpp | 坐标系框架 | |
| CullGroup.h | CullGroup.cpp | 剔除组 | |
| CullNode.h | CullNode.cpp | 剔除节点 | |
| DepthSorted.h | DepthSorted.cpp | 深度排序 bin | |
| Geometry.h | Geometry.cpp | 几何节点基类 | ✅已实现（geometry.h/geometry.cpp，对照说明见下）|
| Group.h | Group.cpp | 组合节点（子节点容器）| ✅已实现（group.h/group.cpp，对照说明见下）|
| InstanceDraw.h | InstanceDraw.cpp | 实例绘制命令 | |
| InstanceDrawIndexed.h | InstanceDrawIndexed.cpp | 索引实例绘制 | |
| InstanceNode.h | InstanceNode.cpp | 实例节点 | |
| InstrumentationNode.h | InstrumentationNode.cpp | 插桩节点 | |
| Layer.h | Layer.cpp | 渲染层 | |
| LOD.h | LOD.cpp | 层次细节 | |
| MatrixTransform.h | MatrixTransform.cpp | 矩阵变换节点 | ✅已实现（matrix_transform.h，ST 里程碑）|
| Node.h | Node.cpp | 节点基类 | ✅已实现（node.h/node.cpp，对照说明见下）|
| PagedLOD.h | PagedLOD.cpp | 分页 LOD | |
| QuadGroup.h | QuadGroup.cpp | 四叉分组 | |
| RegionOfInterest.h | RegionOfInterest.cpp | 感兴趣区域 | |
| StateGroup.h | StateGroup.cpp | 状态组节点 | |
| Switch.h | Switch.cpp | 开关节点 | |
| TileDatabase.h | TileDatabase.cpp | 瓦片数据库 | |
| Transform.h | Transform.cpp | 变换节点 | |
| VertexDraw.h | VertexDraw.cpp | 顶点绘制命令 | |
| VertexIndexDraw.h | VertexIndexDraw.cpp | 顶点+索引绘制（几何核心）| |

## 对照说明

> 当前已完成 `Node`、`Group`、`Geometry` 三个核心节点类型（M1 里程碑）。其中 `Geometry` 因 D4 决策改继承 `Node`（VSG 原版继承 `Command`），单列说明。

- `Node`（节点基类，`Inherit<Object, Node>`）：继承关系、protected 析构、`class_name()` 照搬 VSG。差异与裁剪：
  - ✅ **已实现**：拷贝构造 `Node(const Node&, const CopyOp&)`（委托 `Inherit` 透传给 `Object` 双参拷贝构造）、`clone(const CopyOp&)` 覆写（`Node::create(*this, copyop)`）、`operator new/delete`（走 `pls::allocate(count, AllocatorAffinity::Nodes)`，对齐 VSG `ALLOCATOR_AFFINITY_NODES`）。
  - ✅ **已实现（io 阶段 9）**：`read/write` 序列化、`compare` 覆写（基类元数据三态比较）。
  - 说明：`operator new/delete` 使 `new Node/Group/Geometry` 走 `Nodes` 亲和性；基类 `Object` 暂无 `Objects` 亲和性（见 01_core_mapping.md 的 Object 待补项）。

- `Group`（组合节点，`Inherit<Node, Group>`）：子节点容器 + 递归遍历，照搬 VSG。差异与裁剪：
  - ✅ **已实现**：`explicit Group(size_t num_children = 0)`、拷贝构造（深拷贝 `children_`，经 `copyop(rhs.children_)` 逐元素克隆）、`clone(const CopyOp&)` 覆写（**必须**，否则继承自 `Node::clone` 会把 `Group` 切片成 `Node`）、`add_child(ref_ptr<Node>)`、`children()` 只读 getter、递归 `traverse(Visitor&/ConstVisitor&)`。
  - **命名整改**：`addChild` → `add_child`（snake_case）；`children` 由 public 成员改为 private `children_` + `children()` getter（对齐 PLS 成员后缀 `_` 规范）。
  - **容器简化**：`std::vector<ref_ptr<Node>, allocator_affinity_nodes<...>>` → 普通 `std::vector<ref_ptr<Node>>`（暂缓 Allocator 亲和性分配器）。
  - **遍历实现简化**：VSG 用 `t_traverse` 静态模板（需访问 public `children`），PLS 改为成员函数内联循环（直接访问 private `children_`）。
  - **小优化**：`add_child` 用 `std::move` 把按值参数移入容器（VSG 原版为拷贝，语义等价、少一次 ref/unref）。
  - ✅ **已实现（io 阶段 9）**：`compare`（数量三态 + 逐元素递归）、`read/write` 序列化。
  - ⬜ **暂缓**：模板迭代器构造、`set_child/get_child/remove_child`（当前仅需 `add_child`）。

- `Geometry`（叶子节点，`Inherit<Node, Geometry>`，D4 决策）：
  - ✅ **已实现（C1 分离数组重构）**：删除 `Vertex` 交错结构体与 `Vertices` 别名，改四个公有 `ref_ptr<Data>` 成员（`vertex_array`（vec3）/`tex_coord_array`（vec2）/`color_array`（vec3）/`indices`，对齐 VSG 公有成员直接读写风格）；`assign(ref_ptr<Data>)` 便捷接口（仅设 `vertex_array`）；拷贝构造（四个成员按值复制，非对象图节点、无需逐元素克隆登记）；`clone(const CopyOp&)` 覆写（**必须**，否则 `Node::clone` 会把 `Geometry` 切片成 `Node`）。
  - **继承差异**：VSG 原版 `Geometry : public Inherit<Command, Geometry>`（走 state 域 Command 体系，配合 `VertexDraw`/`BufferInfo` 命令缓冲渲染）；PLS 按 roadmap D4 决策**砍掉 Command 体系**，改为继承 `Node`，作为场景图叶子、自持顶点数组。
  - **分离数组（C1 架构纠正）**：`BufferInfoList arrays / BufferInfo indices`（VSG）→ 直接 `ref_ptr<Data>` 四成员；`assignArrays(DataList)` → `assign`（单数组）。`normal_array` **已引入**（v3 E.4 光照里程碑回补：bridge 自 assimp `mNormals` 导入，缺法线走 `aiProcess_GenSmoothNormals`）。backend 顶点布局见 `16_backend_mapping.md`（interleaved 单缓冲）。
  - ✅ **已实现（io 阶段 9 交错版 → C1 分离版重写）**：`compare`（基类元数据 + 四成员逐个 `ref_ptr` 解引用递归内容比较；数组内容经 `Array<T>::compare` 逐元素比较，见 01_core_mapping.md 的 Array）、`read/write` 序列化（四成员逐个对象引用读写，共享引用去重与 Group 子节点一致）。

## 几何体生成器（C3，对齐 VSG `utils/Builder.h` 的 `createBox`）

- **位置**：VSG 的 `Builder` 在 `vsg/utils` 域；PLS 无 utils 域（roadmap C3 域标注 maths/nodes），生成器落 `nodes` 域——`include/pls/nodes/geometry_builder.h` + `src/nodes/geometry_builder.cpp`。
- **接口**：自由函数 `PLS_API ref_ptr<Geometry> create_box(const box& bb = 单位立方体)`，复用 `maths::Box`（`box = Box<float>`），返回分离数组 `Geometry`（vertex_array + tex_coord_array + indices）。
- **数据**：24 顶点（6 面 × 4，顺序 front/right/far/left/bottom/top 逐字对齐 VSG 非 wireframe 分支）+ 36 索引（每面 `(0,1,2)(0,2,3)`，基址偏移 4）+ 每面独立 UV（固定 VSG `y_texcoord` 默认分支：`(0,0)(1,0)(1,1)(0,1)`，(0,0) 左下）。
- **裁剪**：VSG `Builder::createBox` 依赖 `GeometryInfo`/`StateInfo`/`ShaderSet`/`VertexIndexDraw`/实例化/transform/缓存（`_boxes`）与 `decorateAndCompileIfRequired`——PLS 全砍，仅保留纯几何数据生成；normals 不产出（光照里程碑再接 `normal_array`，D3 模型加载同样丢法线）；UV 翻转（`Origin::TOP_LEFT` 感知）裁剪，需翻转时 backend 消费阶段处理。
