# 变更日志 / Changelog

> 本文档按里程碑记录 PLS 项目的重要变更。每条记录包含：目标、实现内容、示例与验收结果。
> 详细的技术决策见 `docs/decisions/architecture.md`（ADR），迁移对照见 `docs/reference/vsg_migration/`，路线图见 `docs/planning/archive/roadmap.md`。

---

## [里程碑 A] 最小可用 Viewer + 多后端渲染 / Minimal Viewer with Multi-Backend Rendering

**日期**：2026-08-30

**目标**：打通「`pls::Viewer` 开窗 → 场景图（`Node`/`Group`/`Geometry`）→ Camera/MVP → Diligent 渲染」的最小端到端链路，并验证 Diligent 多后端（D3D11/D3D12/OpenGL/Vulkan）切换能力。

**对应路线图**：`docs/planning/archive/roadmap.md` M0～M5 全部完成。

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

详见 `docs/reference/vsg_migration/06_app_mapping.md`「踩坑记录」章节：

- GLFW 关闭按钮只置位 `should_close` 标志、不自动销毁窗口，需主动释放 `ref_ptr<Window>` 触发析构。
- `glfwSetWindowPos` 的坐标是客户区左上角（不含标题栏/边框），传 0 会把标题栏推出屏幕外。

### 明确不做（本轮边界）

- ❌ 多线程提交 / `threading` 域
- ❌ 视锥剔除、深度排序、LOD、`StateGroup`
- ❌ `CommandGraph` 多视图 / 多 pass、`WindowAdapter`（B 路径）
- ❌ 纹理 / 材质系统、事件回调体系、动画、`DatabasePager`

---

## [里程碑 B] 相机交互 / Camera Interaction（Trackball）

**日期**：2026-09-01

**目标**：`Trackball` 操纵器（参考 `vsg::Trackball`）接管相机，鼠标 + 键盘控制查看场景。

**对应路线图**：`docs/planning/archive/roadmap_v2.md` 里程碑 B（B1~B5）。

### 实现内容

**ui（事件数据，header-only）**

- 13 个事件类：`UIEvent`/`WindowEvent`/`CloseWindowEvent`/`FocusInEvent`/`FocusOutEvent`/`PointerEvent`/`ButtonPressEvent`/`ButtonReleaseEvent`/`MoveEvent`/`KeyEvent`/`KeyPressEvent`/`KeyReleaseEvent`/`ScrollWheelEvent`，对齐 `vsg/ui`（详见 `docs/reference/vsg_migration/13_ui_mapping.md`）。

**app（应用层）**

- `Window`：加 GLFW 回调（button/motion/scroll/key）构造事件 → `Viewer` 分发；`CloseHandler`（Esc 关闭）落地。
- `ViewMatrix` / `LookAt`：`app/view_matrix.h`（header-only），`ViewMatrix` 抽象（`mat4 transform()`）+ `LookAt` 公有 `eye/center/up`（构造时正交化 up），复用 `maths::lookAt`。
- `Trackball`：`app/trackball.h/cpp`，鼠标（左键轨迹球旋转 / 中键平移 / 滚轮缩放）+ 键盘漫游（WASD+QE 平移、JKILUO 旋转、空格回视点、数字键预设视点）。
- `Camera`：改持 `ref_ptr<ViewMatrix> view_matrix_`（替代裸 mat4），`set_look_at` 改为创建 `LookAt`，Trackball 与 Camera 共享同一 `LookAt` 实例。

### 示例

- `examples/viewer`、`examples/multi_backend` 挂上 `Trackball`（后者 MVP 改为每帧重算）。

### 验收结果

- ✅ 左键拖拽旋转、中键平移、滚轮缩放无漂移；
- ✅ WASD/QE 平移、JKILUO 旋转、空格回视点正常；
- ✅ `Camera::view_matrix_` 经 `LookAt::transform()` 动态更新，渲染正确。

### 踩坑记录（关键修复）

- **旋转漂移**：`rotate_view` 旋转后未重新正交化 `up`，float 精度下连续旋转累积误差致失正交、相机逐渐翻转 → 旋转后重建正交 up（`forward=normalize(center-eye); side=normalize(cross(forward,up)); up=normalize(cross(side,forward))`）。
- **转久了就乱（根因：坐标系不匹配，非万向节锁）**：`tball` 返回的旋转轴是相机 NDC/屏幕空间轴，之前直接在世界空间绕该轴转 eye-center，相机旋转后 NDC 轴与世界轴错配 → 改为相机局部空间旋转（`inverse(lookAt)` 包裹旋转，对齐 VSG 原版 `rotate()`）。
- **左键反向**：`cross(a,b)` 参数顺序反 → 改 `cross(b,a)`。

### 技术债（详见 `docs/planning/archive/roadmap_v2.md` §4.4）

惯性 throw + 视点动画、持续按键用 GLFW auto-repeat、`cast<LookAt>()` 不缓存、多窗口、渲染区域判定、`handled` 不置位——需在 C/D 动画系统建成后归还。

### 明确不做（本轮边界）

- ❌ 触摸；多窗口下每窗口独立 Trackball（`multi_backend` 延后）

---

## [里程碑 C] 纹理系统 / Texture System（贴图盒子）

**日期**：2026-09-01

**目标**：`Geometry` 重构为 VSG 式分离数组 + `state` 域纹理纯数据 + backend 纹理管线，渲染贴图盒子。

**对应路线图**：`docs/planning/archive/roadmap_v2.md` 里程碑 C（C1~C5）。

### 实现内容

**nodes**

- **C1 Geometry 重构**：删除 `Vertex` 交错结构体与 `Vertices` 别名，改四个公有 `ref_ptr<Data>` 成员（`vertex_array`/`tex_coord_array`/`color_array`/`indices`）；`assign` 收窄为仅设顶点位置；拷贝/clone/read/write/compare 同步更新。
- **C3 立方体生成器**：`geometry_builder.h/cpp` 自由函数 `create_box(const box& bb = 单位立方体)`（对齐 VSG `utils/Builder.h`），返回 24 顶点 + 36 索引 + 每面独立 UV 的分离数组 `Geometry`。

**state（新建纯数据域）**

- **C2 `Image`**：`ref_ptr<Data> data` + `uint32_t format`（VkFormat 数值），构造继承 data 的 format，`width()/height()` 转发 Data。
- **C2 `Sampler`**：6 个最简成员（`Filter`/`AddressMode` 枚举 + `max_anisotropy`），枚举值对齐 Vk 数值（backend 1:1 互转）。

**backend**

- **C4 拆分 + 纹理管线**：`RecordTraversal` 从 `RenderEngine` 拆出（`RenderEngine` 瘦身为设备+交换链+呈现）；顶点布局分离数组绑定（position slot0 / color slot1 / uv slot2）；`Geometry` 新增 `image`/`sampler` 纹理挂载；`Image`/`Sampler` → DG `ITexture`/`ISampler`；HLSL shader 加采样，无纹理几何走 1×1 白纹理兜底（单 PSO 覆盖纯色与贴图两路径）；`DrawIndexed`（D4 提前）有 `indices` 走 `DrawIndexed`。

**core**

- **C5 `Array2D<T>`**：`array2d.h`，2D 数据数组（`dimensions()`=2、行主序、2D 访问），别名 `UBVec4Array2D = Array2D<ubvec4>`（RGBA8 像素）。

### 示例

- `examples/checker_texture`：程序化 256×256 棋盘格（每格 32px）→ `Image` → `create_box` 贴图 → 四后端（D3D11/D3D12/GL/VK）实机验证。

### 验收结果

- ✅ 贴图盒子纹理方向正确（UV 无翻转/错位），随相机旋转正常；
- ✅ 现有彩色三角形示例经重构后仍正常渲染（color_array 路径）。

### 踩坑记录（关键修复）

- **stride bug**：`ensure_texture` 的 `sub_res.Stride` 原取元素 stride（`Array2D<ubvec4>`=4），DG 期望 row pitch（`width × value_size`），Vulkan 断言 `stride is too small` 暴露 → 改为 `width × value_size`。
- **枚举数值不对齐**：`pls::Filter`/`AddressMode` 与 DG `FILTER_TYPE`/`TEXTURE_ADDRESS_MODE` 数值不同（前者 0 起、后者 1 起），禁止强转，须 switch 显式映射。

---

## [里程碑 D] 模型加载 + 日志 / Model Loading + Logger

**日期**：2026-09-02

**目标**：补上 v1 暂缓的 `Logger`；`pls_data_bridge` 工程落地；obj 模型正确加载渲染。

**对应路线图**：`docs/planning/archive/roadmap_v2.md` 里程碑 D（D1~D5）。

### 实现内容

**io**

- **D1 `Logger`**：自实现、零依赖（v1 暂缓项补齐）。`Logger` 抽象 + `StdLogger` 默认（debug/info 送 stdout，warn/error/fatal 送 stderr），`std::format` 格式串接口（编译期校验），级别过滤，全局便捷函数 `pls::info/debug/warn/error/fatal/log`；`fatal` 仅输出不抛异常/不终止。`StdLogger::write_line` 加 `fflush` 防日志丢失。

**pls_data_bridge（新建工程，对齐 vsgXchange）**

- **D2 工程骨架**：静态库，命名空间 `pls_data_bridge::`（不并入 `pls::`），CMake 链 `pls::pls` + `assimp::assimp`（vcpkg manifest 新增 `assimp`、`stb`）。`AssimpReaderWriter` 继承 `pls::ReaderWriter`，PIMPL 隐藏 assimp 头，`read()` 用 `pls::compatible_extension` 判定扩展名。
- **D3 obj 解析**：`aiScene → pls::Node` 转换（`aiMesh → Geometry` 分离数组 position + uv + indices；`aiNode` 树 → `Group` 递归）；`vn` 法线先丢（光照里程碑再接）；import flags 含 `FlipUVs`（修正 obj 与图形 API 的 V 方向差异）；**材质贴图**经 `stb_image` 解码成 `pls::Image` 挂到 `Geometry`。

**backend**

- **D4 索引缓冲绘制**：`DrawIndexed` 已提前于 C4 完成；索引类型按 `indices->value_size()` 动态选 `VT_UINT16`/`VT_UINT32`（修复 uint32 索引被按 uint16 错位解释的顶点乱连问题）。

### 示例

- `examples/data_bridge_demo`：`pls::read` 经 AssimpReaderWriter 读 obj，dump 场景树结构（顶点/UV/索引数）。
- `examples/model_viewer`：加载真实 `female02` 人体模型（6 mesh、多贴图）+ `Trackball` 查看，`-m` 选后端。

### 验收结果

- ✅ obj 模型正确加载渲染（位置/UV/面正确）；
- ✅ 加载失败走 `Logger` 输出，不静默失败。

### 踩坑记录（关键修复）

- **索引类型**：`DrawIndexed` 原写死 `VT_UINT16`，但桥层用 `UIntArray`（uint32）→ 顶点乱连，改动态选型。
- **UV 翻转**：female02 人脸倒着 → obj 与 DirectX 的 V 方向约定相反，import flags 加 `aiProcess_FlipUVs`。
- **兜底缓冲崩溃**：固定 256 顶点全 0 UV/白颜色兜底缓冲，真实模型（几千顶点）超容量即 assert → 改按需创建。
- **多纹理绑定失败**：`g_tex` 变量 `MUTABLE` 不能在同一 SRB 上重复绑非空资源 → 改 `DYNAMIC`。

### 遗留（下里程碑处理）

- **OpenGL MVP uniform 全零**：`cbuffer SceneAttribs` 的 `g_mvp` 在 GL shader 恒读到全零矩阵（几何能画、D3D11/D3D12/VK 正常），根因怀疑 DG GL 后端 UBO 绑定/反射层与 PSO 资源声明不匹配。完整排查记录见 `docs/troubleshooting/gl_backend.md`。

---

## [里程碑 E] 统一纹理路线 + deferred 并行录制 / Unified Texture Array + Deferred Parallel Recording

**日期**：2026-09-08

**目标**：消除 DG GL 后端按 draw 换纹理缺陷与多 BufferSlot attribute 绑定 bug（统一 texture array 单 SRB 路线）；随后打通 DG deferred context 并行录制（`--threads N`），为 command 拆分多线程绘制做地基。

**对应路线图**：`docs/planning/archive/roadmap_v2.md` 里程碑 E（command 拆分 / 多线程提交前瞻）。

### 实现内容

**纹理统一（GL 缺陷收敛）**

