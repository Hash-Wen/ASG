# PLS 路线图：最小可用 Viewer（参考 VSG Viewer）

> 本路线图只回答一个问题：**如何用最小代价打通一条可运行的端到端链路**——
> `pls::Viewer` 开窗 → 场景图（`Node`/`Group`/`Geometry`）→ 摄像机 MVP → Diligent 正确渲染。
>
> Viewer 实现**严格参考 VSG `vsg/app/Viewer` 体系**，裁剪到 PLS 当前阶段需要的最小集。
> 本路线图取代旧的「已完成 / P0 / P1 / P2」分级版（旧版只有现状罗列，无阶段目标与验收标准）。

---

## 0. 目标与验收标志

**端到端验收**：`examples/viewer` 运行后弹窗，窗口内按场景图组织的数据被 DG 正确渲染（含 MVP）。

用户侧最终形态（三行核心逻辑）：

```cpp
auto root = build_scene();                    // Group/Geometry 搭场景树
pls::ref_ptr<pls::Viewer> viewer = pls::Viewer::create();
viewer->set_view(root, camera);               // 绑定场景 + 相机
viewer->run();                                // 开窗 + 主循环
```

场景树放**多个** `Geometry`（不同局部坐标 + 颜色），经 Camera MVP 变换后各归其位，证明「数据走 node 体系、渲染走 DG」链路完整。

---

## 1. VSG Viewer 架构参考（学什么）

VSG Viewer 体系集中在 `vsg/app/`。PLS 要继承的是**核心设计**，非全部照搬。

### 1.1 核心类职责

| VSG 类 | 职责 |
|--------|------|
| `Viewer` | 高层管理器：管「窗口列表 + 事件 + 帧循环」，**不碰底层渲染 API** |
| `Window` | 跨平台窗口抽象，静态工厂 `Window::create(traits)` 分发；持有 swapchain/framebuffer/device |
| `WindowTraits` | 窗口/设备创建参数 |
| `WindowAdapter` | 第三方窗口适配（传既有 surface）→ 对应「调用方建窗」路径 |
| `View` | `Inherit<Group>`：把「Camera（从哪看）+ 子场景（看什么）」配对成可渲染单元 |
| `Camera` | `Inherit<Node>`：投影 + 视图矩阵 + 视口 |
| `RenderGraph` | 封装 begin/end render pass，`createRenderGraphForView(window, camera, scene)` 一键搭建 |
| `RecordTraversal` | 遍历场景图（剔除 + 状态/命令）记录到 command buffer |

### 1.2 必须继承的分层思想

1. **Window 与 Viewer 分离**：窗口管「资源」，Viewer 管「调度」。
2. **View = Camera + 子场景**：场景组织与观察视角解耦。
3. **遍历器翻译**：`RecordTraversal` 把「数据图」翻成「渲染命令」，节点保持纯数据，渲染逻辑集中在遍历器。
4. **工厂 + 平台子类**：`Window::create` 分发到平台；`WindowAdapter` 另开「第三方建窗」通道。**A（自管窗）/B（外部窗）并存，共用同一套渲染接口。**

### 1.3 Viewer 帧循环（来自 `Viewer.cpp`）

```
run()
 ├─ advanceToNextFrame()   // active 检查 → pollEvents → acquireNextImage → frameStamp
 ├─ update()               // 最小化省略（无动画/更新操作）
 ├─ recordAndSubmit()      // commandGraph record → submit
 └─ present()              // present
```

PLS 最小化三段：**advance（轮询事件 + 取交换链图像）→ record（遍历场景图记录 DG 命令）→ present（DG 呈现）**。

---

## 2. VSG → PLS 映射

PLS 现有域 `core/maths/nodes/io/backend`，为承载 Viewer 体系**新增 `app` 域**（对齐 `vsg/app`）。
> **命名空间约定**：`app` 只是**目录/文件组织域**，命名空间统一 `pls::`，**不引入 `pls::app` 子命名空间**。
> 即 `pls::Viewer` / `pls::View` / `pls::Camera` / `pls::Window`（与现有 `core`/`maths`/`nodes` 一致，也和 VSG 一致——VSG 目录分 `vsg/app/` 但命名空间统一 `vsg::`）。

