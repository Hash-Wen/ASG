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