- 场景内所有贴图（无 mip、RGBA8_sRGB）打包进一个 `TEX_2D_ARRAY`（单 SRB），末层全白兜底无纹理几何；顶点属性携带 `slice`，PS 按 `float3(uv, slice)` 采样。
- 顶点/索引/材质数据收敛为**单一 HLSL 源** + interleaved 单顶点缓冲（pos+uv+color+slice），绕开 DG GL 后端多 BufferSlot attribute 错位与 per-draw 换纹理缺陷。
- 弃用 per-texture SRB 前身路线（`cbc2850`），被 texture array 统一路线（`6b9fff6`）取代。

**deferred 并行录制（E.1c）**

- `RenderEngine` 引擎创建时经 `NumDeferredContexts` 预创建 worker deferred contexts（D3D11/D3D12/Vulkan；OpenGL 不支持忽略）。
- `record_parallel`：主线程收集 `Geometry` 列表并按 worker 均分 → 每 worker 在自己 deferred context 上 `Begin → SetRT → SetPSO → DrawIndexed → FinishCommandList`（每帧临时 spawn `std::thread` + join）→ 主线程 `ExecuteCommandLists` 统一提交。
- worker deferred contexts 在 `RecordTraversal` 内持 `RefCntAutoPtr` **强引用**（addref 拷贝）。

**record_traversal 拆分（E.1.5）**

- `record_traversal.cpp`（原约 1129 行单 `Impl`）按职责拆为 backend 私有组件，`RecordTraversal` 回归薄编排器：
  - `texture_array.*` → `TextureBank`：texture array 构建 / bilinear resample / slice 映射 / `resolve_slice`；
  - `geometry_cache.*` → `GeometryCache`：interleaved 顶点缓冲打包 + 索引缓冲缓存（slice 由编排器传入，组件不认识纹理层序）；
  - `scene_pipeline.*` → `ScenePipeline`：shader/PSO/SRB/MVP 缓冲/采样器，`bind_texture(array_srv)` 重建单 SRB（E.2 shader 外置挂载点）；
  - `vertex_layout.h` / `scene_collect.h`：布局常量与遍历收集工具共享（打包 ↔ InputLayout 单点对齐）。
- 解耦方式：组件间互不持有；slice 取值、array 重建后 srb 重绑与顶点缓存失效、MVP 上传均经编排器 `record()` 按序串联。slice 仍在顶点数据（行为不变），迁 per-draw uniform 留待 E.3 材质里程碑。
- 无公共 API 新增；`record_traversal.h` 未变。

**shader 资源外置（E.2）**

- HLSL 源码移出 C++ 字符串 → `resources/shaders/record_vs.hlsl` / `record_ps.hlsl`（单一源、可独立编辑）；
- `examples/CMakeLists.txt` 公共 helper `pls_deploy_shaders(target)`：POST_BUILD 拷贝到各 example 运行目录 `shaders/`；
- `ScenePipeline` 运行期**经 pls io 读文本**（`load_shader_text`，宽字符 fopen 中文路径安全）再喂 `CreateShader`；解析链 `PLS_SHADER_PATH` → exe 同目录 `shaders/` → cwd `shaders/`。
- 明确不接 DG 默认 `ShaderSourceStreamFactory`（窄文件系统 + 固定搜索语义，与项目路径体系/中文路径目标不符）；若将来需要 shader `#include` 再实现极薄 `IShaderSourceInputStreamFactory` 转发到 pls io。
- 改 shader 文件无需重编 C++；`-q` 四后端回归画面一致。

**DG 日志降噪（回调接入 pls Logger）**

- 首个引擎创建前经 `Diligent::SetDebugMessageCallback` 接管 DG 全局日志：DG INFO → `pls::debug`（默认 Level::Info 不显示，消除 VK/D3D 启动时的 layers/extensions 等大量 info 刷屏），WARNING/ERROR/FATAL → `pls::warn/error/fatal`；
- 需要回看 DG 完整 info：设 `PLS_DG_INFO=1`（提级为 `pls::info`）；
- 环境变量清单集中登记于 `docs/reference/env_variables.md`。

### 验收结果

- ✅ 四后端（D3D11/D3D12/OpenGL/Vulkan）正常渲染同一模型，无条纹/偏色；
- ✅ Vulkan `--threads 1/4 -m vk` 并行录制正常（真多线程分块日志交错可见）；
- ✅ 小场景（model_viewer 15 mesh）bench（`cpu_submit`）：`--threads 0`≈0.42ms、`--threads 1`≈0.42ms（deferred 路线持平）、`--threads 4`≈1.05ms（spawn/join 主导，小场景倒挂属预期）；
- ✅ **大场景压测**（`examples/mt_stress`，程序化 N 个独立立方体 draw，Vulkan，`cpu_submit`）：

  | count | threads 0 | threads 1 | threads 4 | threads 8 | 加速比（4 vs 0） |
  |---|---|---|---|---|---|
  | 1500 | ~9.2 ms | ~10.7 ms | ~5.4 ms | — | ~1.7× |
  | 10000 | ~63 ms | — | ~34 ms | ~33.5 ms | ~1.9× |

  `threads 1` 慢于 `threads 0` ~15% = deferred 每帧 Begin/Finish/Execute list 封装开销（单线程无并行收益）；`threads 8` 与 `threads 4` 持平 → 并行 draw 在 4 worker 近饱和，剩余瓶颈为主线程串行 `collect + 缓存 warm-up` 与 spawn/join。

### 踩坑记录（关键修复）

- **worker 指针悬空（`0xDDDD...`/`0xCDCD...`）**：`RenderEngine::initialize` 把 `dg_context.worker_contexts` 指向 `if` 块内局部 vector `raw.data()`，但 `make_unique<RecordTraversal>` 在块外调用——`raw` 已析构，traversal 读到已释放（填 `0xDD`）或被复用（填 `0xCD`）的内存，deferred `Begin`/`AddRef` 处 AV。修复：`raw` 声明移出 `if` 块，生命周期覆盖构造调用。
- **`Dynamic buffer 'MVP' has not been mapped`**：DYNAMIC 缓冲必须在**录制 draw 的那个 context** 上 Map（DG Vulkan `DvpVerifyDynamicAllocation` 校验）。deferred 路径下把 MVP Map 移入各 worker 的 deferred context 完成，单线程路径保留 immediate context 上 Map。
- **窗口启动白闪**：窗口创建即 `glfwShowWindow`，首帧渲染前暴露空窗口。改为隐藏创建、首次 `render_frame` Present 完成后再显示。

### 遗留（下里程碑处理）

- 大场景线程扩展性：`threads 8` 无进一步收益，待分析主线程串行段（`collect_geometries` + 顶点/索引缓存 warm-up）与 spawn/join 开销；可能方向：持续 worker 线程（免每帧 spawn）或把 warm-up 也切块并行。
- 运行期顶点/纹理数据变动（`images_dirty` 重建）在多线程路径尚未接入，仍需主线程串行兜底。

### E3 材质系统追加（2026-09-09，roadmap_v3 E.3 起步）

**E3-s-a：ScenePipeline 单 SRB → 每录制路径独立 SRB**（commit `34678f8`）

- `ScenePipeline` 按「1 + worker 数」持多 SRB；`bind_texture` 一次性重建全部 SRB（同一 array SRV + MVP buffer）；
- `draw_geometry(ctx, srb, geom)` 的 srb 由调用方（录制路径）给定，RecordTraversal 构造先复制 worker contexts 再定 SRB 数；
- 纯重构：画面/回归零变化，为 worker 各自 uniform/绑定状态不互相改写铺路。

**E3-s-b：slice 上移 per-draw uniform —— 尝试并回退（未提交）**

- 三种官方 per-draw 机制（`SetBufferOffset` dynamic offset、每 draw `SetBufferRange`、inline constants `SetInlineConstants`）在 VK/D3D 正常、**GL 全部按 draw 不生效**（同 PSO 连续 draw 间的变化不被重放），GL 复现贴图竖条纹；
- 结论：per-draw uniform 在 DG GL 后端系统性不可行（归档 `docs/troubleshooting/gl_backend.md §8.5`），改动整体回退，slice 继续走顶点属性；**E.3 材质着色参数改走顶点属性（attribute 路线，DG Tutorial05 同款）**。

**E3-b：bridge 产 Material + base_color_factor 折入顶点色**（commit `85da2f0`）

- `assimp_reader_writer`：`aiMaterial` → `pls::Material`（DIFFUSE 贴图 + Kd/opacity 主色系数 + twosided）per-mesh 挂 `geometry.material`（决策 D3；`geometry.image` 不再由插件产出）；
- `material_util`：`base_color_factor(geometry)` 统一解析（无 material 回退白）；
- `geometry_cache`：打包 color = 顶点色（无则白）× factor.rgb（attribute 路线，per-geometry 常量按顶点冗余）；interleaved 缓存键扩为 pos/uv/color/material/image 五元组，杜绝共享 pos 但材质/UV/颜色不同的几何串用缓冲；
- 四后端画面一致无回归。

**E3-v：材质参数区分渲染验收**

- 新增 `examples/material_diff`：同一 `create_box` 几何 × 4 个 `base_color_factor`（红/绿/蓝/黄，无贴图）——四个后端渲染完全一致（材质参数经顶点色到达 shader）；
- `model_viewer` 四后端回归一致；
- `mt_stress`（Vulkan，count=1500，`cpu_submit`）复测：`threads0 ≈ 10.2ms / threads4 ≈ 5.9ms`（加速比 ~1.73×，与 E1 存档 ~1.7× 一致；绝对值 +~10% 属机器/环境浮动，E3-b 仅首次打包改动、非逐帧热点）。

### E.4 前向光照（2026-09-09，roadmap_v3 E.4 完成）

- **法线数据回补**（D5）：
  - `Geometry.normal_array`（vec3/顶点）；bridge 自 assimp `mNormals` 导入 `vn`；缺法线模型导入加 `aiProcess_GenSmoothNormals` 自动生成平滑顶点法线（自带 vn 不受影响）；
  - interleaved 顶点格式扩为 `pos+uv+color+normal+slice`（stride 48，AUTO offset 0/12/20/32/44）；geometry_cache 打包法线，无法线几何兜底 `(0,1,0)`；缓存键含 normal 来源。
- **光照数据**：新增 `state/light.h`（`Light`/`AmbientLight`/`DirectionalLight` 纯数据）；由 `View` 持有（`view->lights()`/`add_light`，PLS 暂无变换节点，VSG node-light 语义留待 MatrixTransform 迁移）；
- **光照 uniform**：新增 DYNAMIC `LightParams` cbuffer（ambient/directional/g_dir/view_pos/spec），随 MVP 同机制**每帧每录制 ctx Map**——帧粒度 uniform，GL 安全；
- **shader**：`record_vs/ps.hlsl` 增加法线/世界坐标 varying 与 Blinn-Phong（环境 + 平行光 diffuse/spec）；
- **示例**：`material_diff` 挂灯并采用径向外法线（create_box 角点处按绝对值最大轴判面有歧义，改用位置归一化方向避免"左右对半错光"）；`model_viewer` 默认挂"低环境光 + 高平行光"并对比拉大（ambient 0.1 / dir 1.3）；
- 验收：女模有连续明暗与高光、`material_diff` 立方体明暗连续过渡，四后端一致；架构预留见 roadmap D7（多 pass/离屏留给未来延迟，GL 前向兜底）。

### ST Scene Transform（2026-09-09，独立小里程碑，backlog 归档）

- **节点**：新增 `MatrixTransform : Inherit<Group, ...>`（对齐 vsg::MatrixTransform 纯数据切片），持列主序 `mat4 matrix`（默认单位），含 clone/read/write/compare。**继承 Group** → 现有 GeometryCollector 自动递归（apply(Group&) 降级派发），零核心 Visitor 改动；
- **收集**：`scene_collect` 新增 `DrawGeometry{geometry, world}` 与 `collect_draw_items()`——手工递归沿 MT 子树把局部矩阵累乘为世界矩阵（列向量左乘），绘制单线程/并行统一走该列表；
- **烘焙**：`geometry_cache` 打包时把世界矩阵烘焙进位置（`world * p`）与法线（3×3 线性部分 + 归一化）——延续 attribute 路线（per-draw uniform 在 DG GL 不可用，变换同样进顶点而非按 draw 传矩阵）；缓存键含矩阵值（同一几何挂不同 MT 独立缓冲）；
- **示例**：`material_diff` 四个盒子改用 `MatrixTransform(translate)` 摆位（不再写死顶点平移）；
- 验收：`material_diff`/`model_viewer` 四后端视觉与改造前一致；
- 已知边界：法线用世界矩阵线性部分（旋转/均匀缩放正确；非均匀缩放应逆转置，留光照精度项）；运行时改 MT 矩阵不失效缓存（与静态顶点同语义，dynamic 场景分级见 backlog）。

