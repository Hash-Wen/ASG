# app/ —— 应用/视图/渲染图

VSG `app` 模块的迁移档案。

## 文件清单

| h 文件 | cpp 文件 | 职责 | PLS 状态 |
|--------|---------|------|:--------:|
| Camera.h | Camera.cpp | 相机 | ✅已实现（camera.h/camera.cpp，对照说明见下）|
| CloseHandler.h | CloseHandler.cpp | 关闭处理器 | |
| CommandGraph.h | CommandGraph.cpp | 命令图 | |
| CompileManager.h | CompileManager.cpp | 编译管理器 | |
| CompileTraversal.h | CompileTraversal.cpp | 编译遍历 | |
| EllipsoidModel.h | EllipsoidModel.cpp | 椭球模型（地理）| |
| Presentation.h | Presentation.cpp | 呈现 | |
| ProjectionMatrix.h | ProjectionMatrix.cpp | 投影矩阵 | ⬜砍掉（并入 Camera 的 mat4 值类型，见下）|
| RecordAndSubmitTask.h | RecordAndSubmitTask.cpp | 记录并提交任务 | |
| RecordTraversal.h | RecordTraversal.cpp | 记录遍历（场景图→命令）| |
| RenderGraph.h | RenderGraph.cpp | 渲染图 | |
| SecondaryCommandGraph.h | SecondaryCommandGraph.cpp | 次级命令图 | |
| Trackball.h | Trackball.cpp | 轨迹球相机操纵 | |
| TransferTask.h | TransferTask.cpp | 传输任务 | |
| UpdateOperations.h | UpdateOperations.cpp | 更新操作 | |
| View.h | View.cpp | 视图 | ✅已实现（view.h/view.cpp，对照说明见下）|
| Viewer.h | Viewer.cpp | 查看器（主循环）| |
| ViewMatrix.h | ViewMatrix.cpp | 视图矩阵 | ⬜砍掉（并入 Camera 的 mat4 值类型，见下）|
| Window.h | Window.cpp | 窗口抽象 | |
| WindowAdapter.h | WindowAdapter.cpp | 窗口适配器 | |
| WindowResizeHandler.h | WindowResizeHandler.cpp | 窗口 resize 处理器 | |
| WindowTraits.h | WindowTraits.cpp | 窗口特性 | |

## 对照说明

> 当前已完成 `Camera`、`View` 两个核心类型（M2 里程碑）。`ProjectionMatrix`/`ViewMatrix` 因 D 决策砍掉 state 域包装、并入 `Camera` 的 mat4 值类型，单列说明。

- `Camera`（相机节点，`Inherit<Node, Camera>`）：
  - ✅ **已实现**：投影矩阵 `projection_matrix_`、视图矩阵 `view_matrix_`（均 `mat4` 值类型）、视口 `viewport_`（轻量 `Viewport` 结构），各含 getter/setter；`set_perspective(fovy, aspect, near, far)` 复用 `maths::perspective`（反深度）、`set_look_at(eye, center, up)` 复用 `maths::lookAt`；拷贝构造 + `clone` 覆写（防切片）。
  - **砍掉 state 域包装**：VSG 原版投影/视图矩阵用 `ref_ptr<ProjectionMatrix>`/`ref_ptr<ViewMatrix>`（state 域类）、视口用 `ref_ptr<ViewportState>`；PLS 直接以 `mat4` 值类型 + `Viewport` 结构表达，不引入 state 域。
  - **视口简化**：`Viewport { int x, y, width, height; }`，砍掉 Vulkan 依赖的 minDepth/maxDepth（M4 按需补回）。

- `View`（视图，`Inherit<Group, View>`）：
  - ✅ **已实现**：`explicit View(ref_ptr<Camera> camera = {}, ref_ptr<Node> scene_graph = {})` 配对相机 + 场景子图（作为子节点加入）；`camera()` getter + `set_camera()` setter；拷贝构造 + `clone` 覆写（防切片）。
  - **裁剪**：VSG 原版还含 `viewID/features/mask/bins/viewDependentState` 等渲染功能，PLS 最小化仅保留 `camera`（M4/M5 渲染功能按需补回）。

- `ProjectionMatrix` / `ViewMatrix`（**砍掉**）：VSG 用 state 域类包装 `mat4`，PLS 直接内联到 `Camera` 成员，避免为单一矩阵引入包装层。

## 踩坑记录

### 坑 1：GLFW 关闭按钮只置位 `should_close` 标志，不销毁窗口

- **现象**：多窗口示例中点关闭按钮 / 按 Esc 后，窗口画面冻结但不消失，程序也不退出（除非关掉全部窗口）。
- **根因**：GLFW 点击关闭按钮 / Esc 回调只会调用 `glfwSetWindowShouldClose` 置位标志，**GLFW 不会自动销毁窗口**。示例循环只对 `should_close` 的窗口跳过渲染，未释放窗口引用，窗口仍停留在屏幕上。
- **修复**：循环中检测到 `should_close` 时释放 `ref_ptr<Window>`（`window = nullptr`），触发析构调用 `glfwDestroyWindow` 真正销毁。
- **通用规则**：GLFW 的 `shouldClose` 只是「请求关闭」信号，销毁窗口必须由程序侧主动释放资源完成。

### 坑 2：`glfwSetWindowPos` 的坐标是客户区左上角，不是整个窗口

- **现象**：窗口按 `x=0` / `y=0` 摆放时，标题栏/边框被推出屏幕外，看不到标题框。
- **根因**：`glfwSetWindowPos` 的 x/y 是窗口**客户区（内容区）左上角**坐标，标题栏/边框位于其上方与左侧。传 0 会把标题栏推到屏幕顶部之上。
- **修复**：摆放坐标时给标题栏/边框留出空间（如首行 y=40、首列 x=20），或直接用负值交由系统级联放置。
- **通用规则**：GLFW 窗口位置坐标语义是客户区（content area），不含窗口装饰（标题栏/边框）。
