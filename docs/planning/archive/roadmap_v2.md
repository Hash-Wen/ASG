# PLS 路线图 v2：架构纠正 + 里程碑 B/C/D

> **状态（2026-09-07）：已结束 / 归档。** B/C/D 里程碑与「完整 core」对齐（§9）已全部交付。
> 未决清单与新增工作统一承接至 **v3**（`docs/planning/archive/roadmap_v3.md`）：
> - §3.2 搁置项中的「多线程提交 / StateGroup 材质 / CommandGraph」随**里程碑 E** 触发；
> - §4.4 Trackball 债①③⑤ 未还（④⑥ 已部分偿还：多窗口 `--quad` 落地、事件以 `window_`
>   弱引用标源 + handled 短路分发）；
> - §9 core 尾项（Object 自定义内存分配与类外工具）按需补；
> - §6.3 的 GL MVP 遗留已由 `docs/troubleshooting/gl_backend.md` §7/§8.4 解决（本文件该行已修订）。
> 本文件正文作为 v2 历史存档保留，除必要的过时状态行修订外不再修改。

> 本路线图接续 v1（`docs/planning/archive/roadmap.md`，里程碑 A M0~M5，**已全部完成并存档**）。
> v2 做两件事：
> 1. **纠正里程碑 A 为求快而做的架构取舍**（Geometry 简化、state 域内联、io 零依赖），对齐 VSG 生态布局；
> 2. 推进 **B 相机交互 → C 纹理系统 → D 模型加载 + 日志** 三个里程碑。
>
> 原则（继承 AGENTS.md 第 1 节）：**不保留向后兼容**，旧接口直接删；**参考 VSG 已验证模式**，除后端渲染实现外不偏离 VSG 设计。

---

## 0. 背景：为什么要 v2

里程碑 A 的目标是「用最小代价验证开窗 → 场景图 → MVP → DG 渲染的端到端链路可用」，为此牺牲了架构纯度：

| 里程碑 A 的取舍 | v2 纠正方向 | 对齐 VSG |
|---|---|---|
| `Geometry::Vertex` 交错结构体（position+color） | 重构为**分离数组**（vertex/texcoord/color + indices） | `vsg::Geometry` 用 `Data` 数组 + `BufferInfo`，无 Vertex struct |
| 纹理/状态内联在 `RenderEngine`，无独立域 | **新建 `state` 域**（纯数据 Image/Sampler） | `vsg/state/`（Image、Sampler、DescriptorImage） |
| `Camera` 裸 `mat4 view_matrix_` | **`ViewMatrix` 抽象 + `LookAt` 实现**，Camera 持 `ref_ptr<ViewMatrix>` | `vsg/app/ViewMatrix.h` 的 `LookAt : ViewMatrix` |
| obj 解析未规划（自研 or 三方） | **新建 `pls_data_bridge` 工程**（ReaderWriter 插件式，与 examples 平级） | `vsgXchange`（插件库，obj 走 Assimp） |
| 键盘漫游未规划 | **键盘漫游并入里程碑 B**（WASD/QE/JKILUO + 视点键） | `vsg::Trackball` 内置键盘 |

---

## 1. 五个决策点：VSG 对齐结论（已确认）

> 以下均以 VSG 1.1.16 本地源码（`F:\03_WORKSPACE\Clion\.github_codes\VulkanSceneGraph`）为准核对。

| # | 决策点 | VSG 事实 | PLS v2 动作 | 状态 |
|---|--------|---------|------------|:---:|
| 1 | 顶点结构 | **无 `Vertex` struct**；`Geometry` 持分离 `Data` 数组（`vertexArray`/`normalArray`/`texCoordArray`/`colorArray`）+ `indices`，`BufferInfo` 描述 attribute 绑定 | 重构 `nodes::Geometry` 为分离数组（含 `indices`），保留 `color_array` 兼容现有彩色示例 | ✅ 已确认 |
| 2 | 纹理纯数据域 | 1.1.16 **已删 `Texture2D`**；纹理 = `Image`（含 `Data` 像素）+ `Sampler`（采样参数），纯数据不碰 Vulkan，位于 `vsg/state/` | **新建 `state` 域**（`include/pls/state/` + `src/state/`），`Image`/`Sampler` 纯数据；`backend` 评估拆分 | ✅ 已确认 |
| 3 | Trackball LookAt 语义 | `LookAt : ViewMatrix`（公有 `dvec3 eye/center/up`，`transform()` 返回 mat4）；`Camera` 持 `ref_ptr<ViewMatrix> viewMatrix`；Trackball 持 `_lookAt` 直接改 eye/center/up | `app` 域新增 `ViewMatrix` 抽象 + `LookAt` 实现；`Camera` 改持 `ref_ptr<ViewMatrix>`；Trackball 共享 LookAt | ✅ 已确认 |
| 4 | obj 解析 | VSG 主库**无 obj 解析器**；obj 经 `vsgXchange` 插件的 **Assimp 可选组件**支持（`vsgXchange::assimp`） | 新建工程 `pls_data_bridge`（对齐 vsgXchange，与 examples 平级同仓库）；解析库用 **Assimp**（vcpkg 现成，后续接各种头文件格式不用再换） | ✅ 已确认 |
| 5 | 键盘漫游 | `vsg::Trackball` **内置键盘**：`a/d/e/q/w/s` 平移、`j/l/i/k/u/o` 旋转、空格回预设视点 | 键盘漫游**并入里程碑 B**，与鼠标同入 Trackball | ✅ 已确认 |

---

## 2. 工程结构变更

### 2.1 新增 `state` 域（pls 库内）

对齐 `vsg/state/`。本阶段只承载**纯数据/纯配置**，不碰 DG：

| PLS 文件 | 对齐 VSG | 职责 |
|---------|---------|------|
| `state/image.h` | `vsg/state/Image.h` | 纹理纯数据：`ref_ptr<Data> data` + 宽高/格式/布局（像素数据来自程序化生成或 bridge 加载） |
| `state/sampler.h` | `vsg/state/Sampler.h` | 采样参数：过滤、寻址、各向异性（纯配置） |

> VSG 1.1 中 Image/Sampler 经 `DescriptorImage` 绑定，渲染时后端据此建 DG `ITexture`。PLS 本阶段由 `backend` 在 `RecordTraversal` 中消费这两个纯数据对象建 DG 资源（见 §5.1 C4 步骤），`DescriptorImage` 视需要再引入。

**约束**：`state` 域**零外部依赖、不 include DG**（与 core/maths/nodes/io 同级）；`backend` 仍是唯一 include DG 头文件的域。

### 2.2 新建 `pls_data_bridge` 工程（对齐 vsgXchange）