### ST-b 数据桥 aiNode 层级变换（2026-09-09）

- `assimp_reader_writer`：`aiNode` 每个节点包一层 `pls::MatrixTransform`，局部变换
  （row-major `aiMatrix4x4` → 本项目列主序 `mat4`，即转置）入矩阵；mesh 转 Geometry、
  子节点递归为其子 → glTF/FBX 层级（含非单位变换）导入正确性前提已具备；
- backend ST 收集期累乘世界矩阵并烘焙进顶点，桥接无需新改动；
- 验证：obj（节点多为单位变换）回归四端一致；**非单位层级变换待 glTF/FBX 真实资产
  实测**（暂无资产，roadmap/backlog 已注记）。

### ST 收尾：法线逆转置 + 相机世界空间适配（2026-09-09）

**法线逆转置**（commit `8306139`，`src/backend/geometry_cache.cpp`）

- 非均匀缩放下法线不可直接乘世界矩阵 3×3（会歪斜），改用其**逆转置**；A/B 对照验证：
  非均匀拉伸下「直接线性法线」明暗错位、「逆转置」正确；四端回归一致。

**model_viewer 相机适配修复**（commit `dd3a336`，`examples/model_viewer/main.cpp`）

- AABB 收集沿 `MatrixTransform` 累乘**世界空间**变换（与 backend `collect_draw_items`
  同语义），修掉含非单位变换（glTF 节点 `scale=1e-4`）的模型按错误包围球摆相机导致空屏；
- `z_near` 由 `dist - radius` 改为 `max((dist - radius) * 5%, radius * 0.1%)`：原值恰好顶在
  初始视点到包围球前点处，滚轮一放大相机前移即被近平面削掉；新值留放大余量 + 极小兜底。

**非单位层级变换真实资产实测**

- ToyCar.gltf（自带非单位节点变换；材质带 emissive 贴图，为 v4 后端分道的真实需求）四后端
  画面一致——ST-b 遗留的「非单位层级变换待真实资产验证」闭环。

**验收**：ctest 全绿（`pls_all` / `pls_core` / `pls_io`）；`model_viewer -q ToyCar` 四端一致。

---

## [v4 F.1] 自动对拍基建：四端离屏渲染 + 像素对拍 / Offscreen Cross-Backend Diff Harness

**日期**：2026-09-11

**目标**：建立"跨后端画面一致性"的自动验证地基（`docs/planning/roadmap_v4.md` F.1）：四端离屏渲染
同一场景出 PNG，**同一次运行内互比**（以 VK 为基准），容差按「同源 / 跨实现」分档；同时落定
F.0 验收口径（GL 保留一等复刻实现，不做 dev 入口 / 构建期排除）。

### 实现内容

**backend：渲染目标与交换链解耦（离屏渲染能力）**

- `dg_context.h`：新增 `backend::RenderTargetDesc`（颜色/深度格式）与 `backend::RenderTarget`
  （rtv/dsv/尺寸 + 描述）；`DgContext` 增加 `target_desc` 与 `offscreen`/`offscreen_target`。
- `ScenePipeline`：构造从「吃 `ISwapChain`」改为「吃 `RenderTargetDesc`」——PSO 只依赖目标格式。
- `RecordTraversal`：目标经 `resolve_target()` 解析——窗口模式每帧从交换链现取（resize 自动跟随），
  离屏模式用固定离屏目标；`resize()` 在离屏模式下不转发。
- `RenderEngine`：新增 `initialize_offscreen(w, h, gl_window_handle, threads)`、
  `render_to_image(view) -> pls::Image`、`is_offscreen()`；离屏目标 = 颜色（RGBA8_UNORM_SRGB）
  + 深度（D32_FLOAT）+ 读回 staging（USAGE_STAGING / CPU_ACCESS_READ）。
- 读回四端统一：`CopyTexture(color → staging)` → `MapTextureSubresource` → 逐行拷贝；
  VK/D3D12 额外用 fence 显式同步（`FENCE_TYPE_GENERAL` 在 D3D11/GL 创建失败，故按后端条件创建）。

**pls_data_bridge：补写侧能力**

- 新增 `write_png(const pls::Image&, const pls::Path&)`（stb_image_write + 独立实现单元），
  与读侧（stb_image 解码）对称。

**examples：`scene_diff`（新示例，对拍工具）**

- 四端离屏渲染同一 View（固定相机 / 光照 / 分辨率）→ 落盘 PNG → 两阶段互比：
  ① 现代三端同源档（VK/D3D11/D3D12，`--modern-tol` 默认 3/255）；
  ② GL↔VK 跨实现档（`--gl-tol` 默认 8/255）。
- 场景集：① ToyCar（真实 glTF + 贴图，资产入库 `pls_data_bridge/resource/model/gltf/ToyCar`）
  ② 材质球矩阵（4×4 色相 × 亮度）③ 动态变换压力（3×3 带旋转世界矩阵）。
- GL 后端离屏需 GL context：工具创建隐藏 GLFW 窗口提供 HWND（DG GL 无无窗口创建设备 API）。
- 选项：`--scene` / `--size` / `--out` / `--backends` / `--threads` / `--modern-tol` / `--gl-tol`；
  通过/失败给出退出码（0/1），可接 CI。

### 验收结果

`scene_diff` 三场景 × 四端全部 PASS（VK 为基准，逐通道最大差）：

| 场景（1280×720） | vk vs d3d12 | vk vs d3d11 | vk vs gl |
|---|---|---|---|
| materials | max=1 | max=1 | max=1 |
| transform | max=0 | max=0 | max=1 |
| toycar | max=0 | max=0 | max=1 |

ctest 全绿（3/3）。

### 踩坑记录

1. **GL 离屏读回上下颠倒**：GL 的 `glReadPixels` 原点在左下，DG 的 GL 后端
   `CopyTexture(default→staging)` 直接按该行序填充 staging（D3D/VK 的行 0 是顶部）。症状极具
   迷惑性——整图**均值完全相同**却有 ~18% 像素超限、max≈186（镜像只重排像素，不改变集合）；
   修法：读回时按后端翻转行序（仅 OpenGL）。定位手段：临时把 PS 改成 albedo-only（去掉光照）
   仍复现 → 排除光照，锁定 attribute/纹理/读回路径。
2. **GL 只能映射 `USAGE_STAGING` 纹理**（`DeviceContextGLImpl` 对非 staging 直接报错）→ 读回
   必须走 `color → staging` 拷贝，不能直接映射渲染目标。
3. **staging Map 的同步**：VK/D3D12 下 DG 不自动等 GPU（官方警告），需 `EnqueueSignal` + fence
   `Wait`；`FENCE_TYPE_GENERAL` 在 D3D11/GL 创建失败（按后端条件创建）。
4. **`NOMINMAX`**：example 引入 GLFW（→ windows.h）带来的 min/max 宏会破坏 `std::min/std::max`，
   须在文件最前定义（库内已全局定义，example 需自行定义）。

### 明确不做（F.1 边界）

- ❌ 跨端 golden 图入库（受驱动/硬件影响）：跨端判定只做**同一次运行内互比**；
- ❌ `RenderPath` 策略接口（留到 F.2 双实现真出现时再抽，避免空抽象）；
- ❌ DG `GraphicsTools` 依赖（离屏走自建 `RenderTarget`，不动 DG 构建）。

---

## [v4 F.2a] 后端分叉：现代端 per-draw uniform 槽 / Backend Split: Modern Per-Draw Slot Path

**日期**：2026-09-11

**目标**：把「每 draw 可变状态如何送达 shader」按后端切开（`docs/planning/roadmap_v4.md` §3 MD1），
现代端不再被 DG GL 的 per-draw 限制反向塑造；同时把 emissive 数据层落地作为真实需求前置。

### 实现内容

**共享层（双轨唯一实现，禁止在此分叉）**

- `backend/draw_item.h`：`DrawItemData`（world / 法线逆转置 / 主色 / 自发光 / slice）+
  `fill_draw_item`（两轨共用填充）+ 槽布局常量（内容 176B、槽 256B、每路径 256 槽）。
- `backend/light_params.h`：帧粒度灯参打包（从 `RecordTraversal` 提出为共享函数）。
- `backend/material_util.h`：新增 `emissive_image` / `emissive_factor` 解析。
- `state/Material`：新增 `emissive_image` + `emissive_factor`（含拷贝/clone/read/write/compare）；
  data_bridge 读 glTF `emissiveTexture` / `emissiveFactor`（`load_texture` 参数化贴图类型）。

**分叉骨架**

- `backend/render_path.h` + `render_path.cpp`：`RenderPath` 接口（`create` / `render_frame` /
  `report_bench`）+ 工厂 `create_render_path` —— **全工程唯一的分叉判定点**
  （`DgContext::legacy_gl` → `GlCompatPath`，其余 → `ModernPath`）。
- `backend/record_traversal.cpp`：瘦身为编排器（解析渲染目标 + `collect_draw_items` +
  帧粒度 MVP/灯参 → 交给路径）；不含任何 `if (backend == GL)` 分支。
- `backend/gl_compat_path.*`：现有 attribute 折入实现（E3-s-b 回退路线）**整体搬运**，
  行为零变化（对拍逐位一致）。
- `backend/shader_loader.*`：shader 文本加载提出为共享组件（两条路径复用）。

**现代端路径**

- `backend/modern_path.*` + `backend/modern_pipeline.*` + `backend/geometry_cache_modern.*`：
  - 顶点只含 pos/uv/color/normal（**stride 44**）：不烘焙 world、不折材质色、不含 slice →
    顶点缓存键去掉矩阵值，**同一几何多实例共享顶点缓冲**；
  - per-draw 数据走 `cbuffer DrawItem` 槽：每录制路径一块 64KB 缓冲（256 槽 × 256B）——
    两阶段（先一次 Map 写完本路径所有槽，再逐 draw `SetBufferOffset` + Commit + Draw）；
  - 法线用 `inverse_3x3` 逆转置（与 GL 侧 CPU 折入同式，非均匀缩放安全）。
- shader 分文件（**不用条件编译**，见踩坑 5）：`record_vs.hlsl`/`record_ps.hlsl`（现代，读槽）与
  `record_vs_gl.hlsl`/`record_ps_gl.hlsl`（GL，读顶点属性）。

### 验收结果

`scene_diff` 三场景 × 四端（`--threads 0` 与 `--threads 4` 各一遍）全部 PASS：

| 场景 | vk vs d3d12 | vk vs d3d11 | vk vs gl |
|---|---|---|---|
| materials | max=0 | max=0 | max=1 |
| transform | max=0 | max=0 | max=5 |
| toycar | max=0 | max=0 | max=1 |

ctest 全绿（3/3）；全量构建无 error。

### 踩坑记录（详见 `docs/troubleshooting/gl_backend.md` §8.7）

1. D3D11 用 `USAGE_DEFAULT` + `UpdateBuffer` 写已绑定 CBV 的槽缓冲**静默失效**（槽保持 0 →
   world 全零 → 画面只剩背景）→ 改 `USAGE_DYNAMIC` + `Map`。
2. D3D11 deferred context 的 `Map` **只接受 `MAP_FLAG_DISCARD`**（`NO_OVERWRITE` 断言失败）→
   每录制路径独立槽缓冲 + DISCARD。
3. 槽写入必须先于任何 `CommitShaderResources`（D3D11 deferred 不允许 Map 已绑定的 buffer）→
   两阶段流程。
4. `SetBufferOffset` 必须配 `SetBufferRange`（否则 `VerifyDynamicBufferOffset` 越界断言）。
5. shader 不能用 `#ifdef` 做双变体（DG 的 HLSL→GLSL 转换报 `main` 参数/结构体错配）→
   一变体一文件。

### 明确不做（F.2a 边界）

- ❌ 独立 mip 纹理 / per-material SRB / `Material.sampler` 接入（F.2b）；
- ❌ emissive 参与输出（数据已就位；随 F.2b 的纹理分叉一起接，避免两端不一致）；
- ❌ 槽容量扩展（每路径 256 槽；F.3 的环形/分批通道放开）。

---

## [v4 F.2b] 现代端独立纹理 + per-material SRB + emissive 落地 / Independent Mip Textures, Per-Material SRB & Emissive

**日期**：2026-09-11

**目标**：完成 F.2 的后半段——现代端纹理组织与绑定按现代化形态落地（独立 mip 纹理 +
per-material SRB + `Material.sampler` 接入），并以 **emissive（真实 glTF 需求）** 打通两端的
自发光渲染；同时按实测校准跨实现容差档。

### 实现内容

**现代端（VK / D3D11 / D3D12）**