| VSG 类 | PLS 文件 | 域 | 必须 | 说明 |
|--------|---------|----|:---:|------|
| `nodes/Node` | `nodes/node.h` | nodes | ✅ | 当前为空，重建 |
| `nodes/Group` | `nodes/group.h` | nodes | ✅ | 当前为空，重建 |
| `nodes/Geometry` | `nodes/geometry.h` | nodes | ✅ | 简化：自带「位置+颜色」顶点的叶子 |
| `app/Camera` | `app/camera.h` | app | ✅ | 投影+视图矩阵+视口 |
| `app/View` | `app/view.h` | app | ✅ | Camera + 子场景 |
| `app/WindowTraits` | `app/window_traits.h` | app | ✅ | 窗口参数 |
| `app/Window` | `app/window.h/.cpp` | app | ✅ | 抽象 + GLFW 实现（A 路径） |
| `app/WindowAdapter` | `app/window_adapter.h` | app | ⬜后续 | B 路径，最小化不做 |
| `app/Viewer` | `app/viewer.h/.cpp` | app | ✅ | 帧循环 + 窗口管理 |
| `app/CommandGraph` | — | app | ⬜后续 | 多视图/多 pass 再引入 |
| `app/RenderGraph` | `app/render_graph.h/.cpp` | app | 🔶简化 | 单 pass，封装 clear + 遍历 |
| `app/RecordTraversal` | `backend/record_traversal.*` | backend | 🔶简化 | 见 M4 |
| `app/CompileTraversal` | — | app | ➖ | DG 资源即时创建，无需预编译 |
| `vk/*`（Swapchain/Device…） | `backend/render_engine.*` | backend | ✅改造 | DG 已封装 |
| `state/*`（Pipeline/Buffer…） | `backend/` 内部 | backend | 🔶简化 | 先内联 RenderEngine |
| `ui/FrameStamp` | — | — | ➖ | 最小化省略 |

---

## 3. 关键架构决策（写码前拍板）

| # | 决策 | 建议 |
|---|------|------|
| D1 | 新增 `app` 域 | ✅ `include/pls/app/` + `src/app/`，CMake 并入单库 |
| D2 | GLFW 上移 | ✅ 从示例依赖上移到 pls 库（PRIVATE 链接），Viewer 开箱即用 |
| D3 | backend 边界 | `backend` 仍是**唯一 include Diligent 头文件的域**；`app` 只调 backend 接口，不直接碰 DG |
| D4 | Geometry 简化 | 最小化直接持顶点数组；VSG 的 `Geometry`(基类) + `VertexDraw`(命令) 拆分留后续 |
| D5 | 单线程 | 不做 threading 域；帧循环单线程串行 |
| D6 | 不做剔除/排序 | 最小化顺序遍历绘制；视锥剔除、bin 排序留后续 |
| D7 | RecordTraversal 归属 | 放 backend（要碰 DG 命令缓冲），但保留「遍历器翻译」设计；VSG 里它在 app 域、依赖 vk 域，PLS 因 D3 约束下沉到 backend |

---

## 4. 阶段划分（里程碑）

每个阶段有**明确目标、交付文件、验收标准**，后一阶段依赖前一阶段。

### M0 — 基础设施补齐

**目标**：补齐对象遍历根基，让占位工程编译通过，为 nodes 域重建铺路。

- `core/object.h`：补 `virtual void traverse(Visitor&) {}` 与 `traverse(ConstVisitor&) const {}`（空实现，节点递归的根基）
- `io/logger.h`：**暂缓**（后续自实现，不用 spdlog；当前无节点依赖日志）

**验收**：占位工程编译 + 测试通过。

### M1 — nodes 域重建

