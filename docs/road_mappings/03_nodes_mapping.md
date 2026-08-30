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
| MatrixTransform.h | MatrixTransform.cpp | 矩阵变换节点 | |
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
  - ⬜ **暂缓**：`read/write` 序列化（依赖 io 域）、`compare` 覆写（依赖容器比较工具 `compare_pointer_container`）。
  - 说明：`operator new/delete` 使 `new Node/Group/Geometry` 走 `Nodes` 亲和性；基类 `Object` 暂无 `Objects` 亲和性（见 01_core_mapping.md 的 Object 待补项）。

- `Group`（组合节点，`Inherit<Node, Group>`）：子节点容器 + 递归遍历，照搬 VSG。差异与裁剪：
  - ✅ **已实现**：`explicit Group(size_t num_children = 0)`、拷贝构造（深拷贝 `children_`，经 `copyop(rhs.children_)` 逐元素克隆）、`clone(const CopyOp&)` 覆写（**必须**，否则继承自 `Node::clone` 会把 `Group` 切片成 `Node`）、`add_child(ref_ptr<Node>)`、`children()` 只读 getter、递归 `traverse(Visitor&/ConstVisitor&)`。
  - **命名整改**：`addChild` → `add_child`（snake_case）；`children` 由 public 成员改为 private `children_` + `children()` getter（对齐 PLS 成员后缀 `_` 规范）。
  - **容器简化**：`std::vector<ref_ptr<Node>, allocator_affinity_nodes<...>>` → 普通 `std::vector<ref_ptr<Node>>`（暂缓 Allocator 亲和性分配器）。
  - **遍历实现简化**：VSG 用 `t_traverse` 静态模板（需访问 public `children`），PLS 改为成员函数内联循环（直接访问 private `children_`）。
  - **小优化**：`add_child` 用 `std::move` 把按值参数移入容器（VSG 原版为拷贝，语义等价、少一次 ref/unref）。
  - ⬜ **暂缓**：`compare`、`read/write`、模板迭代器构造、`set_child/get_child/remove_child`（M1 仅需 `add_child`）。

- `Geometry`（叶子节点，`Inherit<Node, Geometry>`，D4 决策）：
  - ✅ **已实现**：`struct Vertex { vec3 position; vec3 color; }`（交错顶点，方案 A）+ `using Vertices = std::vector<Vertex>`、`explicit Geometry(Vertices vertices = {})` 构造（move 进成员）、拷贝构造（顶点数组按值复制，非对象图节点、无需逐元素克隆登记）、`clone(const CopyOp&)` 覆写（**必须**，否则 `Node::clone` 会把 `Geometry` 切片成 `Node`）、`assign(Vertices)` 替换顶点（move 语义）、`vertices()` 只读 getter。
  - **继承差异**：VSG 原版 `Geometry : public Inherit<Command, Geometry>`（走 state 域 Command 体系，配合 `VertexDraw`/`BufferInfo` 命令缓冲渲染）；PLS 按 roadmap D4 决策**砍掉 Command 体系**，改为继承 `Node`，作为场景图叶子、自持顶点数组。
  - **顶点布局（方案 A，交错）**：单个交错顶点数组 `Vertex{position, color}`（24 字节连续内存），贴近 GPU 交错顶点缓冲、缓存局部性最优；M4 的 `RecordTraversal` 直接 `memcpy` 进 DG 缓冲、无需二次组装。长远可将「顶点布局」参数化（交错/分离只是布局参数），M1 阶段保持最简。
  - **裁剪**：`BufferInfoList arrays / indices / DrawCommands` → 单个交错顶点数组；`assignArrays` → `assign`（单数组）。
  - ⬜ **暂缓**：`compare`、`read/write` 序列化（依赖容器比较工具与 io 域）。