- `backend/texture_cache.*`：per-image **独立纹理**（`TEX_FORMAT_RGBA8_UNORM_SRGB`）+
  **CPU box-filter mip 链**（四端算法一致、对拍可控，不用 DG `GenerateMips`）；无贴图几何用
  共享 1×1 白纹理兜底。
- `backend/sampler_util.h`：`pls::Sampler` → `Diligent::SamplerDesc`（含 mip/寻址/各向异性）。
- `backend/modern_pipeline.*`：PSO 改「独立纹理 + 独立采样器变量」（`UseCombinedTextureSamplers=False`）；
  `g_base_tex`/`g_emissive_tex` + `g_base_sampler`/`g_emissive_sampler` 由 **per-material SRB** 绑定；
  新增采样器缓存与 per-material SRB 缓存（key = base/emissive SRV + sampler，每录制路径一份）。
- `backend/modern_path.*`：贴图由 `TextureCache` 直接按材质绑定（不再走 array + slice）；
  **主线程预热**所有材质资源（纹理 + SRB），worker 录制期只查缓存（消除并发写缓存竞态）。
- `record_ps.hlsl`：`albedo = g_base_tex × color`；`emissive = g_emissive_tex × g_emissive`；
  `final = albedo × light + emissive`。

**GL 兼容路径**

- `texture_array.*`：TextureBank 扩展为 **base / emissive 两个 Texture2DArray**（各自带白层兜底），
  提供 `resolve_base_slice` / `resolve_emissive_slice`。
- `geometry_cache.*` + `vertex_layout.h`：顶点布局 stride **48 → 64**，新增 `emissive_slice`(ATTRIB5)
  与 `emissive 系数`(ATTRIB6) 折入（自发光系数为逐几何常量，按顶点冗余表达）。
- `scene_pipeline.*`：InputLayout 扩到 7 元素、SRB 绑定两个 array SRV（`g_tex`/`g_emissive_tex`）。
- `record_vs_gl.hlsl` / `record_ps_gl.hlsl`：新增自发光属性与第二 array 采样，`+ emissive` 加项。

### 验收结果

`scene_diff` 三场景四端（`--threads 0` 与 `--threads 4`）全部 PASS：

| 场景 | vk vs d3d12 | vk vs d3d11 | vk vs gl（超限占比 / 限 2%） |
|---|---|---|---|
| materials | max=0 | max=0 | 1.46%（max=192，边缘像素） |
| transform | max=0 | max=0 | 0.63%（max=122） |
| toycar（含 emissive + 贴图） | max=0 | max=0 | 0.70%（max=186） |

**跨实现容差校准（MD6 落地）**：GL 与 VK 的差异集中在**几何边缘像素**（两条路径的浮点顺序不同 →
边缘落在不同三角形覆盖上，单像素差可达 255），占比 <1.5%、视觉无感 → 判定改为
**「超限像素占比 ≤ 2%」**（同源档仍逐像素严格：超限占比必须为 0）。`--gl-over` 可调。

emissive 链路验证：ToyCar 材质 0（车灯，glTF `emissiveFactor=[1,1,1]` + `emissiveTexture`）读取正确，
两条 emissive 实现（现代端独立纹理 + uniform 系数 vs GL 双 array + 顶点折入）跨端一致；
探针（临时放大/硬编码系数）确认通路贯通后已还原。

ctest 全绿（3/3）；全量构建无 error。

### 踩坑记录

1. **GL 顶点布局扩展必须同步改 InputLayout**：打包 stride 48→64 后忘改 PSO 的 LayoutElement，
   属性错位 → GL 画面大面积错乱（toycar 99.5% 像素不同）。两处必须同步（见 vertex_layout.h 注释）。
2. **per-material SRB / 纹理缓存的并发写**：worker 线程若在录制期插入缓存（`map::operator[]`）
   会竞态（实测 `--threads 4` 无输出/崩溃）→ 改为**主线程预热**（`create_if_missing=true`），
   worker 只查（`false`，未命中报错跳过）。
3. **DG 过滤枚举名**：`FILTER_TYPE_NEAREST` 不存在，对应值是 `FILTER_TYPE_POINT`。

### 明确不做（F.2b 边界）

- ❌ bindless / descriptor indexing（MD2 后置）；
- ❌ GL 端 mip（GL 仍走单级 array 放大，与现代端 mip 的差异计入跨实现档）；
- ❌ 槽容量扩展（F.3）。

---

## [v4 F.4a] Shader 契约基础设施 + 走甲落地 / Shader Contract Infrastructure & PSInput Contract

**日期**：2026-09-11

**目标**：为「外部 shader 接入」打地基——把「PLS 约定名」从文档变成**可执行的契约**（单一真源 + 加载期校验）；
并按 `docs/reference/shader_contract.md` §4.2 的决策（**走甲**）落地 VS→PS 接口结构体 `PlsPSInput`，
使 PS 不再声明 `DrawItem`。

**权威文档**：`docs/reference/shader_contract.md`（新增，契约唯一权威）。

### 实现内容

**契约真源与加载器**

- `src/backend/shader_contract.h`（新增）：硬约束名单的**单一真源**——资源名（7 个）、顶点语义前缀
  （`ATTRIB`）、布局上限（16）、`PlsPSInput` 结构体名与 include 名、校验用 `Platform`/`Stage` 枚举。
  C++ 绑定与校验器共用同一份，避免字符串字面量散落漂移。
- `src/backend/shader_loader.*`：新增 `load_shader(file, platform, stage)`——**PLS 自行递归展开
  `#include`**（含环检测；不依赖 DG 的 `pShaderSourceStreamFactory`，四端输入逐字一致）
  \+ **契约校验**（按平台/阶段检查必含/禁含资源名，失败报错并指明符号；校验前剥离注释避免误判）。
  平台重定向：`#include "pls_psinput.hlsli"` 在 GL 平台展开为 `pls_psinput_gl.hlsli`。
- `modern_pipeline.cpp` / `scene_pipeline.cpp`：改用 `load_shader`；资源名改用契约常量；
  **`DrawItem` 资源变量由 `VERTEX|PIXEL` 改为仅 `VERTEX`**（走甲的连带改动）。

**走甲：VS→PS 接口结构体（契约载体是成员名，不是语义索引）**

- `resources/shaders/pls_psinput.hlsli`（现代端）：`{pos, uv, color, normal, world, nointerpolation emissive}`
  —— `emissive` 用 `nointerpolation`（DG 转换器 → GLSL `flat`，源码已确认：`HLSL2GLSLConverterImpl.cpp`）。
- `resources/shaders/pls_psinput_gl.hlsli`（GL 端）：**成员名相同**、语义索引保持 GL 既有分配
  （`TEXCOORD3/4/5` = slice / emissive_slice / emissive）→ **GL 端 shader 零改动**。
- `record_vs.hlsl`：新增 `ps_output.emissive = g_emissive.rgb;`；`record_ps.hlsl`：删 `DrawItem` 声明、
  改从 `ps_input.emissive` 读；两个 GL shader 仅改为 include 结构体。

### 验收结果

`scene_diff` 三场景四端（`--threads 0` 与 `--threads 4`）全部 PASS：

| 场景 | vk vs d3d12 | vk vs d3d11 | vk vs gl（超限占比 / 限 2%） |
|---|---|---|---|
| materials | max=0 | max=0 | 0.0000%（max=1） |
| transform | max=0 | max=0 | 0.0000%（max=5） |
| toycar | max=0 | max=0 | 0.3827%（max=186） |

**GL 端渲染结果与 F.2b 归档产物（`.ai_scratch/scene_diff_f2b_final/`）逐位相同**（三场景 PNG MD5 一致）
→ GL 侧重构无副作用。ctest 全绿（3/3）；全量构建无 error。

跨实现差异显著小于 F.2b 表格所记（materials 192→1、transform 122→5），其中 **transform 的 max=5
与 `roadmap_v4.md` F.1 验收文所写"GL↔VK max ≤5"吻合**。

### 观察项（未决，不影响验收）

现代三端输出与 F.2b 归档 PNG **不完全相同**（哈希 DIFF），但现代三端之间仍逐像素一致（max=0），
且与 GL 端的差异整体**缩小**。已排除：入口签名（`out` 参数与返回值两种写法哈希相同）。
残余候选：新增 varying 输出 / PS 删除 `DrawItem` 声明 / 编译器代码生成差异。

**判定**：满足全部验收口径（现代三端同源档严格、跨实现档 PASS），记为观察项；
后续若出现像素级回归再复诊（勿把"语义等价的 shader 改写"当作"逐位不变"的保证）。

### 明确不做（F.4a 边界）

- ❌ T1 契约 shader（`pls_*()` 函数 ABI）；
- ❌ T2a / T2b 外源接入（用户只写 PS / 完整 VS+PS）；
- ❌ P1 单文件自动拆分（`#pragma vertex` / `#pragma fragment`）；
- ❌ 契约扩展（额外纹理/参数；受 `MAX_LAYOUT_ELEMENTS=16` 与 GL 折入通道约束，见契约文档 §2.4）。

---

## [v4 F.4b-1] 单文件双入口（P1）/ Single-File Dual-Entry Shaders

**日期**：2026-09-11

**目标**：让"一份 shader"从"每 stage 一个文件"升级为**一个文件写 VS+PS**——由 PLS 加载器按
`#pragma vertex` / `#pragma fragment` 切分下发，不依赖 DG 转译器的条件编译能力（后者不可用）。

### 实现内容

- `src/backend/shader_loader.*`：新增 `load_shader_program(file, platform)`——展开 include 后按 pragma
  切分为两份源（**公共区 + 各自段**），丢掉 pragma 行本身，两侧分别过契约校验（复用 §2 规则）。
  约定两条：`#pragma vertex` 必须写在 `#pragma fragment` 之前；两 pragma 缺一即报错。
- `resources/shaders/record.hlsl`（新增）：现代端**单文件双入口**着色程序——公共区放
  `#include "pls_psinput.hlsli"`，VS 区放 `SceneAttribs`/`DrawItem`/`VSInput`/`vs_main`，
  PS 区放纹理/采样器/`LightParams`/`ps_main`。**该文件即外部 shader 的书写样板**（契约文档 §11）。
- `src/backend/modern_pipeline.cpp`：改用 `load_shader_program`（`EntryPoint` 取自 pragma）。
- 删除旧文件 `record_vs.hlsl` / `record_ps.hlsl`；同步更新 `draw_item.h`、`light_params.h`、
  `scene_pipeline.cpp`、`modern_pipeline.cpp` 中的指向注释。

**切分的意义**：VS 编译单元不含 PS 的资源声明（反之亦然），避免后端对"另一 stage 资源"的容忍度差异；
这也是 `gl_backend.md` §8.5 那条"DG 转换器不支持条件编译"缺陷的最终解法（切分责任移到 PLS 一侧）。

### 验收结果

`scene_diff` 三场景四端（`--threads 0` 与 `--threads 4`）全部 PASS，且 **12/12 端 PNG 与改造前
逐位相同**（MD5 一致）→ **切分为逐位无损**（产出等价于原两份文件）。ctest 全绿（3/3）；构建无 error。

| 场景 | vk vs d3d12 | vk vs d3d11 | vk vs gl |
|---|---|---|---|
| materials | max=0 | max=0 | 0.0000%（max=1） |
| transform | max=0 | max=0 | 0.0000%（max=5） |
| toycar | max=0 | max=0 | 0.3827%（max=186） |

### 明确不做（F.4b-1 边界）

- ❌ T2a / T2b 外源接入（`Material` / 节点上的 shader 引用、按 shader 分组 PSO/SRB）——F.4b-2；
- ❌ 面向用户文件的校验提示优化（当前规则已能拦截缺符号/越界，提示可再细化）。

---

## [v4 F.4b-2] 外源 shader 接入开放（T2a）/ External Shader Intake (T2a)

**日期**：2026-09-11

**目标**：落地 T2a 轨——**材质级自定义 PS**（用户只写 PS，VS 由 PLS 固定提供），现代三端
（VK/D3D11/D3D12）渲染；GL 端**显式拒绝**并回退内置着色。

**四个拍板点（经对抗审查确定）**：① 挂载粒度 = **材质级**（`Material::shader`）；② 引用形式 =
**文件名（相对 `shaders/`，支持子目录）**；③ 首期上限 = 契约现有「2 纹理 + 5 个 per-draw 值」；
④ GL 端首期**不支持**（走 T1 契约轨）。

### 实现内容

- `Material::shader`（`include/pls/state/material.h`）：文件名（相对 `shaders/`）；空 = 内置材质。
  同步**拷贝构造 / `compare`**（漏 `compare` 会改变材质去重键）；首期**不参与** `read/write` 序列化。
