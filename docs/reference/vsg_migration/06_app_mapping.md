# app/ —— 应用/视图/渲染图

VSG `app` 模块的迁移档案。

## 文件清单

| h 文件 | cpp 文件 | 职责 | asg 状态 |
|--------|---------|------|:--------:|
| Camera.h | Camera.cpp | 相机 | ✅已实现（camera.h/camera.cpp，对照说明见下）|
| CloseHandler.h | CloseHandler.cpp | 关闭处理器 | ✅已实现（close_handler.h/cpp，B1）|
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
| Trackball.h | Trackball.cpp | 轨迹球相机操纵 | ✅已实现（trackball.h/cpp，B3，对照说明见下）|
| TransferTask.h | TransferTask.cpp | 传输任务 | |
| UpdateOperations.h | UpdateOperations.cpp | 更新操作 | |
| View.h | View.cpp | 视图 | ✅已实现（view.h/view.cpp，对照说明见下）|
| Viewer.h | Viewer.cpp | 查看器（主循环）| |
| ViewMatrix.h | — | 视图矩阵 | ✅已实现（view_matrix.h，header-only，B2；VSG 亦 header-only 无 .cpp）|
| Window.h | Window.cpp | 窗口抽象 | |
| WindowAdapter.h | WindowAdapter.cpp | 窗口适配器 | |
| WindowResizeHandler.h | WindowResizeHandler.cpp | 窗口 resize 处理器 | |
| WindowTraits.h | WindowTraits.cpp | 窗口特性 | |

## 对照说明

> 里程碑 A 已完成 `Camera`、`View`；里程碑 B 新增 `ViewMatrix`/`LookAt`（B2）、`Trackball`（B3）并完成 `Camera` 集成（B4）。`ProjectionMatrix` 仍砍掉 state 域包装（与 `ViewMatrix` 处置不同，单列说明）。

- `Camera`（相机节点，`Inherit<Node, Camera>`）：
  - ✅ **已实现（B4 更新）**：投影矩阵 `projection_matrix_`（`mat4` 值类型）、视图矩阵 `view_matrix_`（`ref_ptr<ViewMatrix>` 策略对象）、视口 `viewport_`（轻量 `Viewport` 结构），各含 getter/setter；`set_perspective(fovy, aspect, near, far)` 复用 `maths::perspective`（反深度）、`set_look_at(eye, center, up)` 创建 `LookAt` 策略；拷贝构造 + `clone` 覆写（防切片）。
  - **视图矩阵对齐 VSG**：VSG 原版 `Camera` 持 `ref_ptr<ViewMatrix> viewMatrix`，asg 同构（`ref_ptr<ViewMatrix> view_matrix_`），Trackball 通过 `cast<LookAt>()` 直接读写 eye/center/up。
  - **投影矩阵砍掉 state 域包装**：VSG 用 `ref_ptr<ProjectionMatrix>`（state 域类）表达投影，asg 仍以 `mat4` 值类型表达，不引入 ProjectionMatrix state 类。
  - **视口简化**：`Viewport { int x, y, width, height; }`，砍掉 Vulkan 依赖的 minDepth/maxDepth（M4 按需补回）。

- `ViewMatrix` / `LookAt`（**已实现，B2，header-only**）：
  - `ViewMatrix : Inherit<Object, ViewMatrix>`：抽象基类，纯虚 `mat4 transform()`，把「相机位置/朝向」抽象为可插拔策略。
  - `LookAt : Inherit<ViewMatrix, LookAt>`：公有 `vec3 eye/center/up`，构造时正交化 up（对齐 VSG），`transform()` 复用 `maths::lookAt`。
  - **与 VSG 差异（有意裁剪）**：无 io 序列化（裁剪 read/write/type_name）；用 float 而非 VSG 的 double + origin 大坐标平移（无天文尺度需求）；故 header-only 不加 `ASG_API`（虚函数全 inline，vtable 靠 COMDAT 折叠，与 ui 域事件类同一约定）。

- `View`（视图，`Inherit<Group, View>`）：
  - ✅ **已实现**：`explicit View(ref_ptr<Camera> camera = {}, ref_ptr<Node> scene_graph = {})` 配对相机 + 场景子图（作为子节点加入）；`camera()` getter + `set_camera()` setter；拷贝构造 + `clone` 覆写（防切片）。
  - **裁剪**：VSG 原版还含 `viewID/features/mask/bins/viewDependentState` 等渲染功能，asg 最小化仅保留 `camera`（M4/M5 渲染功能按需补回）。

- `ProjectionMatrix`（**砍掉**）：VSG 用 state 域类包装 `mat4`，asg 直接内联到 `Camera::projection_matrix_` 成员，避免为单一矩阵引入包装层。