| 项 | PLS v2 | 对齐 vsgXchange |
|----|--------|----------------|
| 定位 | 独立 CMake 工程（与 examples 平级同仓库），**外部数据读取**（模型/图片等格式 → pls 纯数据对象）；`pls` 主库仅维护场景图规则，不内置解析器 | 独立插件库，格式 → VSG 数据结构 |
| 位置 | `pls_project/pls_data_bridge/`（与 `examples` 平级，同仓库；当前不分离，后续按需迁出） | 独立仓库 |
| 命名空间 | `pls_data_bridge::`（独立库，不并入 `pls::`） | `vsgXchange::` |
| 架构 | `ReaderWriter` 插件式：统一 `read()` 接口 + 扩展名/协议分派（`Options` 或简化注册表） | `vsg::ReaderWriter` + `vsg::Options` 组合分发 |
| 依赖 | pls 库（纯数据接口）+ assimp（vcpkg） | VSG + Assimp/FreeImage 等 |
| 本阶段范围 | obj 解析（D 里程碑） | 多格式插件 |

### 2.3 `backend` 拆分评估（决策点 2 附带的评估任务）

当前 `render_engine.cpp`（~480 行）内联了 shader 源码、PSO 创建、MVP/顶点缓冲、场景遍历收集器、绘制命令。参考 VSG 分层，拆分方向：

| 当前内联逻辑 | 拆分去向 | 对齐 VSG |
|---|---|---|
| 设备/交换链/上下文创建 | **留在 `RenderEngine`**（职责：设备与交换链生命周期） | `vsg/vk/Device`、`Swapchain` |
| 场景遍历收集顶点 | 新建 `backend/record_traversal.*`（遍历场景 → DG 命令） | `vsg::RecordTraversal` |
| shader/PSO/缓冲创建 | 留在 backend 但**按资源类型拆分**为内部工具（`backend` 内部私有，不新建头文件对外），消费 `state` 域纯数据 | `vsg/state/GraphicsPipeline` 等（PLS 保持 backend 内部私有） |
| 绘制命令（SetPipelineState/Draw） | 移入 `record_traversal` | `vsg::Draw`/`VertexIndexDraw` 命令 |

> 评估结论：`RenderEngine` 瘦身为「设备 + 交换链 + 呈现」；绘制链路移到 `RecordTraversal`；`state` 域只放纯数据，**不**把 DG 资源封装类搬到 state 域（PLS 决策 D3：backend 仍是唯一碰 DG 的域）。评估在 C 里程碑落地时细化。

---

## 3. 继承 v1 的未完成 / 搁置 / 暂缓项

以下均来自 `docs/planning/archive/roadmap.md`（v1）明确标注，v2 逐项继承并标注去向。

### 3.1 暂缓项（v1 明确"暂缓"，v2 排期）

| v1 条目 | 出处 | v2 去向 |
|--------|------|---------|
| `io/logger.h`（M0 标注"暂缓，后续自实现，不用 spdlog"） | roadmap.md M0 | **D1 里程碑补齐**（obj 解析报错需要），自实现、零依赖 |

### 3.2 搁置项（v1 标注"后续/再引入"，v2 继续搁置或纳入）

| v1 条目 | 出处 | v2 处置 |
|--------|------|---------|
| `WindowAdapter`（B 路径：第三方窗口适配） | 映射表 ⬜后续 | 继续搁置 |
| `CommandGraph`（多视图/多 pass） | 映射表 ⬜后续 | 继续搁置 |
| `CompileTraversal`（预编译） | 映射表 ➖ | 维持不做（DG 资源即时创建） |
| 状态集 `StateGroup` | 边界 ❌ | 搁置（材质系统引入时再评估） |
| 视锥剔除 / bin 排序 / LOD | 边界 ❌ | 继续搁置 |
| 多线程提交 / `threading` 域 | 边界 ❌ | 继续搁置 |
| 动画 / DatabasePager | 边界 ❌ | 继续搁置 |
| 事件回调体系 | 边界 ❌ | **部分纳入 B**：鼠标/键盘事件接入（Trackball 需要）；其余回调继续搁置 |
| `Geometry` compare / read/write 序列化 | geometry.h 注释 | ✅ 已纳入（io 阶段 9：Group/Geometry 序列化 + 三态 compare，见 08_io_mapping.md「引爆全库」） |

### 3.3 明确不做（v2 维持或新增）

| 条目 | 说明 |
|------|------|
| 触摸 | VSG Trackball 裁剪项（与 v1 一致，新增）；惯性 throw / 视点动画 → 归为技术债（见 §4.4），非「不做」 |
| 多窗口下每窗口独立 Trackball | B 先挂单窗，multi_backend 延后 |
| MTL 材质 / `vn` 法线 | obj 先不光照，法线留光照里程碑 |
| `stb_image` 加载真实图片 | C 用程序化棋盘格；真实图片 D 后按需引入 |
| 纹理过滤/各向异性/纹理阵列 | 采样参数只留最简集合 |
| 独立 `threading` 域 | 维持不做 |

---

## 4. 里程碑 B：相机交互（鼠标轨道 + 键盘漫游）

**目标**：Trackball 操纵器（参考 `vsg::Trackball`）接管相机，鼠标 + 键盘控制查看场景。

### 4.1 步骤

| # | 步骤 | 域 | 内容 | 依赖 | 状态 |
|---|------|----|------|------|:---:|
| B1 | 事件接入 | app | `Window` 加 GLFW 回调（button/motion/scroll/key）→ 内部事件结构；提供事件注册/回调列表 | 无 | ✅ 完成 |
| B2 | `ViewMatrix` / `LookAt` | app | `app/view_matrix.h`：`ViewMatrix` 抽象（`mat4 transform()`）；`LookAt : Inherit<ViewMatrix, LookAt>`，公有 `vec3 eye/center/up`，构造时正交化 up；`transform()` 复用 `maths::lookAt` | 无 | ✅ 完成 |
| B3 | `Trackball` | app | 鼠标：左键 rotate（轨迹球坐标叉积求轴 + asin 求角）、中键 pan（沿视线移动 eye+center）、右键/滚轮 zoom（改 eye-center 距离）；键盘：平移 `a/d/e/q/w/s`、旋转 `j/l/i/k/u/o`、视点键（空格回预设）；支持 `viewpoint` 预设 | B1 | ✅ 完成 |
| B4 | Camera 集成 | app | `Camera` 改持 `ref_ptr<ViewMatrix> view_matrix_`（替代裸 mat4）；`set_look_at` 改为创建 LookAt；Trackball 与 Camera 共享同一 LookAt 实例 | B2 | ✅ 完成 |
| B5 | Viewer 挂载 | app | `Viewer` 帧循环把事件喂给 Trackball（`advance` 阶段）；`examples/viewer` 与 `examples/multi_backend` 挂上 Trackball | B1/B3/B4 | ✅ 完成 |

