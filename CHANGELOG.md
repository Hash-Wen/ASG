# 变更日志 / Changelog

> 本文档按里程碑记录 PLS 项目的重要变更。每条记录包含：目标、实现内容、示例与验收结果。
> 详细的技术决策见 `docs/architecture.md`（ADR），迁移对照见 `docs/road_mappings/`，路线图见 `docs/roadmap.md`。

---

## [里程碑 A] 最小可用 Viewer + 多后端渲染 / Minimal Viewer with Multi-Backend Rendering

**日期**：2026-08-30

**目标**：打通「`pls::Viewer` 开窗 → 场景图（`Node`/`Group`/`Geometry`）→ Camera/MVP → Diligent 渲染」的最小端到端链路，并验证 Diligent 多后端（D3D11/D3D12/OpenGL/Vulkan）切换能力。

**对应路线图**：`docs/roadmap.md` M0～M5 全部完成。

### 实现内容

**core（基础设施，零外部依赖）**

- `Object` / `ref_ptr<T>`：侵入式引用计数，对齐 `vsg::Object` / `vsg::ref_ptr`。
- `Visitor` / `ConstVisitor` / `Inherit`：访问者模式基础设施，支撑节点树递归遍历。
- `Allocator` / `IntrusiveAllocator` / `ScratchMemory`：可插拔分配器与辅助内存设施。
- 其余辅助设施：`TypeName` / `ObserverPtr` / `Auxiliary` / `Mask` / `CopyOp` / `Compare` / `Contains` 等。

**maths（数学，header-only，零外部依赖）**

- `Vec2/3/4`、`Mat2/3/4`：向量/矩阵（列主序，兼容 Diligent/Vulkan/OpenGL）。
- `Quat`、`Transform`：四元数与变换。
- `Box`、`Plane`、`Sphere`：几何体；`Color`、`Clamp`、`Numbers`、`Common` 等辅助。

**nodes（场景图，纯数据）**

- `Node`：节点基类，对齐 `vsg::Node`。
- `Group`：子节点容器 + 递归 `traverse`。
- `Geometry`：叶子节点，最小化持有「位置 + 颜色」顶点数组。

**app（应用层，新增域，对齐 `vsg/app`）**

- `Camera`：投影矩阵 + 视图矩阵 + 视口（复用 `maths` 透视/观察矩阵）。
- `View`：`Camera` + 子场景的配对单元。
- `WindowTraits`：窗口创建参数（尺寸/标题/位置/后端）。
- `Window`：跨平台窗口抽象基类 + 静态工厂 `create(traits)`，GLFW 实现（A 路径）。
- `Viewer`：窗口 + 事件 + 帧循环（advance → record → present）三段式调度。

**backend（Diligent 渲染后端，唯一 include Diligent 的域）**

- `RenderEngine`：PIMPL 封装 Diligent 设备/交换链/命令，公共接口不泄漏 Diligent 头文件。
- 支持 `D3D11` / `D3D12` / `OpenGL` / `Vulkan` 四后端切换。
- 遍历场景图收集顶点 → 上传 MVP uniform → 绘制呈现（含 NDC Y 方向翻转适配）。

**构建与依赖**

- 单库 `pls`（SHARED）+ `core/maths/nodes/io/backend/app` 功能域划分，命名空间统一 `pls::`。
- 统一导出宏 `PLS_API`（兼容 Windows/Linux）。
- GLFW 从示例依赖上移到 `pls` 库（PRIVATE 链接）。
- DiligentCore 迁出独立构建，通过 `DILIGENT_INSTALL_DIR` 缓存变量引用 install 产物（PRIVATE）。
- vcpkg manifest 模式：`catch2`（测试）、`glfw3`（窗口）。

### 示例

- `examples/viewer`：三行核心逻辑（创建 Viewer → 绑定视图 → 运行）出窗渲染两个彩色三角形。
- `examples/multi_backend`：同一场景 + 同一相机，四个后端（D3D11/D3D12/OpenGL/Vulkan）2x2 并排开窗对比。

### 验收结果

- ✅ 场景图数据走 node 体系、渲染走 Diligent，MVP 变换正确。
- ✅ 四个渲染后端均能开窗并正确渲染同一场景。
- ✅ 关闭窗口 / 按 Esc 正常销毁窗口并退出。

### 踩坑记录

详见 `docs/road_mappings/06_app_mapping.md`「踩坑记录」章节：

- GLFW 关闭按钮只置位 `should_close` 标志、不自动销毁窗口，需主动释放 `ref_ptr<Window>` 触发析构。
- `glfwSetWindowPos` 的坐标是客户区左上角（不含标题栏/边框），传 0 会把标题栏推出屏幕外。

### 明确不做（本轮边界）

- ❌ 多线程提交 / `threading` 域
- ❌ 视锥剔除、深度排序、LOD、`StateGroup`
- ❌ `CommandGraph` 多视图 / 多 pass、`WindowAdapter`（B 路径）
- ❌ 纹理 / 材质系统、事件回调体系、动画、`DatabasePager`

---