- `Trackball`（**已实现，B3；2026-10-08 按 VSG 原版完整重写**，`trackball.h/cpp`）：
  轨迹球相机操纵器（`Inherit<Visitor, Trackball>`）。**重写后**响应鼠标（左键轨迹球旋转 / 中键平移 / **右键拖拽缩放** / 滚轮缩放）+ 键盘漫游（`Keyboard` + `FrameEvent` **按帧积分**，键位 = **VSG 原版**：a/d/w/s/q/e 旋转、o/i 与方向键平移）+ 视点预设（`add_key_viewpoint`；空格 = **构造时的启动视角**，`smoothstep` 缓动）+ **惯性 throw**；构造时**缓存 `ref_ptr<LookAt>`**（与 VSG 的 `_lookAt` 一致）。落地见 `CHANGELOG.md` **C37** —— 该次重写同时兑现 `decisions.md` **D58**（键位）与 **D59**（`Keyboard` + `FrameEvent`）。

  与 VSG 原版 `vsg::Trackball` 的差异（裁剪项对齐 roadmap_v2 §3.3）：

  | 差异项 | VSG 原版 | asg（**2026-10-08 重写后**） |
  |--------|---------|---------|
  | 触摸事件 | `TouchDown/Up/MoveEvent` + 双指捏合缩放 | ❌ 不实现（**裁剪**） |
  | 惯性 throw | `supportsThrow` + `_thrown` + FrameEvent 持续运动 | ✅ **已对齐**（`supports_throw`，FrameEvent 驱动） |
  | 视点动画 | `setViewpoint(lookAt, duration)` + smoothstep 插值 | ✅ **已对齐**（`set_viewpoint`，默认 1 秒） |
  | 椭球模型 | `EllipsoidModel`（clampToGlobe / 经纬度视点 / 椭球 pan） | ❌ 不实现（**裁剪**） |
  | 持续按键 | `Keyboard` 类跟踪 + FrameEvent `times()` 平滑加减速 | ✅ **已对齐**（`ui/keyboard.h` + Viewer 每帧 `FrameEvent`） |
  | LookAt 持有 | 构造时缓存 `ref_ptr<LookAt> _lookAt` | ✅ **已对齐**（构造时缓存 `look_at_`；顺带还债③） |
  | 按键映射 | a/d=左右转、w/s=俯仰、q/e=滚转、o/i=前进后退、方向键=平移（**公开成员变量可改键**） | ✅ **已对齐**（`turn_left_key`… `move_down_key` 公开可改；兑现 **D58**） |
  | 缩放算法 | 线性 `eye += lookVector * ratio`（滚轮 `delta.y*0.1`） | ✅ **已对齐**（同式；旧的指数方案废止） |
  | 平移算法 | NDC 归一化 + `distance *= 0.25` 固定系数 | ✅ **已对齐**（同式；旧版 `2*dist/height×像素` ≈ 其 4 倍） |
  | 旋转算法 | `lookAt` 构视图矩阵，eye-space 绕 center 变换 | ✅ **已对齐**（同构） |
  | 轨迹球投影 | `tbc()`：`h = 0.5 + cos(l*PI)*0.5` | ✅ **已对齐**（cos 模型；旧版 Holroyd 废止） |
  | 数值精度 | `double`/`dvec3`/`dmat4` | ⚠️ `float`/`vec3`/`mat4`（**既定裁剪**） |
  | 多窗口 | `windowOffsets` + `addWindow` 坐标偏移 | ⚠️ 多窗口**共享同一相机**（`model_viewer --quad`，有意设计），无坐标偏移机制 |
  | 渲染区域判定 | `withinRenderArea` / `eventRelevant` | ✅ **已对齐**（`within_render_area`；渲染区 = 相机 viewport 优先，否则**窗口客户区**） |
  | handled 置位 | 置 `event.handled = true` 短路分发 | ✅ **已对齐** |
  | 缩放拖拽 | 右键 `zoomButtonMask` 拖拽缩放 | ✅ **已对齐**（`zoom_button_mask`） |
  | Viewpoint 类型 | `{ ref_ptr<LookAt> lookAt; double duration; }` + public `keyViewpointMap` | ✅ **已对齐**（同结构 + `add_key_viewpoint`） |
  | home 视点 | 构造时自动把当前 lookAt 注册为空格键 | ✅ **已对齐**（构造时注册**启动视角**，1 秒缓动） |
  | （**asg 侧 +1**） | — | `ndc` 含 **aspect 校正**（与 VSG 同款）⇒ 轨迹球在**像素空间是正圆**；渲染区尺寸取**客户区**（非帧缓冲）⇒ 修掉旧版"手感随系统缩放漂移"（本机 125% 实测） |

  > **性质分类（2026-10-08 重写后的现状）**：
  > - **已全面对齐上游（13 项）**：惯性 throw、视点缓动、持续按键、LookAt 缓存、按键映射、缩放 / 平移 / 旋转算法、轨迹球投影、渲染区域判定、handled 置位、右键缩放、Viewpoint 类型、home 视点 —— 见上表 ✅ 行（落地 = `CHANGELOG.md` **C37**）；
  > - **裁剪**（无此需求，将来补也不堵演进）：触摸事件、`EllipsoidModel` 大地坐标、`double` 精度、`windowOffsets` 多点拼屏；
  > - **技术债**：**① ~ ⑥ 全部已还**（见下表）。

  **Trackball 技术债清单（债①~⑥）**：

  | 债 | 隐患 | 状态 |
  |----|------|------|
  | ① 惯性 throw + 视点动画 | 无缓动，视点硬切体验差 | ✅ **2026-10-08 已还**（`FrameEvent` + `smoothstep` 缓动，C37） |
  | ② 持续按键用 GLFW auto-repeat | 系统级 ~500ms 连发延迟 + 跨平台速率不一致 | ✅ **2026-10-08 已还**（`ui/keyboard.h`，C37） |
  | ③ LookAt 实时 `cast<LookAt>()` 不缓存 | 引入第二个 `ViewMatrix` 子类时 cast 静默失败 | ✅ **2026-10-08 已还**（构造时缓存，C37） |
  | ④ 多窗口 | 事件结构无窗口 id/offset | ✅ **2026-09 已还**（事件带 `window_` 弱引用）；多窗共享同一相机为有意设计 |
  | ⑤ 渲染区域判定 | 多 viewport 下事件误响应非本 view 区域 | ✅ **2026-10-08 已还**（`within_render_area`，C37） |
  | ⑥ handled 不置位 | 多处理器共存时事件被重复处理 | ✅ **2026-10-08 已还**（消费即置位，C37） |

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