### 4.2 验收

- ✅ 左键拖拽旋转、中键平移、滚轮缩放两个彩色三角形，无漂移；
- ✅ WASD/QE 平移、JKILUO 旋转、空格回视点正常；
- ✅ `Camera::view_matrix_` 经 `LookAt::transform()` 动态更新，渲染正确。

### 4.3 完成总结（B 里程碑已交付）

- **B1 事件接入**：`ui` 域 13 个事件类（header-only，无 `PLS_API`，见 `docs/reference/vsg_migration/13_ui_mapping.md`）+ `Window` GLFW 回调构造事件 → `Viewer` 分发；`CloseHandler`（Esc 关闭）落地。
- **B2 `ViewMatrix`/`LookAt`**：`app/view_matrix.h`（header-only），`ViewMatrix` 抽象 + `LookAt` 公有 `eye/center/up`（构造时正交化 up），复用 `maths::lookAt`。
- **B3 `Trackball`**：`app/trackball.h/cpp`，鼠标（左键轨迹球旋转 / 中键平移 / 滚轮缩放）+ 键盘漫游（WASD+QE 平移、JKILUO 旋转、空格回视点、数字键预设）+ 视点预设。
- **B4 Camera 集成**：`Camera` 改持 `ref_ptr<ViewMatrix> view_matrix_`（替代裸 mat4），Trackball 与 Camera 共享同一 `LookAt` 实例。
- **B5 Viewer 挂载**：`examples/viewer` 与 `examples/multi_backend` 挂上 Trackball（后者 MVP 改为每帧重算）。

**与 VSG 原版 `vsg::Trackball` 的差异**（性质分类与完整对照见 `docs/reference/vsg_migration/06_app_mapping.md`）：
- **裁剪**：触摸、椭球模型、数值精度 float、右键缩放拖拽；
- **简化**（含更优）：缩放改指数、平移按窗口高度归一化、轨迹球 Holroyd 投影、按键映射 WASD+JKILUO、Viewpoint 用 vec3 三元组、home 手动注册；
- **技术债**（须显式还，见 §4.4）：惯性 throw / 视点动画、持续按键 auto-repeat、LookAt 实时 cast 不缓存、多窗口、渲染区域判定、handled 不置位。

### 4.4 技术债清单（Trackball 债①~⑥）

> 这些不是「裁剪」，而是为 B 快速跑通选的更脆/更差替代，必须在对应里程碑显式归还。详细对照见 `docs/reference/vsg_migration/06_app_mapping.md`。
>
> **偿还状态（2026-09-07 核对）**：④ 已基本偿还（`model_viewer --quad` 多窗口落地；事件经
> `WindowEvent::window_` 弱引用标识来源窗口，等价于窗口 id）；⑥ 部分偿还（分发已实现
> handled 短路，但 handler 普遍未主动置位）；① 惯性 throw/视点动画、② 键盘 auto-repeat、
> ③ LookAt cast 缓存、⑤ 渲染区域判定 **未还**，随动画系统/多 viewport 需求排期（→ v3）。
>
> **偿还状态（2026-10-08 更新）：① ② ③ ⑤ ⑥ 全部已还** —— Trackball 按 VSG 原版**完整重写**：
> 新增 `ui/keyboard.h` + `ui/frame_event.h` 并由 Viewer 每帧派发 ⇒ ① 惯性 throw 与视点
> `smoothstep` 缓动、② 持续按键（不再依赖 GLFW auto-repeat）；构造时缓存 `ref_ptr<LookAt>`
> ⇒ ③；`withinRenderArea` / `eventRelevant` ⇒ ⑤；事件被消费即置位 `handled_` ⇒ ⑥。
> ④ 的"每窗口独立 Trackball"仍未做（多窗共享同一相机是有意设计，见 `model_viewer --quad`）。
> 落地见 `CHANGELOG.md` **C37**，逐项对照见 `reference/vsg_migration/06_app_mapping.md`。

| 债 | 隐患 | 还债时机 / 里程碑 |
|----|------|------------------|
| ① 惯性 throw + 视点动画 | 无缓动，视点硬切体验差 | C/D 动画系统建成后（`FrameStamp`/`FrameEvent`）补 |
| ② 持续按键用 GLFW auto-repeat | 系统级连发延迟 + 跨平台速率不一致 | C/D 动画系统时用 `Keyboard`+`FrameEvent` 替换（见 `13_ui_mapping.md`） |
| ③ LookAt 实时 `cast<LookAt>()` 不缓存 | 隐式前提「view_matrix 恒为 LookAt」，引入第二个 `ViewMatrix` 子类时静默失败 | 引入第二个 `ViewMatrix` 子类前，改构造时缓存 `ref_ptr<LookAt>` |
| ④ 多窗口 | 事件结构无窗口 id/offset | 做 `multi_backend` 多窗前，先给事件结构加窗口标识 |
| ⑤ 渲染区域判定 | 多 viewport 下事件误响应非本 view 区域 | 引入多 view / viewport 时补 `withinRenderArea` |
| ⑥ handled 不置位 | 多处理器共存时事件被重复处理 | 事件分发链严格化（handled 短路）时补 |

---

## 5. 里程碑 C：纹理系统（贴图盒子）

**目标**：Geometry 重构为 VSG 式分离数组 + `state` 域纹理纯数据 + backend 纹理管线，渲染贴图盒子。

### 5.1 步骤

| # | 步骤 | 域 | 内容 | 依赖 | 状态 |
|---|------|----|------|------|:---:|
| C1 | Geometry 重构 | nodes | `Geometry` 拆为分离数组：`vertex_array`（vec3）、`tex_coord_array`（vec2）、`color_array`（vec3，兼容现有彩色示例）、`indices`；`Vertex` struct 删除；`assign` 相应调整 | 无 | ✅ 完成 |
| C2 | `state` 域 | state | `Image`（像素 `Data` + 宽高/格式）、`Sampler`（过滤/寻址参数），纯数据零依赖 | 无 | ✅ 完成 |
| C3 | 立方体生成器 | maths/nodes | 带 UV 的盒子生成（6 面、每面独立 UV、24 顶点 + 36 索引），复用 `maths::Box` | C1 | ✅ 完成 |
| C4 | backend 拆分 + 纹理管线 | backend | 按 2.3 拆分 `RecordTraversal`；顶点布局改分离数组绑定（UV attribute）；`Image`/`Sampler` → DG `ITexture` + sampler；HLSL shader 加采样；管线绑定 | C1/C2 | ✅ 完成 |
| C5 | 程序化棋盘格 | 示例 | 代码生成棋盘格纹理（零新依赖），验证「顶点 → 纹理 → 采样」端到端 | C2/C4 | ✅ 完成 |