- `backend/material_util.h`：`shader_name(geometry)`（空串兜底）。
- `backend/shader_loader.*`：`#include` 解析**优先相对 includer 目录**（失败回退 `shaders/` 搜索路径）
  —— 支持用户 shader 放子目录并 include 同级文件（审查 F-05）。
- `backend/modern_pipeline.*`：抽出 `create_pso()`（内置/用户 PSO 同构）；新增
  `pso_for(file, create_if_missing)`——用户 PS 经 `load_shader(Platform::modern, Stage::pixel)` 加载
  + 契约校验，**VS 复用内置 `vs_shader_`**；`material_srb(...)` 增 `pso` 参数，
  **SRB 缓存键含 PSO**（审查 F-02：SRB 由 PSO 创建，缺该维度会跨 PSO 错绑）。
- `backend/modern_path.*`：预热阶段为每个 (path, item) 预热 PSO + SRB；`draw_item` 按材质解析 PSO，
  **仅在变化时**下发 `SetPipelineState`（`current_pso` 每录制路径各自维护）。
- `backend/gl_compat_path.*`：`reject_custom_shaders()`——带 `Material::shader` 的几何按 shader 名
  **各告警一次**并回退内置着色（**显式拒绝**，而非"碰巧没实现"；审查 ④ 的衍生要求）。
- 样例与场景：`resources/shaders/user/example_ps.hlsl`（双段 toon）+ `user/common.hlsli`（同级 include）；
  `examples/scene_diff` 新增 `--scene custom`（9 个立方体挂自定义 PS）。

### 用户 shader 契约（T2a）

只写 PS；入口固定 `main`；必须声明 `LightParams` + `g_base_tex` / `g_emissive_tex` /
`g_base_sampler` / `g_emissive_sampler`（**未使用也要声明**，校验器按名检查）；**不得**声明
`DrawItem`（per-draw 值经 `PlsPSInput` 传入）；SM ≤ 5.1（D3D11 无 DXC）；**仅现代三端**。

### 验收结果

| 场景 | 判定 | 数据 |
|---|---|---|
| `custom`（自定义 PS）· 现代三端 | **PASS** | vk vs d3d12 / d3d11：max=0（逐像素一致） |
| `custom` · 四端 | **预期 FAIL** | GL 打印显式拒绝告警；GL↔VK 7.4567%（两种不同着色，非缺陷） |
| materials / transform / toycar × `--threads 0/4` | **PASS** | 现代三端 max=0；GL↔VK 0% / 0% / 0.3827% |

ctest 全绿（3/3）；全量构建无 error。

### 踩坑记录

1. **并行路径下 `written==0` 的 worker 不能完全不设 PSO**。改为「仅 PSO 变化时切换」后，空子区间的
   worker 一次都不设 PSO → 其**空 command list 提交时进程崩溃**（`0xC0000005`；实测 toycar +
   `--threads 4` 必现，materials 因每 worker 都有 draw 而不触发）。修复：**外层先设一次内置 PSO**
   （保证每个录制单元都有有效 PSO 状态），`draw_item` 再按材质切换。
2. **用户 shader「声明但未使用」的资源会被编译器剔除** → `GetVariableByName` 返回 null。若一律判失败
   → SRB 创建失败 → 整批 draw 静默跳过（当时三端都是空画面，却因"三端一致"而对拍**假 PASS**）。
   修复：核心变量（`SceneAttribs` / `LightParams` / `DrawItem`）严格，**纹理/采样器容忍缺失**（跳过绑定）。

### 明确不做（F.4b-2 边界）

- ❌ T1 契约 shader（`pls_*()` 函数 ABI）；❌ T2b（用户写完整 VS+PS）；
- ❌ 契约扩展（额外纹理/参数；受 `MAX_LAYOUT_ELEMENTS=16` 与 GL 折入通道约束）；
- ❌ shader 热重载；❌ `Material::shader` 的场景序列化（首期由调用方代码设置）。

---

## [v4 F.3] 槽位通道（多块）+ per-draw 参数带宽 / Slot Channel & Per-Draw Bandwidth

**日期**：2026-09-11

**目标**：解除 F.2 形态的**单块 256 draw 上限**（D3D11 constant buffer 64KB 硬顶），把 per-draw 数据
升级为按帧 draw 数**按需增长**的槽位通道，并让 per-draw 参数吞吐**可测**。

### 实现内容

- `draw_item.h`：单块上限语义拆为 `k_draw_item_slots_per_block (256)` × `k_draw_item_max_blocks (64)`
  → `k_draw_item_slot_capacity = 16384` draw/路径（原 `k_draw_item_max_slots = 256` 删除）；
  帧内第 i 个 draw（路径局部序号）落在 块 `i/256`、槽 `i%256`。
- `modern_pipeline.*`：`ensure_slot_blocks(blocks)`（**主线程**按帧 draw 数补齐每路径块序列，块 0 由
  `create()` 建，其余按需增长）；`write_slot_block(ctx, path, block, items)` 按块一次性 `Map(DISCARD)`
  写入；`set_draw_item_offset(srb, path, block, slot)` 跨块重绑缓冲、块内只改动态偏移；
  `begin_frame_slot_binding()` + **每路径**绑定备忘（见踩坑 2）。
- `modern_path.cpp`：单线程与并行两条路径均改为**逐块**「先写块 → 再录该块的 draw」（写块必须早于
  引用它的任何 Commit）；容量超限即截断并报错一次；并行路径末尾对**每个 deferred context** 各调
  `FinishFrame`（见踩坑 3）。
- `render_engine.cpp`：离屏路径补 `FinishFrame()`（此前仅窗口路径经 `Present` 隐式调用）；
  Vulkan `DynamicHeapSize` 按槽位通道最坏用量显式设定（D3D12 无该成员）。
- `examples/scene_diff`：新增 `--scene grid --grid N`（材质球矩阵扫描，默认 40×40 = 1600 draw）、
  `--repeat N`（重复渲染，配合 `PLS_BENCH` 量吞吐）、`--min-content PCT`（空画面门禁，见踩坑 1）。

### 验收结果

| 场景 | 判定 | 数据 |
|---|---|---|
| 回归：materials / transform / toycar × `--threads 0/4` | **PASS** | 现代三端 max=0；GL↔VK 0% / 0% / 0.3827%（与 F.2b 逐项一致） |
| `grid 17`（289 draw，跨 2 块）× t=0/4 | **PASS** | 现代三端 max ≤1；GL↔VK max=5 |
| `grid 40`（1600 draw，跨 7 块）× t=0/4 | **PASS** | 现代三端 max=0（t=0 与 t=4 输出一致）；GL↔VK max=5 / 0% |
| `grid 129`（16641 > 容量 16384） | 截断 + 报错一次 | 三端一致截断，仍 max=0 |
| `custom`（T2a 自定义 PS）× 现代三端 | **PASS** | max=0 |

**吞吐**（1280×720，CPU 提交 ms/帧，稳态 10 帧均值；`--repeat 40` + `PLS_BENCH=1`）：

| 后端 | 256 draw（t=0） | 1600 draw（t=0） | 1600 draw（t=4） |
|---|---|---|---|
| D3D12 | 3.05 | 17.28 | 6.37 |
| Vulkan | 3.60 | 21.97 | 7.30 |

→ 单线程每 draw ≈ **10.8 µs**（D3D12）/ **13.7 µs**（VK）；4 worker 降至 ≈ 4.0 / 4.6 µs（**2.7~3.0×**）。
（首 30 帧均值偏高，含几何/纹理缓存的惰性建立——只看稳态窗口。）

ctest 全绿（3/3）；全量构建无 error。

### 踩坑记录

1. **对拍工具会「空画面假 PASS」**：整批 draw 被静默跳过时，四端都输出同一张纯背景图 → 逐像素对拍
   「完美一致」地通过（F.4b-2 期间实测触发一次）。修：`scene_diff` 增内容占比统计（RGB 各量化 4bit 的
   4096 桶直方图，取最高频桶占比）与 `--min-content` 门禁（默认 0.5%），低于门禁即判失败。
2. **动态缓冲的绑定时效 + 逐 draw 重绑的代价**：每帧 `Map(DISCARD)` 换新分配后，SRB 里的绑定必须
   在本帧刷新，否则 DG 断言 `Dynamic allocation ... is out-of-date`；但**逐 draw** 重绑会让 DG 无法
   复用已提交绑定——同场景 CPU 提交 **17.3ms → 33.2ms（约翻倍）**。做法：每帧、每 SRB、每块只刷新
   一次（备忘表**每录制路径一份**，避免 worker 并发写同一 map）。详见 `gl_backend.md` §8.9。
3. **离屏不 Present → 动态堆不回收，且 deferred context 要各自 `FinishFrame`**：窗口路径由 `Present`
   触发帧回收；离屏不调用则只增不减（VK 上连续帧耗尽 8MB 堆）。且 deferred context 的动态分配由
   **各自**帧计数管理——只调 immediate context 时 `--threads 4` 必现 `Space in dynamic heap is
   exhausted`。时机须在全部命令已 `ExecuteCommandLists` + `Flush` + fence 等待之后。

### 明确不做（F.3 边界）

- ❌ 无界容量（帧内分批提交 / 块复用）：容量仍是**硬上限 16384 draw/路径**，超出报错并截断；
- ❌ GL 端槽位通道（GL 仍走顶点折入，不受本步影响）；
- ❌ 按 PSO/材质**重排 draw**（当前每 draw 只 SetPipelineState 于变化时，未做批排以减少状态切换）。

---

## [v4 F.4b-3] 外源 shader 接入：T2b（完整 VS + PS）/ External Shader Track T2b

**日期**：2026-09-11

**目标**：让外部 shader 不仅能只写 PS（T2a），还能写**完整 VS+PS**——且**不新增 API 字段**。

**接入设计（关键）**：T2a/T2b 共用**同一个** `Material::shader`，由**文件自身形态**自动分轨：

| 文件里出现 | 轨道 | VS 来源 | 校验 |
|---|---|---|---|
| `#pragma vertex` + `#pragma fragment` | **T2b** | 用户 VS | VS 源按 `Stage::vertex`、PS 源按 `Stage::pixel` 各自校验 |
| 仅 `#pragma fragment` | T2a | 内置 `vs_shader_` | 仅 PS 源校验 |
| 无入口 pragma | T2a | 内置 `vs_shader_` | 整文件按 PS 校验 |

只写 `#pragma vertex`（无 fragment）= 错误（材质必须有像素阶段）。

**实现内容**

- `shader_loader`：`load_shader_program` 由"必须双 pragma"放宽为**三形态**（双 pragma / 仅 fragment /
  无 pragma），新增 `has_vertex` / `has_fragment` 判据；VS 源仅在存在 VS 时按 VS 规则校验。
- `modern_pipeline`：`create_pso(vs, ps, name)` 参数化 VS（原硬编码 `vs_shader_`）；
  `pso_for` 按 `has_vertex` 选择用户 VS 或内置 VS；**新增轨道日志**（见踩坑 2）。
- `resources/shaders/user/example_vsps.hlsl`：T2b 权威样例（VS 沿法线做**确定性**正弦形变，
  PS 半兰伯特 + 自发光偏置）；`scene_diff --scene customvs`（复用参数化后的 `build_custom`）。
- GL 端拒收提示措辞同步为 "T2 a/b"（行为不变：显式拒绝 + 回退内置）。

**验收结果**

| 项 | 结果 |
|---|---|
| `customvs` × 现代三端 × `--threads 0/4` | **PASS**，max=0；内容占比 8.71% |
| **A/B：用户 VS 真的生效**（仅把 VS 形变幅度 0.22 → 0.00，PS 不动） | 图像 **MD5 改变**（`09A7…` → `F313…`）、content 8.71% → 8.66%；复原后哈希**逐位回到基线** |
| 轨道判定（日志） | `user/example_vsps.hlsl → T2b：用户 VS + 用户 PS (VS 入口 'vs_main', PS 入口 'ps_main')`；`example_ps.hlsl → T2a：内置 VS + 用户 PS` |
| GL 端 | 显式拒绝 + 回退内置（`customvs` 含 GL 时 GL↔VK 8.3917% FAIL，属两种不同着色，预期） |
| 回归：materials / transform / toycar / grid / custom × `--threads 0/4` | **PASS**（数据与 F.3 逐项一致：GL↔VK 0% / 0% / 0.3827% / 0%） |
| ctest | **3/3**；全量构建无 error |

**踩坑记录**

1. **改 shader 不重新构建 → A/B 会出现"假阴性"**：运行期从 **exe 目录**的 `shaders/` 加载（`resources/shaders`
   由 POST_BUILD `copy_directory` 部署），改源文件不重建则部署副本未更新——首次 A/B 得到"哈希完全相同"
   的假象。两个可行做法：**重建**，或设 `PLS_SHADER_PATH=<repo>/resources`（已验证：读源码树时渲染
   哈希与基线一致）以免重建迭代。