**目标**：场景图数据层就绪，可搭树、可递归遍历。

- `nodes/node.h`：`Inherit<Object, Node>`，纯数据节点基类
- `nodes/group.h`：`Inherit<Node, Group>`，子节点容器 + 递归 `traverse`
- `nodes/geometry.h`：`Inherit<Node, Geometry>`，持有「位置+颜色」顶点数组（叶子）

**验收**：能构建 `Group → [Geometry, Group → Geometry]` 树，`Visitor` 遍历能触达所有叶子。

### M2 — app 域基础：Camera / View

**目标**：观察视角数据就绪（还不渲染）。

- `app/camera.h`：`Inherit<Node, Camera>`，`projection_matrix_` / `view_matrix_` / 视口
- `app/view.h`：`Inherit<Group, View>`，`ref_ptr<Camera> camera` + 子场景

**验收**：Camera 能产出投影/视图矩阵（复用 `maths::perspective`/`look_at`）；View 能配对 Camera 与场景子图。

### M3 — 窗口：WindowTraits / Window（GLFW）

**目标**：能开窗 + DG 清屏，打通「窗口 → DG 交换链」链路（A 路径）。

- `app/window_traits.h`：宽高、标题等参数
- `app/window.h/.cpp`：抽象基类 + 静态 `create(traits)` + GLFW 实现（GLFW 建窗 → 取 HWND → 传 backend）
- `backend/render_engine.*` 前半改造：接收原生句柄建 DG swapchain，提供清屏 + present 接口
- CMake：GLFW 上移到 pls 库

**验收**：`window.create(traits)` 弹窗，DG 用单一颜色清屏并持续呈现。

### M4 — 场景图 → DG 命令（RenderEngine 改造 + 简化 RecordTraversal）

**目标**：场景图真正被 DG 渲染，去掉硬编码三角形（MVP 生效）。

- `backend/record_traversal.*`：简化遍历器——维护 modelview 矩阵栈，遍历 `Group`/`Geometry`，为每个 Geometry 生成/复用 DG 顶点缓冲 + 管线 + 绘制命令
- `backend/render_engine.*`：从「硬编码三角形」改为「接收场景根 + 相机」，内部跑 `record_traversal`；加 Camera MVP uniform buffer
- `app/render_graph.h/.cpp`：单 pass 封装（clear + 调 backend 渲染场景）

**验收**：RenderEngine 渲染含多个 Geometry 的场景树，MVP 变换正确（先写死相机验证遍历+绘制链路）。

### M5 — Viewer + 示例收口

**目标**：`viewer.run()` 端到端跑通。

- `app/viewer.h/.cpp`：持有 `window` + `view`（camera + scene），帧循环三段式（advance/record/present）
- `examples/viewer/main.cpp`：搭一棵多 Geometry 场景树，`viewer.run()` 出窗

**验收**：三行核心逻辑出窗渲染，多 Geometry 各归其位，MVP 生效，关窗正常退出。

---

## 5. 明确不做（边界）

- ❌ 多线程提交、threading 域
- ❌ 视锥剔除、bin 深度排序、LOD、状态集 `StateGroup`
- ❌ `CommandGraph` 多视图/多 pass、`WindowAdapter`（B 路径）、`CompileTraversal`
- ❌ 动画、DatabasePager、材质/纹理系统、事件回调体系（最小化仅处理关窗）
- ❌ 独立 `state/` 域（GraphicsPipeline/Buffer 等先内联在 backend）

以上均在「后续路线图」阶段再展开，本次最小化不碰。

---

## 6. 依赖顺序

```
M0(Object.traverse) → M1(nodes) → M2(Camera/View)
                     ↘                    ↘
              M3(Window/GLFW) → M4(RecordTraversal + RenderEngine) → M5(Viewer + 示例)
```

关键路径：**M0 → M1 → M2 → M3 → M4 → M5**（M2 与 M3 可并行，M4 依赖两者）。