### 5.2 验收

- 贴图盒子纹理方向正确（UV 无翻转/错位），随相机旋转正常（验证 B）；
- 现有彩色三角形示例经重构后仍正常渲染（color_array 路径）。

### 5.3 C1 完成总结（已交付）

- **`Geometry` 分离数组重构**（`include/pls/nodes/geometry.h`）：删除 `Vertex` 交错结构体与 `Vertices` 别名，改四个公有 `ref_ptr<Data>` 成员（`vertex_array`/`tex_coord_array`/`color_array`/`indices`，对齐 VSG 公有成员直接读写风格）；`assign` 收窄为仅设 `vertex_array` 的便捷接口；拷贝构造/`clone`/`class_name` 相应调整。
- **`Array<T>` 补内容 `compare`**（`core/array.h`，C1 支撑）：PLS `Data::compare` 只比元数据，`Array::compare` 追加元素个数 + 逐元素三态比较（对齐 VSG `Array::compare`），`Geometry::compare` 依赖它做数组内容比较。
- **序列化**（`src/nodes/geometry.cpp`）：`read/write` 改为四个成员逐个对象引用读写（共享引用去重与 Group 子节点一致）；`compare` 四成员逐个 `ref_ptr` 解引用递归比较。
- **backend 双顶点缓冲**（`src/backend/render_engine.cpp`）：`VertexCollector` 改收集分离 position/color 数组（颜色缺失补白）；顶点布局改两 attribute（ATTRIB0 position slot0 / ATTRIB1 color slot1）；`ensure_vertex_buffer` 泛化为 `ensure_buffer` 双缓冲复用；绘制按位置缓冲数量。
- **示例/测试**：`examples/viewer`、`examples/multi_backend` 改分离数组构造；测试补分离数组存取/`assign`/compare 差异断言，round-trip 树带 `tex_coord_array`（Vec2Array）+ `indices`（UShortArray）。
- **`type_name` 内置类型规范化**（`core/type_name.h`）：MSVC typeid 把 `uint16_t` 展开为 `unsigned short`（GCC demangle 为 `short unsigned int`），含空格导致 ascii 分词把类名截断（`Array<unsigned`）→ 在 `strip_qualifiers` 末尾把「含空格的」内置展开名统一映射到 cstdint 别名（无空格原生名不动，与既有 `type_name` 断言一致）。
- **测试**：48 用例 / 265 断言全绿，lint 零新增诊断。

### 5.4 C2 完成总结（已交付）

- **`state` 域新建**：`include/pls/state/image.h` + `sampler.h`、`src/state/image.cpp` + `sampler.cpp`（对齐 `vsg/state/Image.h`/`Sampler.h`，裁剪详见 `docs/reference/vsg_migration/04_state_mapping.md`）。
- **`Image`**（`Inherit<Object, Image>`，带 `PLS_API`）：公有 `ref_ptr<Data> data` + `uint32_t format`（VkFormat 数值，0 = 未定义）；构造函数从 `data->properties.format` 继承 format（对齐 VSG 构造函数）；`width()/height()` 转发 Data（不重复存成员避免两处不一致）；裁剪 Vulkan 资源字段（`_implementation`/`vk()`/`compile()` 等）与 RGB→RGBA remap。
- **`Sampler`**：6 个最简成员（`Filter`/`AddressMode` 枚举 + `max_anisotropy`，VSG 原版 15 个 Vulkan 成员裁剪 9 个：mipmapMode/mipLodBias/anisotropyEnable/compareEnable/compareOp/minLod/maxLod/borderColor/unnormalizedCoordinates）；枚举值对齐 VkFilter/VkSamplerAddressMode（backend 1:1 数值互转）；`max_anisotropy > 0` 即启用各向异性（anisotropyEnable 语义并入）。
- **序列化**：`read/write/compare/clone/class_name` 仿 `geometry.cpp` 范式；枚举经 `read_value<uint32_t>` 通道（与 `Data::read` 的 origin 一致）；`Image::compare` 含 data 三态比较 + format 数值比较。
- **CMake**：`src/CMakeLists.txt` 在 nodes 与 app 之间追加 `state/image.cpp` + `state/sampler.cpp`；头注释功能域清单更新（零依赖域五→六）。
- **测试**：`register_io_round_trip_types()` 注册 `pls::Image`/`pls::Sampler`；新增 4 用例（Sampler 默认值与克隆、Sampler round-trip、Image 构造继承 format + round-trip、Image/Sampler compare 差异）。

### 5.5 C3 完成总结（已交付）

- **生成器**：`include/pls/nodes/geometry_builder.h` + `src/nodes/geometry_builder.cpp`——自由函数 `PLS_API create_box(const box& bb = 单位立方体)`（对齐 VSG `utils/Builder.h` 的 `createBox` 非 wireframe 分支），返回带 UV 的分离数组 `Geometry`。详档见 `docs/reference/vsg_migration/03_nodes_mapping.md`「几何体生成器（C3）」。
- **数据规格**：24 顶点（6 面 × 4，front/right/far/left/bottom/top 顺序逐字对齐 VSG）+ 36 索引（每面 `(0,1,2)(0,2,3)`）+ 每面独立 UV（`(0,0)(1,0)(1,1)(0,1)`，(0,0) 左下，固定 VSG `y_texcoord` 默认分支）。
- **裁剪**：砍掉 `GeometryInfo`/`StateInfo`/`ShaderSet`/`VertexIndexDraw`/实例化/transform/缓存/`decorateAndCompileIfRequired` 全部依赖；不产 normals（D3 接 `normal_array`）；UV 翻转感知裁剪（backend 消费时按需）。
- **CMake**：`src/CMakeLists.txt` 在 `nodes/geometry.cpp` 后追加 `nodes/geometry_builder.cpp`。
- **测试**：新增 3 用例 257 断言（默认单位盒结构：24/36/UV 模式/索引范围、自定义盒角点公式、ascii round-trip 经 `compare` 校验）。

### 5.6 C4 完成总结（已交付）