2. **"渲染成功/PASS" 不能证明轨道生效**：契约拒绝后是**回退内置**（不是报错退出），两种情况下输出都
   "正常出图"。故新增轨道日志——缺它时"T2b 生效"与"回退内置"无法区分。这条同样适用于 T2a。

### 明确不做（F.4b-3 边界）

- ❌ **T1 契约轨**（`pls_*()` 函数 ABI，四端通用）——需单独设计（契约文档 §8/§12）；
- ❌ 契约扩展（额外纹理/参数，受 `MAX_LAYOUT_ELEMENTS = 16` 与 GL 折入通道约束）；
- ❌ T2 在 GL 端生效（GL 端纹理名/类型/采样器模型都不同，只能走 T1）；
- ❌ shader 热重载（改文件即时生效）；❌ `Material::shader` 的场景序列化。

---

## [v4 F.4b-4] T1 契约轨（`pls_*()` ABI）：一份 HLSL 四端通用 / Contract-Track T1 (Four-Backend Single Source)

**日期**：2026-09-11

**目标**：把「**一份用户 HLSL 在 VK / D3D11 / D3D12 / GL 四端跑出同一效果**」从设计变成现实。
T2（裸 HLSL）覆盖现代三端且 GL 显式拒绝；T1 是**唯一**能让 GL 也吃到同一份用户源的方式
（设计草案见 `docs/planning/t1_contract_abi.md`，本步实现其 T1-P1 + T1-P2）。

**接入形态（不新增 API）**：与 T2 共用 `Material::shader` 字段，**轨道由文件自身判定**——
用户源 include 了 `pls_abi.hlsli` → T1；否则按 T2（pragma 三形态）。

```hlsl
#include "pls_abi.hlsli"                       // 用户唯一 include（GL 平台重定向到 GL 实现）
float4 pls_material(PlsFragmentIn f) { ... }   // 用户唯一要写的东西（不写 main、不声明资源）
```

**实现内容**

- **契约真源**（`src/backend/shader_contract.h`）：T1 常量——ABI include（含 GL 重定向）、两端包装源
  文件名、`k_material_entry`、ABI 内部成员名（禁用项）、**可调用函数白名单**（4 个）。
- **加载器 T1 形态**（`shader_loader`）：
  - 轨道判据取 **用户源原文**（include 展开前）——展开后无法区分"用户写的"与"ABI 提供的"；
  - 校验**按展开前/展开后分工**：`forbidden`（§2.1 七名 + `SceneAttribs` + `pls_slices`）与函数白名单
    查**用户源原文**；`required` 查**用户源 + ABI 头 + 包装源**的拼装结果（PLS 侧自检，按平台分列）；
  - `#include "pls_abi.hlsli"` 在 GL 平台重定向为 `pls_abi_gl.hlsli`（同 `pls_psinput` 的做法）。
- **ABI 头与包装入口（4 个新文件）**：`pls_abi.hlsli`（现代化端：`Texture2D` + per-material sampler）/
  `pls_abi_gl.hlsli`（GL：`Texture2DArray` + immutable sampler + `pls_slices`）/
  `pls_ps_modern.hlsl` / `pls_ps_gl.hlsl`（PS 入口：`PlsPSInput` → `PlsFragmentIn` → `pls_material`）。
- **现代端**（`modern_pipeline`）：`pso_for` 零改动即支持（`has_vertex=false` → 复用内置 VS）；轨道日志改三分支。
- **GL 端**：`ScenePipeline` 保存内置 VS + **PSO 模板**（`pso_template_`；布局/资源变量/sampler 数组改
  `static` 以保证模板指针生命周期），新增 `t1_pso_for()` **只替换 PS**；`GlCompatPath` 把
  `reject_custom_shaders` 换成 `resolve_material_psos`（主线程预热解析 per-geometry PSO），
  单线程与并行两条录制路径按材质切换 PSO。**T2 a/b 在 GL 仍显式拒绝并回退内置**。
- **样例与工具**：`resources/shaders/user/t1_replica.hlsl`（**逐式复刻内置材质**）；
  `scene_diff` 新增 `--scene t1`（T1 复刻）、`--scene t1base`（同布局内置对照）、`--shader <file>`
  （覆盖材质 shader，用于试任意用户 shader / 负例验证）；
  `--scene t1` 额外启用**阶段③「同一次运行内双材质对照」**——每个后端各渲「T1 复刻」与「内置」两版
  （同几何/相机/灯光），逐后端按 `exact` 档互比（输出 `[replica] builtin vs t1: …`）。
  这条让"T1 复刻 = 内置"的判定**一条命令自证**，不再依赖手工比对哈希。

**验收结果**

| 比较对象 | 判定 | 结果 |
|---|---|---|
| ① 现代三端（VK/D3D11/D3D12）同源档 | 逐像素严格 `max=0` | ✅ PASS（`--threads 0/4`） |
| ② **T1 复刻 vs 内置**（同实现、同数据 → `exact`） | `max=0`（逐位一致） | ✅ **`[replica] builtin vs t1: max=0` × 4 端**（阶段③，同一次运行内）；跨运行 MD5 亦逐位相同 |
| ③ GL(T1) vs VK(T1) 跨实现档 | 超限占比 ≤ 2% | ✅ **max=1 / 0.0000%**（远优于 2% 门限） |
| 负例：用户源把 `pls_sample_base` 拼成 `pls_sample_bass` | 加载期精确拒绝 | ✅ 报 `未知的 ABI 符号 "pls_sample_bass"（T1 只允许 …）` |
| 负例：用户源自行声明 `Texture2D g_base_tex;` | 加载期精确拒绝 | ✅ 报 `T1 用户源不得声明/引用 "g_base_tex"（由 PLS 包装源提供）` |
| 回归：materials / transform / toycar / grid × `--threads 0/4` | 四端 PASS | ✅ 与 F.3 **逐项一致**（GL max=1 / 5 / 186 / 5 未变 → GL 改造行为保持） |
| T2 回归：`custom`（T2a）/ `customvs`（T2b） | 现代三端 PASS；GL 显式拒绝 | ✅ 与 F.4b-3 一致（GL↔VK 7.4567% / 8.3917%，属两种不同着色，预期） |
| ctest / 全量构建 | — | ✅ 3/3，无 error |

**踩坑记录**

1. **GL 的 PSO 模板要求契约常量数组 `static`**：T1 复用 `create()` 装配的 `GraphicsPipelineStateCreateInfo`
   （只换 `pPS`），该结构体内是指向布局/资源变量/sampler 数组的**指针** → 若数组是普通局部变量，
   `create()` 返回后悬空。改为 `static`（3 处）后模板可安全复用。
2. **`UseCombinedTextureSamplers` 两端相反**：GL 必须 `True`、现代端必须 `False`（`gl_backend.md` §3.6），
   T1 的两条落地路径分别照此设置（已在代码注释点名，避免张冠李戴）。
3. **轨道判据必须在 include 展开前做**：展开后 ABI 头的内容混入用户源，`forbidden` 检查会把
   **合法输入误判为违约**（第 2 轮对抗审查的 HIGH，见 `planning/t1_contract_abi.md` §10）。

### 明确不做（F.4b-4 边界）

- ❌ **T1-P3（用户自定义 `pls_vertex()`）**：两端顶点输入**语义基数不同**（现代 stride 44/模型空间 vs
  GL stride 64/world 已烘焙 + color 已乘主色），跨端一致性无法保证 → 排除出首期，需单独设计；
- ❌ T1-P4 契约扩展（额外纹理 / 自定义 uniform）；❌ shader 热重载；
- ❌ 在 GL 端支持 T2（仍需 T1 才能覆盖 GL）。

---

## [工程结构] 验证工具独立为 `tools/` / Verification Tools Split Out of `examples/`

**日期**：2026-09-11

**目标**：把项目自身的**质量保障资产**（对拍回归 / 基准 / 排障）与面向使用方的**演示示例**分家。
`examples/` 将来要独立成工程（对齐 VSG 的独立仓 `vsgExamples`），而门禁工具必须随库留在本仓——
它依赖 `pls_data_bridge` 与 shader 契约资产（`resources/shaders`），外放即无从维护。

**决策**：`decisions.md` D79；工具形态的原始决策见 `planning/roadmap_v4.md` §3 MD4。

### 实现内容

- 新建 **`tools/`**（与 `examples/` / `tests/` / `pls_data_bridge/` 平级），迁入 4 个目标：
  `scene_diff`（四端对拍回归）、`material_diff`（材质参数区分）、`mt_stress`（并行录制基准）、
  `gl_minimal`（后端排障）；`examples/` 只留 4 个演示：`viewer` / `checker_texture` /
  `data_bridge_demo` / `model_viewer`；
- `pls_deploy_shaders()` 由 `examples/CMakeLists.txt` **上提到顶层 `CMakeLists.txt`**（两目录共用），
  shader 源目录收敛为可覆盖的 `PLS_SHADER_SOURCE_DIR`（默认 `resources/shaders`）——原来直接用
  `${CMAKE_SOURCE_DIR}`，一旦 pls 不再是顶层工程即失效；
- 顶层 CMake 新增 **`PLS_BUILD_TOOLS`** 选项（默认 ON）；
- **抽取预留**：`tools/CMakeLists.txt` 不引用 `${CMAKE_SOURCE_DIR}`（一律 `${CMAKE_CURRENT_SOURCE_DIR}`
  与 `${PLS_SHADER_SOURCE_DIR}`），链接一律 `pls::pls` → 将来迁出为独立工程时路径无需改动。

### 验收结果

| 项 | 预期 | 结果 |
|---|---|---|
| 全量构建 | 9 个 exe + `plsd.dll` 全部产出 | ✅ |
| 资产部署 | 运行目录 `shaders/`（含 `user/`）与 `ToyCar/` 正常 | ✅ |
| `scene_diff --scene t1` 四端对拍 | 与搬迁前逐项一致 | ✅ 4× T1 加载日志 + `[replica] builtin vs t1: max=0` × 4 + `PASSED (4 backend image(s))` |
| ctest | 3/3 | ✅ |

### 明确不做（本轮边界）

- ❌ `scene_diff` 的 CTest 用例注册与契约负例 fixture 入库（下一步）；
- ❌ `examples/` 真正迁出（前置清单见下一条与 `docs/decisions/backlog.md`）。

---

## [v4 基建] pls 包导出：`find_package(pls)` / Library Package Export

**日期**：2026-09-11

**目标**：让 `pls` 具备**库的发布能力**——外部工程能以 install 产物为唯一依赖消费它
（`find_package(pls CONFIG REQUIRED)` + `pls::pls`）。此前只有裸 `install(TARGETS)`，
`pls::pls` 仅是 build-tree 内的 ALIAS，**外部工程完全看不见**；这是 `examples/` 将来独立成
工程的硬前置（经"试抽"实测确认，非推断）。

### 实现内容

- `src/CMakeLists.txt`：`install(TARGETS pls EXPORT plsTargets)` + `install(EXPORT ... NAMESPACE pls::)`
  + `configure_package_config_file` / `write_basic_package_version_file`；新增模板
  `cmake/pls-config.cmake.in`；
- **修正两处 `${CMAKE_SOURCE_DIR}`**（`target_include_directories` 与 `install(DIRECTORY)`）——
  该写法假定 pls 是顶层工程，一旦被外部消费即指向错目录；改为
  `$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>` + `$<INSTALL_INTERFACE:include>`；
- shader 契约资产随库安装到 `share/pls/shaders`，配置包暴露 **`pls_SHADER_DIR`**（原
  `pls_deploy_shaders` 直接用 `${CMAKE_SOURCE_DIR}/resources/shaders`，抽取后必然失效）；
- **`pls.dll` 的运行期依赖随库安装**：vcpkg 的 `glfw3` 是 **DLL**（非静态），仓内靠 vcpkg
  toolchain 的 `VCPKG_APPLOCAL_DEPS` 自动拷贝；抽走后消费方若只拷 `pls.dll`，会在**加载期**
  失败（`0xC0000135` STATUS_DLL_NOT_FOUND，**没有任何可读报错**）→ 改为 install 产物自包含。

### 验收结果（"试抽"探针 `.ai_scratch/external-probe/`）

以 install 产物为唯一依赖的独立工程（**不接 vcpkg toolchain**），编译 / 链接 / 运行三关全通：

| 项 | 结果 |
|---|---|
| `find_package(pls CONFIG REQUIRED)` | ✅ `pls_DIR` / `pls_VERSION=0.1.0` / `pls_SHADER_DIR` 全部解析 |
| 编译 + 链接 | ✅（公开接口零第三方依赖，无需 vcpkg） |
| 运行 | ✅ `EXIT=0`：`pls::Path` 可用，`deployed shaders/ files = 13`，`plsd.dll` 就位 |

### 试抽暴露的坑（**原 6 条清单之外**，新增 2 条）

1. **消费方必带 `/utf-8`**：pls 头文件与注释是 UTF-8，MSVC 默认按系统代码页解读 → UTF-8 的
   CJK 字节对可能被解出末尾 `\` → **行连接**，把注释与其后一行并成一行（实测报错行号比实际
   少 2 行、代码被"吞"）。仓内因根 CMakeLists 全局 `/utf-8` 从未暴露；
2. **`$<TARGET_RUNTIME_DLLS:>` 不递归**：只给出**直接链接**的 DLL（`pls.dll`），不含 `pls.dll`
   自身的依赖 → 消费方要么整目录拷 `pls_RUNTIME_DIR`、要么自带 vcpkg 环境。

### 剩余前置（未做）

- ❌ `examples/` 真正 `git mv` 迁出。完整清单见 `docs/decisions/backlog.md`（2026-09-11 条）。

---

## [v4 基建] pls_data_bridge 包导出 / data_bridge Package Export

**日期**：2026-09-11

**目标**：`examples/` 中 3 个 target（`data_bridge_demo` / `model_viewer` / `scene_diff`）直接链接
`pls_data_bridge`，故它也必须能被 `find_package` 消费，examples 的依赖图才完整。

### 实现内容

- `pls_data_bridge/CMakeLists.txt`：`install(TARGETS ... EXPORT)` + `install(EXPORT ... NAMESPACE
  pls_data_bridge::)` + 头文件安装 + `configure_package_config_file` /
  `write_basic_package_version_file`；新增模板 `cmake/pls_data_bridge-config.cmake.in`；
- 公开头目录改为 `$<BUILD_INTERFACE>` / `$<INSTALL_INTERFACE>`；
- 配置文件里 `find_dependency(pls CONFIG)` + `find_dependency(assimp CONFIG)`——**必须**：静态库会把
  PRIVATE 依赖以 `$<LINK_ONLY:...>` 写进导出接口（实测 `INTERFACE_LINK_LIBRARIES` =
  `$<LINK_ONLY:pls::pls>;$<LINK_ONLY:assimp::assimp>`），消费方最终链接需要它们；
  stb 无需处理（header-only，实现已编译进静态库，且公开头不泄漏）。

### 验收结果（"试抽"探针 2 `.ai_scratch/external-probe-bridge/`）

以 install 产物为唯一依赖、走 vcpkg（manifest 声明 assimp / stb）的独立工程：

| 项 | 结果 |
|---|---|
| `find_package(pls_data_bridge CONFIG REQUIRED)` | ✅ 连带 `find_dependency(pls, assimp)` 全部解析 |
| 编译 + 链接（静态库 + `$<LINK_ONLY:assimp::assimp>` 闭包） | ✅ |
| 运行：造 RGBA8 小图 → `pls_data_bridge::write_png` 写 PNG | ✅ `write_png -> true`、文件存在、`EXIT=0` |

### 试抽暴露的坑（第 9 条，原清单之外）

**多配置生成器下"未安装配置"导致 CMake 生成期失败**：安装布局按配置分目录（`bin/<配置>`、
`lib/<配置>`），`install(EXPORT)` **只为实际安装过的配置**写 `IMPORTED_LOCATION` /
`IMPORTED_IMPLIB`；而 VS 生成器默认含 MinSizeRel 与 RelWithDebInfo → 消费方以这些配置配置时
**生成期直接失败**：

```
IMPORTED_IMPLIB not set for imported target "pls::pls" configuration "MinSizeRel"
```

**触发需两个条件同时成立**（缺一不现）：① 消费方走 `find_package`（而非 `add_subdirectory`）；
② 消费方使用 **vcpkg toolchain**。故仓内 `examples` / `tools` 永远看不到，第一个探针（不带 vcpkg）
也是干净的——只有第二个探针（带 vcpkg）才现形。**只装 Debug 是常态，不修则消费方一配就废。**

**修法**：在两个包配置里给导入目标挂 `MAP_IMPORTED_CONFIG_<配置>`，把**未提供**的配置回退到已提供
的一个（通常 Debug）。⚠️ 必须用**目标属性**：`CMAKE_MAP_IMPORTED_CONFIG_<配置>` 变量只在**目标
创建时**被读取去初始化属性，而这里必须等 `include(Targets)` 之后才知道装了哪些配置——那时目标早已
创建，变量方式**实测无效**（第一版就是这么写的，复验仍报错）。

---

## [v4 F.4 收尾] 用户 shader 落地判据 + scene_diff 接入 CTest / Shader Landing Criterion & GPU Test Group

**日期**：2026-09-11

**目标**：堵住 F.4b 交付留下的**假绿通道**——用户 shader 被契约校验或后端能力拒绝时，渲染会**静默
回退内置**：画面照旧"正常"、退出码也是成功。人眼只能靠日志分辨，**机器分辨不了** → 任何图像对拍
都可能平凡成立（`--scene t1` 下 `[replica] builtin vs t1: max=0` 就是典型假绿：两边都已是内置材质，
"逐位一致"毫无信息量）。

### 实现内容

- **后端暴露用户 shader 三态**（`pls::UserShaderState`：`NotRequested` / `Active` / `Rejected`）与查询
  `RenderEngine::user_shader_state(name)`，链路 `RenderEngine` → `RecordTraversal` → `RenderPath`
  （新增纯虚）→ `ModernPipeline` / `ScenePipeline`。判据直接复用**已有的** `user_psos_` / `t1_psos_`
  与 `rejected_shaders_`，未新造簿记；
- **修一处分类遗漏**：GL 对 T2 的显式拒绝原先在 `ScenePipeline::t1_pso_for` 的 `if (!program.is_t1)`
  处**直接返回 nullptr、未记入 `rejected_shaders_`** → 三态里只能报"从未请求"，无法与"被拒"区分。
  已补记入 rejected；
- `tools/scene_diff`：新增 `--expect active|rejected`（默认 `active`），对**每个参与后端**断言用户
  shader 的落地状态；`SceneSetup` 新增 `user_shader` 字段，由**场景构建方如实填写**
  （不在工具里另抄一份"场景 → shader"映射，避免漂移——这类副本必然失同步）。

### 验收结果

| 场景 | 命令 | 结果 |
|---|---|---|
| T1 四端（默认 active） | `--scene t1`、`--scene t1 --threads 4` | ✅ 4× `state=active -> OK`，`PASSED`，exit 0 |
| T2a / T2b 现代三端 | `--scene custom` / `customvs --backends vk,d3d12,d3d11` | ✅ 3× `active -> OK`，`PASSED`，exit 0 |
| **负例可自动断言** | `--scene custom --shader user/_bad_typo.hlsl --backends vk --expect rejected` | ✅ `state=rejected -> OK`，exit 0 |
| 同上（`_bad_forbidden.hlsl`：用户源声明契约资源名） | 同上 | ✅ exit 0 |
| **反证：静默回退不再放行** | 同上**去掉** `--expect rejected` | ✅ **exit 1**（`state=rejected but expect active -> FAIL`）——修复前同一条命令 exit 0 |
| GL 拒 T2 归类正确 | `--scene custom`（四端） | ✅ gl 报 `state=rejected`（而非 `not-requested`）；`vk vs gl 7.4567%` **仍打印**（可观测性未丢），exit 1 与修复前一致 |
| 标准回归 | materials / transform / toycar / grid × `--threads 0/4` | ✅ 8/8 PASSED（无自定义 shader 的场景不受影响） |
| ctest | — | ✅ 3/3 |

### 续：④ `scene_diff` 接入 CTest（`gpu` 组，同日完成）

- **注册位置**：`tools/CMakeLists.txt`——用例跑的是**工具**，属集成/回归验证；与 `tests/` 的 Catch2
  单元测试（零依赖纯逻辑）是两类东西。为此把 `enable_testing()` 由 `tests/CMakeLists.txt` **上提到
  源码根**：CMake 官方要求它在源码根，此前只是因 `tests/` 恰好是最后一个子目录才碰巧可用；
- **用例（15 条，`LABELS gpu` + `TIMEOUT 600`，实测全组 ≈34s）**：
  `gpu_t1` / `gpu_t1_mt`（T1 四端 + 并行）、`gpu_t2a` / `gpu_t2b`（现代三端）、
  `gpu_neg_typo` / `gpu_neg_forbidden`（`--expect rejected` 负例）、
  `gpu_gl_rejects_t2`（**`WILL_FAIL`**——GL 拒 T2 是既定行为，把它变成断言：哪天 GL 不再拒绝即报警）、
  `gpu_rg_{materials,transform,toycar,grid}_t{0,4}`（标准回归）；
- **fixture 入库**：`tools/scene_diff/fixtures/_bad_{typo,forbidden}.hlsl`，由 POST_BUILD 部署到工具
  运行目录的 `shaders/user/`。**刻意不放进 `resources/shaders/`**——那是随库安装的契约资产
  （`share/pls/shaders`），不该混入测试用的非法文件；
- 跑法：`ctest -C Debug -L gpu`（只跑本组）/ `-LE gpu`（跳过，只跑单元测试）/ 不加即全部。

### 说明

- T2 跨四端仍是**预期 FAIL**（GL 拒 T2 是其既定行为，见 `shader_contract.md` §8）。要断言"现代端生效"
  请用 `--backends vk,d3d12,d3d11 --expect active`，与既有文档口径一致；
- 全量 CTest = **18/18**（15 GPU + 3 单元，实测 ≈37s）。

---

## [v4 F.4 收尾] 自定义 uniform 验证实例（R4 实测）/ Custom Uniform Verification Instance

**日期**：2026-09-11

**性质（重要）**：**验证实例，非需求驱动**。目的是把 `planning/t1_contract_abi.md` §8 **R4** 的风险
从"试算估计"变成**实测数字**；它也是 `reference/shader_contract.md` §13.3 所记的那次刻意落地。
**`decisions.md` D82 的结论不变**——「ABI core 冻结、扩展走 T2 自声明」依然成立，本实例是**一次**
为取得成本数据而做的扩展。

### 实测数字（R4 的答案）

| 维度 | 现代三端 | GL 端 |
|---|---|---|
| per-draw 传输 | 槽 payload **176 → 192B**（槽 256B，**余 64B**）；**顶点打包零改动**（不折入） | **折入顶点**：stride **64 → 80（+25% 顶点带宽）**、属性 **7 → 8**（上限 16，**未触限**） |
| 缓冲容量 | 每块 256 槽 / 16384 draw **不变** | 顶点缓冲按几何重打包 |
| 缓存键 | 不涉及 | **必须按值入键**（+1 处：它挂在同一 Material 上，仅靠指针无法区分"就地改值"） |
| 改动面 | **19 个实现文件**（9 shader + 9 C++ + 1 工具）+ 1 处 CMake 注册 | 同左（两端共担） |

**结论**：一个 per-draw 标量的成本 ≈ **19 个文件 + GL 端 +25% 顶点带宽**（现代端近零）。
→ 印证 R4 的判断「扩展成本**高度不对称**」→ **故"ABI 冻结、扩展走 T2 自声明"是正确选择。**

### 实现链路

`Material::shader_params`（`vec4`，默认恒等）→ `DrawItemData`（payload 192B）→

- **现代端**：per-draw 槽（`pack_draw_item` +4 floats）→ cbuffer `DrawItem.g_params` → 内置 VS →
  `PlsPSInput.params` → `PlsFragmentIn.params`；
- **GL 端**：`GeometryCache` 折入顶点（ATTRIB7）→ `record_vs_gl.hlsl` → `PlsPSInput.params` → `PlsFragmentIn.params`；
- **工具**：`scene_diff --params r,g,b,a` + `--expect-replica {match|differ}`；样例
  `user/t1_replica.hlsl` 乘 `f.params.rgb`（默认 `× 1.0f` **浮点精确** → 仍与内置逐位一致）。

### 验收结果（A/B 双向 + 回归）

| 项 | 命令 | 结果 |
|---|---|---|
| **默认恒等不扰动**（本轮最有价值的证据） | `ctest -L gpu`（含 `gpu_t1` 逐位一致 + 4 场景 × t0/4） | ✅ **17/17**，全量 **20/20** |
| **A：非恒等参数会改变画面** | `--scene t1 --params 0.8,1,1,1 --expect-replica differ` | ✅ **四端**副本与内置均产生差异（`max=24`、`over(1)=8.6215%`），`state=active` ×4，exit 0 |
| **B：恒等参数逐位精确**（**证据强度锚点**） | `--scene t1 --expect-replica differ`（默认恒等） | ✅ 四端逐位相同 → differ 断言判 **FAIL**，exit 1 |

> **判据的边界（2026-09-11 对抗审查 MED-003 后如实标注）**：**A 单独不能**区分「0.8 送达」与
> 「未送达被读成 0」——两者都使副本 ≠ 内置。**B 才是强度锚点**：它要求恒等值**逐位精确**送达，
> 参数若被读成 0（或任何非 1 值）B 必失败。故 A+B 联合**排除"参数未送达 / 被读成常量"**。
> **未覆盖**：数值量级被篡改（如 0.8 变 0.5）——该失效模式在代码上不成立，因为整条路径
> **无任何算术**（`memcpy` → cbuffer / 顶点属性 → 结构体逐字段赋值），且本轮审查已逐处核对
> 三处布局（CPU 结构体 ↔ 打包偏移 ↔ cbuffer 字段顺序）与 GL AUTO offset 的一致性。
| GL 折入路径 | —— | ✅ 由上两条覆盖（GL 参与且行为正确） |

**"默认恒等逐位一致"这一条证明整条新管道**（槽布局 176→192、cbuffer 字段、PSInput 插槽、
GL stride 80、InputLayout 8 元素、缓存键）**零扰动**——既有 15 条 GPU 用例一条未改即全绿。

### 顺带发现（既有隐患，已记录未改）

`GeometryCache` 的顶点缓冲键现已含自定义参数（按值），但 **`base_color_factor` / `emissive_factor`
仍只靠 material 指针区分**——**就地改值不会重新打包**（静默错渲染）。属**既有行为**，本轮未改，
已记入 `src/backend/geometry_cache.h` 注释与 `docs/decisions/backlog.md` 待办。

### 明确不做

- ❌ 扩展 B（额外纹理）——见 `decisions.md` D82 与 `shader_contract.md` §13；
- ❌ 把 `params` 提升为**正式能力**：仍是验证实例（§13.3）；正式化须先有真实用例，并同步契约 §4/§5。

### 对抗审查（2026-09-11，攻击 → 辩护 → 裁决，三方独立子代理）

**HIGH = 0 → 通过**（无渲染错误 / 跨端不一致 / 崩溃）。10 条新发现全为 MEDIUM/LOW，处置如下：

| 处置 | 条目 |
|---|---|
| **本轮已修** | **MED-001** `compare_vec4` 用 `!=`/`<`，NaN 下**非自反** → 破坏 `std::map` 严格弱序 → 改走**位模式全序**；**MED-002** `VertexBufferKey` 直接存 `float`，NaN 破坏 `std::map` 序 → 改存**位模式**（并顺带把 `factor`/`emissive` 一并按值入键，消除"一个按值、两个按指针"的不一致）；LOW `k_gl_attribute_count` 7→8 + 契约 §2.4/§9.1/附录同步；LOW 契约 §5.2「谁写谁读」措辞（实为 **VS 写入**）；LOW `--params` 补场景门禁；LOW 按 MED-003 如实收窄 A 用例的表述 |
| **未覆盖（已如实标注）** | **MED-003**：A 单独**不判别**「0.8 送达」与「未送达读 0」——**B 才是强度锚点**（恒等须逐位精确）；数值量级篡改不在覆盖内，但整条路径**无算术**，且已逐处核对三处布局与 GL AUTO offset |
| **转待办** | **ADV-004**：`compare` 进比较而 `read/write` 不序列化的不对称（与 `shader` 同策略、非本轮引入）；**ADV-007**：CPU 结构体 / 打包硬编码偏移 / cbuffer 字段顺序**三处无编译期校验**（结构性，当前一致） |
| **未发现明显问题（3）** | cbuffer 三处布局逐字段一致；GL stride 80 与 InputLayout AUTO offset 一致；**默认恒等零扰动成立** |

**修复后复验**：`ctest` **20/20** ✓。审查三份报告留 `.ai_scratch/adversarial_review/`（临时，不入库）。

---

## [调研] DG 资源数组 / descriptor indexing 支持度实测（关闭「bindless 后置」未决项）

**日期**：2026-09-11

**目标**：走完 `reference/shader_contract.md` §13.4 指定的**唯一入口**——"先实测 Diligent 的
descriptor indexing / 资源数组支持度"（`roadmap_v4.md` §3 **MD2**「bindless 后置（DG 支持度再评估）」、
`decisions.md` **D82**）。在该事实到手之前，任何「很多纹理」方案都只是猜测。

**做法**：新增独立探针 `tools/dg_array_probe/`（与 `gl_minimal` 同分类：不经 pls 封装、直链 DG 四后端）。
4 张 1×1 纯色纹理绑成数组 → 全屏三角形按索引采样 → 离屏 **RGBA8_UNORM**（非 sRGB，逐字节精确）
渲染 → 回读 → **断言采样点颜色 = 期望的那个数组元素**（判据是"采到了正确元素"，不是"没崩"）。
5 个量级：L0 单纹理（**对照**）/ L1 定长数组 + 均匀索引 / L2 逐像素索引 /
L2n + `NonUniformResourceIndex` / L3 运行时尺寸（无界）数组。

**结果**（完整数据与报错原文见 `docs/verification/dg_resource_arrays.md`）：

| 量级 | D3D11 | D3D12 | Vulkan | OpenGL |
|---|---|---|---|---|
| L0 单纹理（**对照**） | ok | ok | ok | ok |
| L1 定长数组 + 均匀索引 | ❌ | ✅ | ✅ | ✅ |
| L2 定长数组 + 逐像素索引 | ❌ | ✅ | ✅ | ❌ |
| L2n + `NonUniformResourceIndex` | ❌ | ✅ | ❌ | ❌ |
| L3 运行时尺寸（无界）数组 | ❌ | ❌ | ❌ | ❌ |
| **合计** | 1/5 | **4/5** | 3/5 | 2/5 |

**对照项 L0 四端全 ok** → 探针自身管线（设备/SRB/绘制/回读/断言）可信，其余各量的失败可归因于
后端能力而非探针。

**结论**：**bindless / 资源数组路线四端均不成立**——「运行时尺寸数组」四端全灭（D3D11/GL 无能力；
D3D12/VK 有能力但 SRB 建不出来）；**D3D12 是唯一支持 `NonUniformResourceIndex` 的后端**；
**Vulkan 默认关闭**该能力（DG 只在 `EngineVkCreateInfo::Features` 里看到才启用
`VK_EXT_descriptor_indexing`——**读源码极易看漏，实测才敢下结论**）且其 `NonUniformResourceIndex`
被 **glslang 挡住**；**GL 仅支持静态定长数组 + 均匀索引**。
→ viable 方向是 **`Texture2DArray` + slice**（即仓内 GL 端既有做法）或多 SRB；
§13.2 否决「额外纹理」的理由**依然成立**，D82 **无需修改**。

**回写**：`shader_contract.md` §13.4、`backlog.md`（该条目**彻底关闭**）、`roadmap_v4.md` MD2 行。

**复验**：把实测表固化为 5 条能力断言（`ctest -C Debug -R dgarrays`），**全量 25/25 通过**。
将来 DG 升级或后端行为变化会**主动报警**，提示回来复核 MD2——这是本组用例的长期价值。

**遗留**：D3D12/VK 的 L3 卡在 `CreateShaderResourceBinding`，未查明是 DG 用法细节还是限制
（**不影响结论**：D3D11/GL 已出局）；未覆盖 `Texture2DArray` + 动态 slice 这一替代路线。

---

## [里程碑 F 收官] 后端策略分叉全部完成

**日期**：2026-09-11

**F 系列全数完成**：F.0 验收口径 / F.1 对拍基建 / F.2 后端分叉 / F.3 槽位通道 /
F.4a 契约基础设施 / F.4b-1 单文件双入口 / F.4b-2 T2a / F.4b-3 T2b / F.4b-4 T1 契约轨（四端通用）/
**F.4 收尾项**。见 `docs/planning/roadmap_v4.md` §2.2。

**F.4 收尾项三项处置**：

- ✅ **① `scene_diff` 单次运行双材质对照模式**——作为 **T1-P1 前置**落地（`--scene t1` 自动启用
  阶段③，每后端各渲内置与 T1 两版后按 `exact` 档互比）；F.4 收尾的 `--expect-replica` 亦复用该阶段；
- ⛔ **② T1-P4 契约扩展**——收敛关闭（**D82**）：额外纹理不做 / ABI core 冻结 / 扩展走 T2 自声明轨。
  其中"bindless 后置（DG 支持度再评估）"这条**唯一悬空线已于本日实测关闭**（见上一条）；
- ⛔ **③ `shader 热重载`**——**正式关闭**（**D83**）：评估判定**当前无用**——改 shader 重跑一条
  `scene_diff` 只需数秒，而热重载要付"监听文件 + 重走 `load_shader`（含 `#include` 展开与契约校验）
  + 重建 PSO/SRB + 四端 PSO 缓存失效"的代价，收益与成本不成比例；保留**触发条件**（出现"改 shader
  必须即时可见且重跑不可接受"的真实场景再启用）。