- **`RecordTraversal` 拆分**（backend 域）：`include/pls/backend/record_traversal.h` + `src/backend/record_traversal.cpp`（PIMPL 封装 DG，公共接口不泄漏）。`RenderEngine` 瘦身为「设备 + 交换链 + 呈现」，`render_frame`/`resize` 委托 `RecordTraversal`。详档见 `docs/reference/vsg_migration/16_backend_mapping.md`「RecordTraversal（C4 拆分）」。
- **纹理挂载（决策 A）**：`Geometry` 新增 `ref_ptr<Image> image` + `ref_ptr<Sampler> sampler`（纹理随几何走，替代被砍的 StateGroup/DescriptorImage）；拷贝构造/clone/read/write/compare 全同步更新。这是对 C1 已交付 `Geometry` 的有意扩展。
- **统一纹理管线**：HLSL VS 传 UV（ATTRIB1 slot2）+ color（ATTRIB2 slot1），PS `Texture2D`×`SamplerState` 采样 × 顶点颜色；无纹理几何用 1×1 白纹理兜底、无采样器用默认线性，单 PSO 覆盖纯色与贴图两路径。顶点布局：position slot0 / color slot1 / uv slot2（C1 已定 slot）。
- **DrawIndexed（D4 提前）**：有 `indices` 走 `DrawIndexed`（`create_box` 的 36 索引直接用），无则 `Draw`。
- **资源消费**：`Image`/`Sampler` → DG `ITexture`/`ISampler`（经 switch 显式枚举映射，见 16_backend_mapping 新坑）；缓冲/纹理按 `Data*`/`Image*` + 修改计数缓存复用。
- **CMake**：`backend/record_traversal.cpp` 追加到源文件清单。
- **测试**：`register_io_round_trip_types()` 注册 `Vec4Array`（纹理像素容器）；新增 Geometry 纹理挂载 round-trip（clone/compare/ascii+binary/image 像素往返）。
- **验证**：库 + 示例编译通过，56 用例 / 572 断言全绿。⚠️ 渲染结果需真实窗口人工验证（本环境无头，无法自动跑 viewer）。

### 5.7 C5 完成总结（已交付）

- **`Array2D<T>` 二维数据数组**（`include/pls/core/array2d.h`）：对齐 VSG `Array2D` + PLS `Array<T>` 范式（`dimensions()`=2、`operator()(i,j)` 2D 访问、行主序、accept 派发到 `Visitor::apply(Data&)`、io read/write 对齐）。别名 `UBVec4Array2D = Array2D<ubvec4>`（RGBA8 像素，每像素 4 字节）。
- **像素选型**：棋盘格用 **RGBA8**（`ubvec4`，每像素 4 字节），与 `TEX_FORMAT_RGBA8_UNORM` 天然匹配；放弃 `Vec4Array`+`RGBA32_FLOAT` 最简方案（内存 4 倍、偏离主流）。
- **stride bug 修复**（`record_traversal` 的 `ensure_texture`）：`sub_res.Stride` 原本取 `pixel->stride()` 是元素 stride（`Array2D<ubvec4>`=4），而 DG 期望 row pitch（`width × pixel_size = 256×4=1024`）——Vulkan 后端断言 `TextureVkImpl::InitializeTextureContent: stride is too small`，已修为 `width × value_size`；D3D11/D3D12/GL 此前静默容忍。
- **VkFormat→DG format 映射**：`properties.format=37`（`VK_FORMAT_R8G8B8A8_UNORM`）→ `td.Format=28`（`TEX_FORMAT_RGBA8_UNORM`），确保 `_texture` 内部查表正确。
- **示例**：`examples/checker_texture`——程序化 256×256 棋盘格（每格 32px=8×8 棋盘）→ `Image`（format 继承 data）→ `create_box` 贴图 → viewer 四后端实机验证全部 `texture created 256x256 fmt=28` 且无 stride 错误。

---

## 6. 里程碑 D：模型加载 + 日志

**目标**：补上 v1 暂缓的 Logger；`pls_data_bridge` 工程落地；obj 模型正确加载渲染。

### 6.1 步骤

| # | 步骤 | 域/工程 | 内容 | 依赖 | 状态 |
|---|------|---------|------|------|:---:|
| D1 | `Logger` | io | 自实现、零依赖（v1 暂缓项补齐）：级别过滤、格式化输出、错误码接口；供 obj 解析报错使用 | 无 | ✅ 完成 |
| D2 | `pls_data_bridge` 骨架 | bridge | `ReaderWriter` 插件式接口 + 扩展名分派（简化 Options）；CMake 独立工程（与 examples 平级），链接 pls + assimp + stb | 无 | ✅ 完成 |
| D3 | obj 解析 | bridge | assimp（`aiMesh` 提取 `v/vt/f` 子集）→ `Geometry` 分离数组（position + uv + indices + 材质贴图；`vn` 法线先丢，光照里程碑再接）；顶点去重/索引化 | D1/D2/C1 | ✅ 完成 |
| D4 | 索引缓冲绘制 | backend | 后端 `DrawIndexed`（Geometry 已带 `indices`），已提前于 C4 完成 | C4 | ✅ 完成 |
| D5 | 示例收口 | 示例 | 加载真实 obj（female02）+ 贴图，Trackball 控制查看 | B/C/D3 | ✅ 完成 |

### 6.2 验收

- obj 模型正确加载渲染（位置/UV/面正确）；加载失败有日志输出；
- 报错路径走 `Logger`，不静默失败。

### 6.3 D 完成总结（已交付）