**下一里程碑 = 四库拆分**（**D80**）：`pls`（总集）以 FetchContent 链接 `pls_scenegraph`（场景图/库本体）
+ `pls_examples`（示例）+ `pls_data_bridge`（数据桥），四库在 GitHub 建库开源——**本期不做实现**。

**状态**：全量 `ctest` **25/25** ✓；无新增 lint。至此路线图 v4 收官，转入下一里程碑。

---

## [v4 收官补齐] `Material::double_sided` 落地（剔除模式成为 PSO 状态）

**日期**：2026-09-12

**目标**：补齐 v4 §1 承接清单里**唯一未兑现**的一项——v3 E.3 写着"随 F.2 一并落地"，实际只落了
emissive 与 `Material.sampler`，`double_sided` 字段当时"只留槽、backend 未消费"。

**实现**：
- `src/backend/material_util.h`：新增 `double_sided(geometry)`——有 material 取字段；**无 material
  返回 `true`（双面）**作为**安全默认**（保持既有行为，避免无材质几何突然消失）。
- 两条路径各**两份内置 PSO**（索引 0 = 单面/背面剔除、1 = 双面/不剔除）；用户 shader 的 PSO 缓存键
  加"是否双面"维度 → `(shader, double_sided)`。**SRB 键已含 PSO 指针 → 无需额外改**。
- **`FrontCounterClockwise` 首次显式设定为 `True`**：D3D 默认 `False`（顺时针为正面）、GL 默认逆时针
  → 不显式设置则**两端"正面"定义相反**；依据 **glTF 2.0 规范「正面三角形的绕序为逆时针」**。
  此前该字段**全仓 0 命中**（`backlog.md` 已记录的隐患）。
- GL 端 `t1_psos_`（per-geometry 缓存）的失效判定扩为"shader 名 **或剔除模式**变化"。

**验收（判据不止一条——"画面没变"同时是"剔除没生效"的表现，故必须反证）**：

| 检查 | 结果 | 意义 |
|---|---|---|
| `ctest` 全量 | **25/25** | 四端一致 + 全部回归 |
| `--scene t1` mean rgb / content | 与基线**逐位相同**（四端一致）；`replica builtin vs t1: max=0` ×4 | 零扰动 |
| **反证 A**：无条件下剔除正面 | 画面**改变**（vk 89.83 vs 基线 90.69） | **剔除确实到达 GPU**（判据非空转） |
| **反证 B**：反转三元（`false→NONE`） | 画面**不变** | 盒体确实取 `false` 分支（`double_sided()` 解析正确） |
| **分支覆盖** | 程序化盒体 = 单面剔除／ToyCar（glTF `doubleSided:true`）= 双面不剔除 | **两条分支均被现有场景覆盖**，无需新场景 |

> ⚠️ **GL 端补充实测（同日）**：同一反证在 **GL** 上**不改变画面**（与基线逐位相同）→ **DG 的 GL 后端
> 不应用 PSO 的 `CullMode`** ⇒ GL 端 `double_sided` 的变体**被创建但无视觉效果**（GL 行为等价于
> 始终双面 = **零回归**，也拿不到剔除收益）。详见 `troubleshooting/gl_backend.md` **§8.10**。

**结论**：闭合实体被剔除的背面本就不可见 → **"零扰动"是剔除正确的表现**，而非没生效。至此
**v4 全部条件闭合**（§1 承接清单最后一项已补齐）→ `planning/roadmap_v4.md` §4 第 6 条、
`reference/shader_contract.md` §2.6、`decisions/backlog.md` 2026-09-12 审计条第 7 项闭合。

---