- **D1 `Logger`**（`include/pls/io/logger.h` + `src/io/logger.cpp`）：自实现、零依赖（v1 暂缓项补齐）。`Logger` 抽象基类 + `StdLogger` 默认实现（debug/info 送 stdout，warn/error/fatal 送 stderr），`std::format` 格式串接口（`std::format_string` 编译期校验），级别过滤（`level` 公共成员），全局便捷函数 `pls::info/debug/warn/error/fatal/log`；`fatal` 仅输出不抛异常/不终止（PLS 禁用异常）。`StdLogger::write_line` 已加 `fflush`（stdout/stderr 重定向为块缓冲时，崩溃/强杀未 flush 日志整体丢失）。差异与裁剪详见 `08_io_mapping.md`「Logger（阶段 3）」。
- **D2 `pls_data_bridge` 工程**（`pls_data_bridge/`，与 examples 平级，对齐 vsgXchange）：静态库，命名空间 `pls_data_bridge::`（不并入 `pls::`），CMake 链 `pls::pls` + `assimp::assimp`（vcpkg manifest 已加 `assimp`、`stb`）。`AssimpReaderWriter` 继承 `pls::ReaderWriter`，PIMPL 隐藏 assimp 头，`read()` 用 `pls::compatible_extension` 判定扩展名（`.obj/.gltf/.glb/.fbx/.dae/.3ds/.ply/.stl/.x`）。`pls::Path` 在 Windows 是 `wchar_t`，传 assimp 须 `filename.string()` 转 UTF-8。
- **D3 obj 解析**（`assimp_reader_writer.cpp`）：`aiScene → pls::Node` 转换——`aiMesh → pls::Geometry` 分离数组（`vertex_array`=Vec3Array position、`tex_coord_array`=Vec2Array uv（无则留空）、`indices`=UIntArray uint32）；`aiNode` 树 → `pls::Group`（递归，节点 mesh 并入自身 group）；`vn` 法线按 roadmap D3「先丢，光照里程碑再接」不生成 `normal_array`。import flags = `Triangulate | FlipUVs | SortByPType | OptimizeMeshes | ImproveCacheLocality`（`FlipUVs` 修正 obj 与图形 API 的 V 方向约定差异，否则贴图上下颠倒；不用 `JoinIdenticalVertices`/`OptimizeGraph`，避免破坏纹理接缝）。**材质贴图**：`aiMaterial` 的 DIFFUSE 贴图经 **stb_image** 解码成 `pls::Image`（RGBA8 `Array2D<ubvec4>`）挂到 `Geometry`，路径相对模型文件目录解析，无贴图/解码失败则 image 为空（backend 兜底白纹理）。
- **D4 索引缓冲绘制**：`DrawIndexed` 已提前于 C4 完成（`record_traversal` 有 `indices` 走 `DrawIndexed`、无则 `Draw`）。后续修复**索引类型 bug**：原写死 `VT_UINT16`，但 AssimpReaderWriter 用 `UIntArray`（uint32）存索引 → DG 按 uint16 错位解释致顶点乱连，已改为按 `indices->value_size()==sizeof(uint16_t)` 动态选 `VT_UINT16`/`VT_UINT32`。
- **D5 示例收口**：`examples/model_viewer` 加载真实 `female02` 人体模型（6 mesh、多贴图）+ Trackball 查看，`-m d3d11/d3d12/gl/vk` 选后端；`examples/data_bridge_demo` 验证 `pls::read` 经 AssimpReaderWriter 读 obj 并 dump 场景树。
- **D5 后修复的真实 bug**（真实多 mesh 模型才暴露，此前 C5 单纹理单几何未暴露）：① 兜底缓冲固定容量假设崩溃（无 UV/无颜色几何顶点超 256 即 assert）→ 改为按需创建（`ensure_fallback_buffer` 按 `vertex_count` 建 IMMUTABLE 填充缓冲，按 `vertex_array` 指针缓存）；② `g_tex` 纹理变量 `MUTABLE` 不能多纹理（同一 SRB 上 MUTABLE 变量已绑非空资源再绑另一个被 DG 禁止）→ 改 `SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC`，`CommitShaderResources` 前 `Set`，per-geometry 多纹理正常；③ 模型坐标超大（female02 高 168 单位）相机对不上 → `model_viewer` 按**真实尺寸显示**并自动适配相机（只读收集 AABB 求包围球，按包围球半径与视野算观察距离落位 eye，near/far 随模型尺度自适应，不动顶点数据）。
- ~~**遗留（下里程碑处理）**~~ **已解决（2026-09-07 修订）**：当时怀疑 OpenGL 后端 MVP uniform 在 GL shader 读到全零矩阵，根因实为 **Window 构造的空首帧破坏 DG GL 后端状态**（见 `docs/troubleshooting/gl_backend.md` §7 根因修复，MVP uniform 正常）；其后 GL 多纹理缺陷又经 **texture array 统一纹理路线**彻底绕开（同文档 §8.4，2026-09-07）。

---

## 7. 依赖顺序

```
B1(事件) → B2(ViewMatrix/LookAt) → B3(Trackball) → B4(Camera) → B5(Viewer 挂载)
                                                                      ↘
C1(Geometry 重构) → C2(state 域) → C3(立方体) → C4(backend 拆分+纹理) → C5(棋盘格)
                                                                      ↘
D1(Logger) → D2(bridge 骨架) → D3(obj 解析) → D4(DrawIndexed) → D5(示例收口)
```

- **B 独立**（不碰 Geometry/纹理），最先做；
- **C 是最大跨越**（Geometry 重构 + state 域 + backend 拆分三处联动），且 B5 依赖其后的相机验证；
- **D 依赖 C1**（分离数组 + indices），并独立落地 bridge 工程。
- 关键路径：**B → C → D**；B 与 C 中「C1 重构」可并行于 B 的相机工作（不冲突文件域），但为降低风险仍按顺序推进。

---

## 8. 里程碑 A 存档说明

v1（`docs/planning/archive/roadmap.md`）记录 M0~M5 的目标、验收与边界，**保持原样作为里程碑 A 的历史存档**，不再修改。里程碑 A 的 CHANGELOG 记录见 `CHANGELOG.md`。

---

## 9. 完整 core 对齐（下一步目标，进行中）

> B/C/D 里程碑完成后，下一步的核心目标是**完整对齐 VSG 的 core 模块**（用户 4 个目标之一，其余：不上 MatrixTransform、深度对比 DG OpenGL 渲染流程、backend 优化重构评估）。

### 9.1 缺口清单与进度

| VSG 文件 | 职责 | 状态 |
|---------|------|:---:|
| Exception.h | 异常类型（{message,result}）| ✅ 已落地（改为 Status/StatusCategory/Result，见 01_core_mapping.md「Status/Result」）|
| Array3D.h | 三维数据数组 | ✅ 已落地（array3d.h，2026-09「完整 core」第三项，见 §9.4）|
| External.h | 外部对象加载容器（序列化外链）| ✅ 已落地（external.h/external.cpp，2026-09「完整 core」第四项，见 §9.5）|
| MemorySlots.h | 内存槽位管理 | ✅ 已落地（memory_slots.h/memory_slots.cpp，2026-09「完整 core」第五项，见 §9.6）|
| Objects.h | Object 集合容器 | ✅ 已落地（objects.h/objects.cpp，2026-09「完整 core」第六项收尾，见 §9.7）|
| Value.h | 单值封装（支撑 Object 元数据模板）| ✅ 已落地（value.h，header-only，见 §9.3）|
| Object 待补 | 序列化、自定义 new/delete、类外工具 | 🔶 部分（元数据模板已于 §9.3 补完）|

### 9.2 Status/Result 落地（第一项，已完成）

- **core 域**：`status.h`/`status.cpp`（`StatusCode` 18 码 + `StatusCategory` 继承点 + `Status` 值类型 + `status_category()` 单例）、`result.h`（`Result<T>`/`Result<void>`，`status_.is_ok()` 唯一状态源）。
- **io 域联动**：`ReaderWriter::read` 与 `pls::read` 返回 `Result<ref_ptr<Object>>`，废弃 `ReadError`；「不支持」用 `StatusCode::NotSupported` 表达。
- **示例/测试**：model_viewer/data_bridge_demo 改 Result 风格；新增 Status/Result 用例，全量 64 用例 / 617 断言全绿。

### 9.3 Value 数据家族 + Object 元数据模板（第二项，已完成）

- **core 域**：新建 `value.h`（header-only，`Value<T> : Data` 单值封装：`create`/`create_if`/`clone`/RTTI/`accept`/`read`/`write`/Data 纯虚接口全部实现；18 个别名：String/Bool/Byte/UByte/Short/UShort/Int/UInt/Int64/UInt64/Float/Double/Quat/Vec2/Vec3/Vec4/Mat4/Block64/Block128）；`object.h` 补类型化元数据 6 成员——`set_value<T>`/`get_value<T>`（以 `Value<T>` Data 承载，声明 object.h、定义 value.h，对齐 VSG Object.h/Value.h 同构，使用 TU 需含 value.h）、`set_value(key, const char*)` 重载（按 string 存入）、`object<T>`/`ref_object<T>`（dynamic_cast 转型，含 const 版，内联 object.h，不依赖 Value）。
- **关键差异**（详记 01_core_mapping.md「Value 数据家族」段）：`accept` 派发到 `Visitor::apply(Data&)` 兜底（不迁移 VSG 逐 Value 类型模板 apply，同 Array 决策）；`std::string` 不做特化（`value_size`/`data_size` 保留 `sizeof` 语义，与 StringArray 一致，VSG 按内容字节上报）；`data_release()` 返回 nullptr（内嵌单值不可移交）；不覆写 `compare()`（沿 Object::compare，VSG 同）；别名裁 pathValue/dboxValue 等（PLS 无对应类型 / 避免破坏 core 零依赖），`BoolValue` 为 PLS 扩展。
- **测试**：测试模块重构已落地（2026-09，见 §9.8）；Value 元数据首用例在 `tests/core/value_test.cpp`（覆盖往返/键缺/类型错返回 false/object 转型）；序列化 round-trip 待补（需 ObjectFactory + 格式注册的 helpers）。

### 9.4 Array3D 三维数据数组（第三项，已完成）

- **core 域**：新建 `array3d.h`（header-only，照 `array2d.h` 范式）：`Array3D<T> : Data`（`dimensions()=3`，width/height/depth 均为真值），行主序 `index(i,j,k) = k*w*h + j*w + i`（x 分量最快）。6 构造（默认/拷贝+CopyOp/带尺寸/外部指针/填充值/storage 子区间）+ `create`/`create_if` + `clone`/`class_name`/RTTI/`accept` + `read`/`write`（Data 元数据后读写三维度与存储元素）+ `compare`（元数据 + 三维尺寸 + 逐元素）+ `data_release` + Data 纯虚接口族全部实现；21 个别名（String→UBVec4，集合与 array2d.h 对齐）。PLS 暂无 3D 纹理消费者，按 VSG 完整 core 清单补齐接口先行。
- **关键差异**（同 array2d.h，详记 08_io_mapping.md「Data 体系」段）：`accept` 类内派发 `Visitor::apply(Data&)` 兜底；`class_name` 函数内 static 缓存；`clone` 无默认参数；`read`/`write` 简化（不搬 VSG 的 storage/offset 分支，读回按自有内存重建）；`block64`/`block128` 为纯字节 struct（无 `==`/`<`），对应别名变体的 `compare()` 逐元素比较无法实例化（与 Array/Array2D 相同，使用方须知，库测试不实例化）。
- **验证**：临时 TU 纯编译 `cl /c`（MSVC `/utf-8`）全路径模板实例化通过（各别名构造/3D 访问与索引/迭代/clone/拷贝构造/`operator=`/assign 外部内存与 storage 子区间/`data_release`/`compare`/`accept`/`read`/`write`）；不写正式测试（用户确认测试模块重构后统一补）。

### 9.5 External 外部对象加载容器（第四项，已完成，照 VSG 全迁）

- **语义澄清**：VSG 1.1.16 `core/External.h` 的职责此前在缺口清单被误写为「外部对象引用（跨 scene 共享）」；实际是**外部文件对象加载容器**——`External : Inherit<Object, External>`，持 `PathObjects entries`（`map<Path, ref_ptr<Object>>`）+ `ref_ptr<Options> options` + `add()`。用途：场景图序列化时把大体积/可复用对象（纹理/模型/shader）外链到独立文件，主场景流只写「object_id 区间 + filename」元数据表，对象本体经 ReaderWriter 插件写盘（`write`）/读回（`read`）；区间登记到 Input/Output 的 `object_id_map`，使主流对同一对象的引用点（写为同一 ID）读回后解析到同一实例。参考：挂在根节点 `set_object("external", external)` 使用。
- **core 域**：新建 `include/pls/core/external.h` + `src/core/external.cpp`。read/write **完整迁移** VSG External.cpp 的 ID 区间机制：匿名命名空间 `CollectIDs : ConstVisitor`（遍历对象子树给 `const Object*` 分配自增 ID + 记录 `[start_id, end_id)` 区间）——`write` 从 `output.object_id` 起给外链对象子树分配并推高游标、登记 `output.object_id_map`、写 `NumEntries` + 逐条 `StartID_EndID_Filename` 表、再 `pls::write` 外链写盘；`read` 读表 → 循环 `pls::read`（空文件名/失败条目置空对象）→ 重建区间并回填 `input.object_id_map`（空区间整段置 null）。
- **联动接线**：① `visitor.h`/`const_visitor.h` 补 `class External` 前向 + `apply(External&)`/`apply(const External&)` 默认空重载（Inherit 的 accept 派发需要，VSG Visitor.cpp 同款派发层次）；② `object_factory.cpp` 集中注册 `add<External>()`（可序列化读回；key 走 type_name 去前缀 "External"）；③ `src/CMakeLists.txt` 源列表加 `core/external.cpp`（显式列表，非 GLOB）。
- **关键差异**（PLS 适配，详 external.h 头注释）：不提供 `traverse(RecordTraversal&)`（PLS backend RecordTraversal 非 Visitor 体系，External 是序列化期元数据）；`class_name()` 返回完整名 `"pls::External"`（同 Group/Options，与注册 key 桥接靠 object_factory create 的剥前缀兜底）；read 端不迁 `vsg::read(Paths)` 多文件并行版（PLS 无此重载），循环单文件 `pls::read`（Result 语义，失败条目空对象）；options 在头内仅前向声明（`~External` 于 external.cpp 引完整 Options）；头引入 `io/path.h`（PathObjects 公共成员，core→io 域内引用先例同 array.h 含 io/input/output.h）。
- **验证**：`external.cpp` 与头自足 TU 各 `cl /c` 编译通过（read/write 模板展开 + read_object<Options>/write_value/多属性批量通道全部实例化）；`cmake --build --preset default --target pls` Debug 整库链接成功（PLS_API 导出符号无误）；不写正式测试（端到端场景序列化 round-trip 待有消费示例时补，届时需注册 Options/ReaderWriter 插件与 External 到同一 ObjectFactory）。

### 9.6 MemorySlots 内存槽位管理（第五项，已完成）

- **core 域**：新建 `memory_slots.h` + `memory_slots.cpp`（对齐 VSG `core/MemorySlots.h`）：**非 Object 独立工具类**（值类型，非模板），管理 CPU/GPU 连续内存块内的子分配——`reserve(size, alignment)` 对空闲槽做 first-fit 查找 + 对齐切分（`std::multimap<size→offset>` 按尺寸升序，`lower_bound` 起查），切分产生的对齐前空隙与槽尾回插为空闲槽；`release(offset, size)` 归还并经 `offset_sizes_`（offset→size 有序表）与相邻空闲槽双向合并；配套 `full`/`empty`/`maximum_available_space`/`total_available_size`/`total_reserved_size`/`total_memory_size`/`check`。无消费者（backend 内存由 Diligent 自管），按完整 core 补齐。
- **关键差异**（详 01_core_mapping「MemorySlots」段）：命名整改（枚举值 PascalCase `NoChecks`/`ReportActions`/`CheckActions`、方法 snake_case、成员 `_` 后缀）；`report(LogOutput&)` 裁剪（PLS LogOutput 已裁），`ReportActions` 值保留但不产生输出——实现**零 io 依赖**，可独立编译运行验证算法；`check()` 失败静默返回 false（无 warn/report 明细）。
- **验证**：`memory_slots.cpp` + 冒烟断言 TU 独立链接成 exe 运行通过（场景覆盖：对齐切分与前后空隙、双向/单向相邻槽合并、全部归还后恢复整块、空间不足失败、非法偏移归还 false、size 不符按记录归还、CheckActions 下自动 check）；`cmake --build --preset default --target pls` Debug 整库链接成功；不写正式测试（用户确认测试模块重构后统一补）。

### 9.7 Objects Object 集合容器（第六项，已完成，「完整 core」收尾）

- **core 域**：新建 `objects.h` + `objects.cpp`（对齐 VSG `core/Objects.h`）：`Objects : Inherit<Object, Objects>` 持 **无类型约束**的 `std::vector<ref_ptr<Object>> children`（比 Group 的 Node 列表通用，可承载任意 Object 派生对象）；`explicit Objects(size_t num_children = 0)` 预分配；`add_child` 便利追加；`traverse(Visitor/ConstVisitor)` 逐一 accept 子对象；`read`/`write` 按 `child_count`/`child` 逐条序列化 Object 引用（与 Group::read/write 同构）；`class_name` 返回 `"pls::Objects"`。PLS 暂无直接消费者，按完整 core 补齐。
- **关键差异**（详 01_core_mapping「Objects」段）：read/write 用显式循环替代 VSG 的 `readObjects`/`writeObjects` 容器模板（PLS io 阶段 6 已裁）；不提供 `traverse(RecordTraversal&)`（同 External）；`addChild`→`add_child`；children 公共数据成员（VSG 生态风格）。
- **联动接线**：`visitor.h`/`const_visitor.h` 补 `class Objects` 前向 + `apply(Objects&)`/`apply(const Objects&)`；`object_factory.cpp` 集中注册 `add<Objects>()`；`src/CMakeLists.txt` 加 `core/objects.cpp`。
- **验证**：`objects.cpp` 与头自足 TU 各 `cl /c` 编译通过（read_object<Object>/write_object 模板展开）；`cmake --build --preset default --target pls` Debug 整库链接成功；不写正式测试。

> **§9「完整 core」收尾**：缺口清单九项（§9.1 表）至此全部落地——Exception（改 Status/Result）、Value + Object 元数据模板、Array3D、External、MemorySlots、Objects 均 ✅；Object 待补项（序列化/自定义 new-delete/类外工具）中元数据已补，序列化 read/write 随 io 阶段 6 已在 Object 基类落默认空实现、Data/各节点按需覆写；剩余 ⬜ 子项为 Object 的自定义内存分配与类外工具（has_read_write/ObjectPath/clone(key, container) 模板），依赖 Allocator 定稿 / 无消费者，按需补。四大目标中的「完整 core」达成；其余三项（不上 MatrixTransform、深度对比 DG OpenGL 渲染流程、backend 优化重构评估）待后续里程碑。

### 9.8 测试工程重构（Catch2 v3 按域分目录，2026-09）

- **动机**：原 `test_main.cpp` 单文件大杂烩废弃，改为按被测模块分离——各模块测各模块、各文件测各文件（用户主导方向）；core 域继续深化对比，其余域暂缓。组织与 tag/命名规范详 `tests/README.md`。
- **组织**：`tests/<域>/` 目录 = 被测域（core/maths/nodes/state/io/ui/app；backend 依赖 DG 设备/窗口环境不设单测，走 examples/manual）；文件 = 被测头面 `<文件>_test.cpp`；起步每文件先一个代表性 TEST_CASE，深化时文件内按需增补。
- **tag/命名**：用例名 `"域/文件 行为"`（目录前缀可通配整组跑，如 `pls_tests "core/*"`）；tag 三层 `[域][文件面][方向]`（如 `[core][array3d][compare]`），CTest 分组按 `[域]`。
- **接入**：`tests/CMakeLists.txt` 单 binary `pls_tests`（Catch2WithMain 自带 main）+ GLOB CONFIGURE_DEPENDS 收集 `tests/<域>/*.cpp` + CTest 注册 `pls_all`（全量）/`pls_core`（`"[core]"`；后续按 `[io]`/`[nodes]` 增组）。运行：`ctest -R pls_core` / `pls_tests.exe "[core]"` / `pls_tests.exe "core/*"` / `--list-tests` 枚举。
- **core 首批（每文件一用例，全绿 76 断言）**：`value_test`（元数据往返/键缺/类型错/object 转型）、`array3d_test`（3D 访问/拷贝/比较）、`external_test`（容器基本行为）、`memory_slots_test`（槽位合并与不变量）、`objects_test`（集合容器）。
- **附带修复（真实 bug）**：`Object::set_value(key, const char*)` 原定义于 value.h 的 out-of-class inline——Object 类级 PLS_API 下使用方 dllimport、库内无调用点致 DLL 不 emit → 客户端首次调用 LNK2019；实现移入 `src/core/object.cpp`（include value.h 后随类导出），object.h/value.h 注释同步（模板 set_value/get_value 不受影响，客户端本地实例化）。
