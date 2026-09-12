# 变更日志 / Changelog

> 本文档按里程碑记录 PLS 项目的重要变更，**每节 ≤30 行**（`AGENTS.md` §9「工作方式收敛」/ `decisions.md` D84）。
> 每节只保留：变更要点 + 验收结论 + **指向权威文档的链接**；实现细节、推演过程、审查记录在 `docs/` 里。
>
> **细节去哪了**：
> - 对拍 / 验收数据表 → `docs/verification/backends_diff.md`
> - 性能（并行录制 / 槽位通道吞吐）→ `docs/verification/perf_slot_channel.md`
> - 自定义 uniform 成本与判据边界 → `docs/verification/uniform_cost.md`
> - DG 资源数组支持度 → `docs/verification/dg_resource_arrays.md`
> - 后端踩坑 / 能力边界（含历史归档 §8.11）→ `docs/troubleshooting/gl_backend.md`
> - 决策（D 编号）/ 未排期项 → `docs/decisions/decisions.md`、`docs/decisions/backlog.md`
> - shader 契约 → `docs/reference/shader_contract.md`；里程碑状态 → `docs/planning/roadmap_v4.md`

---

## [里程碑 A] 最小可用 Viewer + 多后端渲染 / Minimal Viewer with Multi-Backend Rendering

**日期**：2026-08-30 ｜ **影响**：打通「开窗 → 场景图 → Camera/MVP → DG 渲染」端到端链路，四后端可切换。

**变更**
- `core`（`Object`/`ref_ptr`/`Visitor`/`Allocator`/`Mask`…）、`maths`（header-only 向量/矩阵/四元数/包围体）、`nodes`（`Node`/`Group`/`Geometry`）、`app`（`Camera`/`View`/`WindowTraits`/`Window`/`Viewer` 三段式帧循环）、`backend`（`RenderEngine` PIMPL，公共接口不泄漏 DG 头）。
- 四后端 D3D11 / D3D12 / OpenGL / Vulkan 运行期切换（含 NDC Y 方向翻转适配）。
- 构建：单库 `pls` + 功能域划分；`PLS_API` 导出宏；GLFW 上移到库（PRIVATE）；DiligentCore 迁出独立构建（`DILIGENT_INSTALL_DIR` 引 install 产物）；vcpkg manifest（`catch2` / `glfw3`）。
- 示例：`examples/viewer`（出窗渲染两三角形）、`examples/multi_backend`（四后端 2×2 并排）。

**验收**：四后端开窗渲染同一场景正确；窗口关闭 / Esc 正常销毁退出 ✅（路线图 M0~M5 全部完成）

**边界**：❌ 多线程提交、视锥剔除、深度排序、LOD、`StateGroup`、`CommandGraph`、纹理/材质、动画、`DatabasePager`

**详见**：`docs/planning/archive/roadmap.md`；踩坑（GLFW 关闭需主动释放 `ref_ptr<Window>`；`glfwSetWindowPos` 坐标是客户区左上角）见 `docs/reference/vsg_migration/06_app_mapping.md`

---

## [里程碑 B] 相机交互 / Camera Interaction（Trackball）

**日期**：2026-09-01 ｜ **影响**：`Trackball` 接管相机，鼠标 + 键盘漫游场景。

**变更**
- `ui`：13 个事件类（对齐 `vsg/ui`）；`Window` 加 GLFW 回调构造事件 → `Viewer` 分发；`CloseHandler`（Esc）。
- `app`：`ViewMatrix`/`LookAt`（构造时正交化 up）；`Trackball`（左键旋转 / 中键平移 / 滚轮缩放；WASD+QE、JKILUO、空格回视点、数字键预设视点）；`Camera` 改持 `ref_ptr<ViewMatrix>`，与 Trackball 共享同一 `LookAt`。

**验收**：旋转/平移/缩放无漂移；键盘漫游与回视点正常；`LookAt::transform()` 动态更新渲染正确 ✅

**技术债**：惯性 throw、视点动画、GLFW auto-repeat、`cast<LookAt>()` 不缓存、多窗口、渲染区域判定、`handled` 未置位 → `docs/planning/archive/roadmap_v2.md` §4.4

**边界**：❌ 触摸；多窗口各自独立 Trackball

**详见**：三条已修根因（旋转漂移未重正交化 / "转久了乱"是坐标系错配非万向节锁 / `cross` 参数序反）→ `docs/decisions/backlog.md`「鼠标手感」条内附

---

## [里程碑 C] 纹理系统 / Texture System（贴图盒子）

**日期**：2026-09-01 ｜ **影响**：`Geometry` 重构为 VSG 式分离数组；新增 `state` 域纹理纯数据；渲染贴图盒子。

**变更**
- C1 `Geometry`：删交错 `Vertex` 结构体，改四个 `ref_ptr<Data>`（`vertex_array`/`tex_coord_array`/`color_array`/`indices`）。
- C2 `state`（新域）：`Image`（`ref_ptr<Data>` + `uint32_t format`）、`Sampler`（`Filter`/`AddressMode` + `max_anisotropy`，枚举对齐 Vk 数值）。
- C3 `create_box`：24 顶点 + 36 索引 + 每面独立 UV 的分离数组（对齐 VSG `utils/Builder.h`）。
- C4 backend：`RecordTraversal` 从 `RenderEngine` 拆出；三 slot 布局（position/color/uv）；`Image`/`Sampler` → DG 纹理；无纹理走 1×1 白纹理兜底（单 PSO 覆盖两路径）；有索引走 `DrawIndexed`。
- C5 `core/array2d.h`：`Array2D<T>`（行主序）+ `UBVec4Array2D` 别名。
- 示例：`examples/checker_texture`（程序化 256×256 棋盘格，四后端实机验证）。

**验收**：贴图盒子纹理方向正确、随相机旋转正常；彩色三角形经重构不回归 ✅

**详见**：两条踩坑（纹理上传 `Stride` 是 row pitch 而非元素 stride；`pls::Filter` 与 DG 枚举数值不同禁止强转）→ `docs/troubleshooting/gl_backend.md` §8.11 第 9/10 条

---

## [里程碑 D] 模型加载 + 日志 / Model Loading + Logger

**日期**：2026-09-02 ｜ **影响**：补齐 `Logger`；`pls_data_bridge` 工程落地；obj 模型正确加载渲染。

**变更**
- D1 `io/Logger`：自实现零依赖（`Logger` 抽象 + `StdLogger`；`std::format` 编译期校验；`fatal` 只输出不抛异常）。
- D2 `pls_data_bridge`（新工程，对齐 `vsgXchange`）：静态库 + 独立命名空间；`AssimpReaderWriter` 继承 `pls::ReaderWriter`（PIMPL 隐藏 assimp）。
- D3 obj 解析：`aiScene → pls::Node`（分离数组 position/uv/indices + `aiNode` 树递归 `Group`）；`FlipUVs`；材质贴图经 `stb_image` → `pls::Image`。
- D4 索引类型按 `indices->value_size()` 动态选 `VT_UINT16`/`VT_UINT32`。

**验收**：obj 位置/UV/面正确渲染；加载失败经 `Logger` 输出，不静默失败 ✅

**遗留（已归档）**：OpenGL MVP uniform 全零 → `docs/troubleshooting/gl_backend.md`

**详见**：四条踩坑（索引类型写死 / UV V 方向 / 定额兜底缓冲 assert / `MUTABLE` 不可重复绑）→ `gl_backend.md` §8.11 第 7/11/12/14 条

---

## [里程碑 E] 统一纹理路线 + deferred 并行录制 / Unified Texture Array + Deferred Parallel Recording

**日期**：2026-09-08 ｜ **影响**：绕开 DG GL 的 per-draw 换纹理缺陷；打通 deferred context 并行录制（`--threads N`）。

**变更**
- **纹理统一**：全场景贴图（无 mip、RGBA8_sRGB）打包单 `TEX_2D_ARRAY` + 单 SRB，末层全白兜底；`slice` 走顶点属性；顶点/索引/材质收敛为**单一 HLSL 源** + interleaved 单顶点缓冲（绕开多 BufferSlot attribute 错位）。
- **deferred 并行录制**：引擎创建预建 worker deferred contexts（GL 忽略）；`record_parallel` 均分几何列表 → 各 worker `Begin → SetRT → SetPSO → DrawIndexed → FinishCommandList` → 主线程 `ExecuteCommandLists`。
- **`record_traversal` 拆分**：`TextureBank` / `GeometryCache` / `ScenePipeline` / `vertex_layout.h` / `scene_collect.h`，编排器只做按序串联（组件互不持有）。
- **shader 外置**：`resources/shaders/*.hlsl`（单一源、可独立编辑）+ `pls_deploy_shaders()` + 运行期经 pls io 读文本（宽字符，中文路径安全）；**不接** DG `ShaderSourceStreamFactory`。
- **DG 日志降噪**：`SetDebugMessageCallback` 接入 pls Logger（INFO→debug，`PLS_DG_INFO=1` 回看）。

**验收**：四后端渲染同一模型无条纹/偏色；VK `--threads 1/4` 并行录制正常 ✅
**性能**：小场景 0.42/0.42/1.05 ms；大场景（1500/10000 draw）加速比 ~1.7×/~1.9× → `docs/verification/perf_slot_channel.md`

**遗留**：大场景线程扩展性（`threads 8` 无进一步收益）；运行期顶点/纹理数据变动的多线程接入

**详见**：三条踩坑（worker contexts 指针悬垂 / DYNAMIC 缓冲须在录制它的 context 上 Map / 窗口白闪）→ `gl_backend.md` §8.11 第 1/2/3 条

---

### E3 材质系统追加（2026-09-09，roadmap_v3 E.3 起步）

- **E3-s-a**：`ScenePipeline` 持「1 + worker 数」多 SRB，`draw_geometry(ctx, srb, geom)` 的 SRB 由录制路径给定（纯重构，零画面变化）。
- **E3-s-b**：**per-draw uniform 在 DG GL 后端系统性不可行**（`SetBufferOffset` / 每 draw `SetBufferRange` / inline constants 三种官方机制在 GL 全部按 draw 不生效）→ 改动**整体回退**，材质参数改走**顶点属性**路线（归档 `gl_backend.md` §8.5）。
- **E3-b**：bridge 产 `pls::Material`（DIFFUSE 贴图 + Kd/opacity + twosided，per-mesh 挂 `geometry.material`）；`base_color_factor` 折入顶点色；interleaved 缓存键扩为 pos/uv/color/material/image 五元组。
- **E3-v**：`examples/material_diff`（4 组 `base_color_factor`）四后端完全一致；`mt_stress` 复测加速比 ~1.73×。

**详见**：`docs/troubleshooting/gl_backend.md` §8.5；性能 → `docs/verification/perf_slot_channel.md`

---

### E.4 前向光照（2026-09-09，roadmap_v3 E.4 完成）

- **法线回补**（D5）：`Geometry.normal_array`；bridge 导 `mNormals`，缺则 `aiProcess_GenSmoothNormals`；interleaved 格式扩为 pos+uv+color+normal+slice（**stride 48**，AUTO offset 0/12/20/32/44），无法线兜底 `(0,1,0)`。
- **光照数据**：`state/light.h`（`Light`/`AmbientLight`/`DirectionalLight` 纯数据）由 `View` 持有。
- **光照 uniform**：DYNAMIC `LightParams` cbuffer，**帧粒度**（随 MVP 同机制每帧每录制 ctx Map）→ GL 安全。
- **shader**：Blinn-Phong（环境 + 平行光 diffuse/spec）；示例挂灯（`material_diff` 改径向外法线；`model_viewer` ambient 0.1 / dir 1.3）。

**验收**：女模与立方体明暗连续、四后端一致 ✅

---

### ST Scene Transform（2026-09-09，独立小里程碑，backlog 归档）

- `MatrixTransform : Inherit<Group, …>`（持列主序 `mat4`，**继承 Group** → 现有收集器零 Visitor 改动）。
- `scene_collect`：`DrawGeometry{geometry, world}` + `collect_draw_items()`（沿 MT 子树累乘世界矩阵，列向量左乘）。
- `geometry_cache`：世界矩阵**烘焙进顶点**（延续 attribute 路线），缓存键含矩阵值。
- 示例：`material_diff` 四盒改用 `MatrixTransform(translate)` 摆位。

**验收**：`material_diff` / `model_viewer` 四后端视觉与改造前一致 ✅

**已知边界**：非均匀缩放应逆转置（见下条）；运行期改 MT 矩阵不失效缓存（与静态顶点同语义）

**详见**：`docs/decisions/backlog.md` 2026-09-09 条

---

### ST-b 数据桥 aiNode 层级变换（2026-09-09）

- `aiNode` 每个节点包一层 `pls::MatrixTransform`（row-major `aiMatrix4x4` → 本项目列主序 `mat4`，即转置），mesh 转 `Geometry`、子节点递归 → glTF/FBX 层级导入正确性前提具备。
- 验证：obj（多为单位变换）四端一致；**非单位层级变换待真实资产实测**（后由 ToyCar 闭环）。

---

### ST 收尾：法线逆转置 + 相机世界空间适配（2026-09-09）

- **法线逆转置**（commit `8306139`）：非均匀缩放下法线改乘世界矩阵 3×3 的**逆转置**；A/B 对照验证（直接线性法线明暗错位、逆转置正确），四端回归一致。
- **`model_viewer` 相机适配**（commit `dd3a336`）：AABB 收集沿 `MatrixTransform` 累乘**世界空间**变换（修掉 `scale=1e-4` 模型按错误包围球摆相机导致**空屏**）；`z_near` 改为 `max((dist - radius) * 5%, radius * 0.1%)`（留放大余量 + 极小兜底）。
- **ToyCar.gltf**（自带非单位节点变换 + emissive 贴图）四后端一致 → ST-b 遗留闭环。

**验收**：ctest 全绿；`model_viewer -q ToyCar` 四端一致 ✅

**详见**：`docs/decisions/backlog.md` 2026-09-12 条（含 `z_near` 公式与 AABB 细节）

---

## [v4 F.1] 自动对拍基建：四端离屏渲染 + 像素对拍 / Offscreen Cross-Backend Diff Harness

**日期**：2026-09-11 ｜ **影响**：建立"跨后端画面一致性"的自动验证地基，并落定 F.0 验收口径（GL 一等复刻，不做 dev 入口）。

**变更**
- backend：`RenderTargetDesc` / `RenderTarget` 把渲染目标与交换链解耦；`initialize_offscreen` / `render_to_image` / `is_offscreen`；读回四端统一（`CopyTexture → staging → Map`，VK/D3D12 补 fence 同步）。
- `pls_data_bridge`：新增 `write_png`（stb_image_write，与读侧对称）。
- `scene_diff`（新工具）：四端离屏渲染 → 落盘 PNG → **两阶段互比**（① 现代三端同源档 ② GL↔VK 跨实现档）；三场景（ToyCar / 材质球矩阵 / 动态变换压力）；GL 离屏借隐藏 GLFW 窗口取 context；退出码可接 CI。

**验收**：三场景 × 四端 PASS（数据 → `docs/verification/backends_diff.md`）；ctest 3/3

**边界**：❌ 跨端 golden 图入库（只做同一次运行内互比）；❌ `RenderPath` 抽象（留到 F.2）；❌ DG `GraphicsTools`

**详见**：踩坑（GL 离屏读回**上下颠倒**——行序按后端翻转，症状是"均值相同但 18% 像素超限"；只能映射 `USAGE_STAGING`；staging Map 的 fence 同步；`NOMINMAX`）→ `docs/troubleshooting/gl_backend.md` §8.6 与 §8.11 第 20 条

---

## [v4 F.2a] 后端分叉：现代端 per-draw uniform 槽 / Backend Split: Modern Per-Draw Slot Path

**日期**：2026-09-11 ｜ **影响**：把「每 draw 可变状态如何送达 shader」按后端切开，现代端不再被 GL 限制反向塑造。

**变更**
- **共享层（双轨唯一实现）**：`draw_item.h`（`DrawItemData` + `fill_draw_item` + 槽常量）、`light_params.h`、`material_util`（emissive 解析）、`Material.emissive_image`/`emissive_factor`（含 data_bridge 读 glTF）。
- **分叉骨架**：`RenderPath` 接口 + `create_render_path` —— **全工程唯一的分叉判定点**（`DgContext::legacy_gl` → `GlCompatPath`，其余 → `ModernPath`）；`record_traversal` 瘦身为纯编排器（零 `if (backend == GL)`）。
- `GlCompatPath`：现有 attribute 折入实现**整体搬运**，行为零变化（对拍逐位一致）。
- **现代端**：顶点只含 pos/uv/color/normal（**stride 44**）→ 顶点缓存键去掉矩阵值、**同一几何多实例共享缓冲**；per-draw 数据走 `cbuffer DrawItem`（每路径 64KB = 256 槽 × 256B，两阶段：先写满本路径 → 再逐 draw `SetBufferOffset` + Draw）；法线 `inverse_3x3` 逆转置。
- shader **一变体一文件**（`record_vs/ps.hlsl` 现代读槽、`*_gl.hlsl` 读属性），不用条件编译。

**验收**：三场景 × 四端（t=0/4）PASS（数据 → `docs/verification/backends_diff.md`）；ctest 3/3

**边界**：❌ 独立 mip 纹理 / per-material SRB（F.2b）；❌ emissive 参与输出；❌ 槽容量扩展（F.3）

**详见**：5 条踩坑（D3D11 槽缓冲须 `USAGE_DYNAMIC`+`Map`、deferred 只接受 `MAP_FLAG_DISCARD`、写槽须早于任何 Commit、`SetBufferOffset` 必配 `SetBufferRange`、HLSL 不能 `#ifdef` 做双变体）→ `gl_backend.md` §8.7

---

## [v4 F.2b] 现代端独立纹理 + per-material SRB + emissive 落地 / Independent Mip Textures, Per-Material SRB & Emissive

**日期**：2026-09-11 ｜ **影响**：现代端纹理组织与绑定按现代化形态落地，并以真实 glTF 需求（emissive）打通两端。

**变更**
- **现代端**：`texture_cache`（per-image 独立 `RGBA8_UNORM_SRGB` + **CPU box-filter mip 链**，四端算法一致、不用 DG `GenerateMips`；无贴图用共享 1×1 白纹理）；`sampler_util`（`pls::Sampler` → DG `SamplerDesc`）；`modern_pipeline` 改「独立纹理 + 独立采样器」（`UseCombinedTextureSamplers=False`）+ per-material SRB 缓存（key = SRV + sampler，每录制路径一份）；`modern_path` 贴图**由 TextureCache 直接按材质绑定（不再走 array + slice）**，并**主线程预热**全部材质资源（worker 只查缓存）。
- **GL 兼容路径**：`TextureBank` 扩为 base / emissive **两个** `Texture2DArray`（各有白层兜底）；顶点 stride **48 → 64**（新增 `emissive_slice` ATTRIB5 + `emissive` 系数 ATTRIB6）；InputLayout 扩到 7 元素；PS 加 `+ emissive`。

**验收**：三场景四端（t=0/4）PASS；**跨实现档按占比校准为 ≤2%**（差异集中在几何边缘像素）；emissive 链路经 ToyCar 车灯验证 → 数据与校准依据见 `docs/verification/backends_diff.md`

**边界**：❌ bindless / descriptor indexing（MD2 后置）；❌ GL 端 mip；❌ 槽容量扩展（F.3）

**详见**：踩坑（GL 布局扩展必须同步改 InputLayout——错位时 toycar 99.5% 像素不同；缓存并发写→改主线程预热；`FILTER_TYPE_NEAREST` 不存在应为 `FILTER_TYPE_POINT`）→ `gl_backend.md` §8.8 与 §8.11 第 4/8/13 条

---

## [v4 F.4a] Shader 契约基础设施 + 走甲落地 / Shader Contract Infrastructure & PSInput Contract

**日期**：2026-09-11 ｜ **影响**：把「PLS 约定名」从文档变成**可执行契约**（单一真源 + 加载期校验），PS 不再声明 `DrawItem`。

**变更**
- `backend/shader_contract.h`：硬约束名单**单一真源**（7 资源名 / `ATTRIB` 前缀 / 布局上限 16 / `PlsPSInput` 名与 include 名），C++ 绑定与校验器共用。
- `shader_loader`：`load_shader(file, platform, stage)` —— **PLS 自行递归展开 `#include`**（含环检测，不依赖 DG stream factory，四端输入逐字一致）+ 契约校验（按平台/阶段检查必含/禁含资源名，**校验前剥离注释**）。
- **走甲**：`DrawItem` 资源变量由 `VERTEX|PIXEL` 收窄为仅 `VERTEX`；`pls_psinput.hlsli`（现代）/`pls_psinput_gl.hlsli`（GL，**成员名相同**、语义索引保持 GL 既有分配）→ **GL 端 shader 零改动**；`emissive` 用 `nointerpolation`（DG 转换器 → GLSL `flat`）。

**验收**：三场景四端（t=0/4）PASS；**GL 端与 F.2b 归档产物逐位相同**（三场景 PNG MD5 一致）；ctest 3/3 → 数据见 `docs/verification/backends_diff.md`

**观察项**：现代三端输出与 F.2b 归档 PNG 哈希 DIFF（现代三端之间仍 max=0），记为观察项 → 残余候选见 `docs/verification/backends_diff.md`

**边界**：❌ T1 契约 shader；❌ T2a/T2b；❌ P1 单文件拆分；❌ 契约扩展

---

## [v4 F.4b-1] 单文件双入口（P1）/ Single-File Dual-Entry Shaders

**日期**：2026-09-11 ｜ **影响**：一份 shader 写 VS+PS，由 PLS 按 pragma 切分下发。

**变更**
- `load_shader_program(file, platform)`：展开 include 后按 `#pragma vertex` / `#pragma fragment` 切为**公共区 + 各自段**，丢掉 pragma 行，两侧分别过契约校验；`#pragma vertex` 必须在前，缺一即报错。
- `resources/shaders/record.hlsl`（新）：现代端单文件双入口 —— **该文件即外部 shader 的书写样板**。
- 删除旧 `record_vs.hlsl` / `record_ps.hlsl`；同步更新注释指向。

**意义**：VS 编译单元不含 PS 的资源声明（反之亦然），避免后端对"另一 stage 资源"的容忍度差异 —— 这也是 §8.5「DG 转换器不支持条件编译」的**最终解法**（切分责任移到 PLS 侧）。

**验收**：三场景四端 PASS，且 **12/12 端 PNG 与改造前逐位相同** → 切开**逐位无损**；ctest 3/3

**边界**：❌ T2a/T2b 外源接入；❌ 用户文件校验提示优化

---

## [v4 F.4b-2] 外源 shader 接入开放（T2a）/ External Shader Intake (T2a)

**日期**：2026-09-11 ｜ **影响**：材质级自定义 PS（VS 由 PLS 固定提供）在现代三端渲染；**GL 端显式拒绝**并回退内置。

**四个拍板点**：① 挂载粒度 = **材质级**；② 引用形式 = **文件名（相对 `shaders/`）**；③ 首期上限 = 契约现有「2 纹理 + 5 个 per-draw 值」；④ GL 首期不支持（走 T1 契约轨）。

**变更**
- `Material::shader`（文件名，空 = 内置；同步拷贝构造与 `compare`，首期**不参与** `read/write` 序列化）；`material_util::shader_name()`。
- `shader_loader`：`#include` **优先相对 includer 目录**（失败回退 `shaders/` 搜索路径）→ 支持用户 shader 放子目录 include 同级文件。
- `modern_pipeline`：抽出 `create_pso()`（内置/用户同构）+ `pso_for(file, create_if_missing)`（用户 PS 经 `load_shader` + 校验，**VS 复用内置**）；**SRB 缓存键含 PSO**。
- `modern_path`：预热每个 (path, item) 的 PSO + SRB；`draw_item` 按材质解析 PSO，**仅在变化时** `SetPipelineState`（`current_pso` 每录制路径各自维护）。
- `gl_compat_path::reject_custom_shaders()`：带 `Material::shader` 的几何按 shader 名**各告警一次**并回退内置（**显式拒绝**，非"碰巧没实现"）。
- 样例 `user/example_ps.hlsl` + `user/common.hlsli`；`scene_diff --scene custom`。

**用户 shader 契约（T2a）**：只写 PS；入口固定 `main`；必须声明 `LightParams` + 四个纹理/采样器（**未使用也要声明**）；**不得**声明 `DrawItem`；SM ≤ 5.1；**仅现代三端** → 详见 `docs/verification/backends_diff.md`

**验收**：`custom` 现代三端 max=0；四端**预期 FAIL**（GL↔VK 7.4567%，两种不同着色）；ctest 3/3

**边界**：❌ T1；❌ T2b；❌ 契约扩展；❌ shader 热重载；❌ `Material::shader` 场景序列化

**详见**：两条踩坑（空子区间 worker 不设 PSO → 空 command list 提交崩溃；「声明未使用」资源被剔除 → SRB 失败 → 整批静默跳过造成**假 PASS**）→ `gl_backend.md` §8.11 第 5/6 条

---

## [v4 F.3] 槽位通道（多块）+ per-draw 参数带宽 / Slot Channel & Per-Draw Bandwidth

**日期**：2026-09-11 ｜ **影响**：解除单块 256 draw 上限（D3D11 CB 64KB 硬顶），per-draw 容量升级为按需增长。

**变更**
- `draw_item.h`：`k_draw_item_slots_per_block (256)` × `k_draw_item_max_blocks (64)` = **16384 draw/路径**；帧内第 i 个 draw 落 块 `i/256`、槽 `i%256`。
- `modern_pipeline`：`ensure_slot_blocks()`（**主线程**按帧 draw 数补齐，块 0 由 `create()` 建）；`write_slot_block()` 按块一次 `Map(DISCARD)`；`set_draw_item_offset()` 跨块重绑、块内只改偏移；`begin_frame_slot_binding()` + **每路径**绑定备忘。
- `modern_path`：单线程与并行**逐块**「先写块 → 再录该块的 draw」；容量超限**截断并报错一次**；并行路径末尾对**每个 deferred context** 各调 `FinishFrame`。
- `render_engine`：离屏路径补 `FinishFrame()`；Vulkan `DynamicHeapSize` 按最坏用量显式设定（D3D12 无该成员）。
- `scene_diff`：`--scene grid --grid N`（默认 40×40 = 1600 draw）、`--repeat N`、`--min-content PCT`（空画面门禁）。

**验收**：回归与 `grid 17/40/129`（跨块 / 超限截断）全 PASS → 数据见 `docs/verification/backends_diff.md`
**吞吐**：单线程 ≈10.8 µs/draw（D3D12）/13.7 µs（VK）；4 worker ≈4.0/4.6 µs（2.7~3.0×）→ `docs/verification/perf_slot_channel.md`

**边界**：❌ 无界容量（仍 16384 硬顶）；❌ GL 端槽位通道（GL 仍走顶点折入）；❌ 按 PSO/材质重排 draw

**详见**：三条踩坑（工具"空画面假 PASS"→ 加内容占比门禁；**逐 draw 重绑代价 17.3→33.2ms 翻倍**；离屏不 Present 则动态堆不回收 + 每 deferred context 各自 `FinishFrame`）→ `gl_backend.md` §8.9

---

## [v4 F.4b-3] 外源 shader 接入：T2b（完整 VS + PS）/ External Shader Track T2b

**日期**：2026-09-11 ｜ **影响**：外部 shader 可写完整 VS+PS，且**不新增 API 字段**。

**接入设计（关键）**：T2a / T2b 共用**同一个** `Material::shader`，由**文件自身形态**自动分轨 —— 有 `#pragma vertex`+`#pragma fragment` = T2b（用户 VS + 用户 PS，两侧各自校验）；仅 `#pragma fragment` 或无 pragma = T2a（内置 VS）；只写 `#pragma vertex` = 错误（材质必须有像素阶段）。分轨表见 `docs/verification/backends_diff.md`。

**变更**
- `shader_loader`：`load_shader_program` 由"必须双 pragma"放宽为**三形态**，新增 `has_vertex`/`has_fragment`。
- `modern_pipeline`：`create_pso(vs, ps, name)` 参数化 VS；`pso_for` 按 `has_vertex` 选用户或内置 VS；**新增轨道日志**。
- `resources/shaders/user/example_vsps.hlsl`（T2b 权威样例：确定性正弦形变 + 半兰伯特 + 自发光偏置）；`scene_diff --scene customvs`。
- GL 端拒收提示措辞同步为 "T2 a/b"（行为不变）。

**验收**：`customvs` × 现代三端（t=0/4）PASS（max=0，内容占比 8.71%）；**A/B 证明用户 VS 生效**（形变幅度 0.22→0.00 → MD5 改变、content 8.71%→8.66%，复原后逐位回到基线）；回归四场景 × t=0/4 与 F.3 逐项一致；ctest 3/3 → 明细见 `docs/verification/backends_diff.md`

**边界**：❌ T1 契约轨；❌ 契约扩展；❌ T2 在 GL 端生效；❌ 热重载；❌ 场景序列化

**详见**：两条踩坑（改 shader 不重建 → A/B **假阴性**；"渲染成功/PASS" **不能**证明轨道生效——拒绝后是回退内置）→ `gl_backend.md` §8.11 第 18/19 条

---

## [v4 F.4b-4] T1 契约轨（`pls_*()` ABI）：一份 HLSL 四端通用 / Contract-Track T1 (Four-Backend Single Source)

**日期**：2026-09-11 ｜ **影响**：**一份用户 HLSL 在 VK / D3D11 / D3D12 / GL 四端跑出同一效果**（T1 是唯一能让 GL 吃到同一份用户源的方式）。

**接入形态（不新增 API）**：与 T2 共用 `Material::shader`，**轨道由文件自身判定**（用户源 include 了 `pls_abi.hlsli` → T1）：

```hlsl
#include "pls_abi.hlsli"                       // 用户唯一 include（GL 平台重定向到 GL 实现）
float4 pls_material(PlsFragmentIn f) { ... }   // 用户唯一要写的东西（不写 main、不声明资源）
```

**变更**
- 契约真源加 T1 常量（ABI include + GL 重定向 / 两端包装源名 / `k_material_entry` / 禁用成员名 / 可调用函数白名单）。
- 加载器 T1 形态：**轨道判据取用户源原文（include 展开前）**；`forbidden` 与函数白名单查**用户源原文**，`required` 查**用户源 + ABI 头 + 包装源**拼装结果。
- 4 个新文件：`pls_abi.hlsli` / `pls_abi_gl.hlsli` / `pls_ps_modern.hlsl` / `pls_ps_gl.hlsl`。
- 现代端 `pso_for` 零改动支持；GL 端 `ScenePipeline` 存内置 VS + **PSO 模板**（数组改 `static`）+ `t1_pso_for()` **只替换 PS**；`GlCompatPath` 换 `resolve_material_psos` 并**按材质切 PSO**（T2 在 GL 仍拒绝）。
- 样例 `user/t1_replica.hlsl`（逐式复刻内置）；`scene_diff --scene t1`（**含阶段③同一次运行内双材质对照**）/ `--scene t1base` / `--shader <file>`。

**验收**：现代三端 max=0；**T1 复刻 vs 内置逐位一致（`[replica] builtin vs t1: max=0` × 4 端）**；GL(T1) vs VK(T1) **max=1 / 0.0000%**；两条负例精确拦截；回归与 F.3 逐项一致；ctest 3/3 → 明细见 `docs/verification/backends_diff.md`

**边界**：❌ T1-P3（用户自定义 `pls_vertex()`——两端顶点输入语义基数不同）；❌ T1-P4 契约扩展；❌ 热重载；❌ GL 端 T2

**详见**：三条踩坑（GL 的 PSO 模板要求契约常量数组 `static`；`UseCombinedTextureSamplers` 两端相反；**轨道判据必须在 include 展开前**否则误判合法输入）→ `gl_backend.md` §8.11 第 15/16/17 条、`docs/planning/t1_contract_abi.md`

---

## [工程结构] 验证工具独立为 `tools/` / Verification Tools Split Out of `examples/`

**日期**：2026-09-11 ｜ **影响**：质量保障资产（对拍回归 / 基准 / 排障）与面向使用方的演示分家。

**变更**
- 新建 `tools/`（与 `examples/` / `tests/` / `pls_data_bridge/` 平级）：迁入 `scene_diff` / `material_diff` / `mt_stress` / `gl_minimal`；`examples/` 只留 4 个演示（`viewer` / `checker_texture` / `data_bridge_demo` / `model_viewer`）。
- `pls_deploy_shaders()` 由 `examples/CMakeLists.txt` **上提到顶层**（两目录共用），shader 源目录收敛为可覆盖的 `PLS_SHADER_SOURCE_DIR`；新增 **`PLS_BUILD_TOOLS`**（默认 ON）。
- **抽取预留**：`tools/CMakeLists.txt` 不引用 `${CMAKE_SOURCE_DIR}`（一律 `CMAKE_CURRENT_SOURCE_DIR` / `PLS_SHADER_SOURCE_DIR`），链接一律 `pls::pls`。

**理由**：`examples/` 将来独立成工程（对齐 `vsgExamples`），而门禁工具必须随库留仓（依赖 `pls_data_bridge` 与 shader 契约资产）。

**验收**：9 个 exe + `plsd.dll` 全产出；资产部署正常；`--scene t1` 四端对拍与搬迁前逐项一致；ctest 3/3 ✅

**边界**：❌ CTest 用例注册与负例 fixture（下一步）；❌ `examples/` 真正迁出

**决策**：`docs/decisions/decisions.md` D79；工具形态 `roadmap_v4.md` §3 MD4

---

## [v4 基建] pls 包导出：`find_package(pls)` / Library Package Export

**日期**：2026-09-11 ｜ **影响**：`pls` 具备库的发布能力（外部工程以 install 产物为唯一依赖消费）。

**变更**
- `src/CMakeLists.txt`：`install(TARGETS pls EXPORT plsTargets)` + `install(EXPORT ... NAMESPACE pls::)` + `configure_package_config_file` / `write_basic_package_version_file`；新增模板 `cmake/pls-config.cmake.in`。
- 修正两处 `${CMAKE_SOURCE_DIR}`（`target_include_directories` 与 `install(DIRECTORY)`——该写法假定 pls 是顶层工程）→ `$<BUILD_INTERFACE:>` / `$<INSTALL_INTERFACE:>`。
- shader 契约资产随库安装到 `share/pls/shaders`，配置包暴露 **`pls_SHADER_DIR`**。
- `pls.dll` 运行期依赖自包含（vcpkg `glfw3` 是 **DLL**，缺则**加载期** `0xC0000135`，**无可读报错**）。

**验收**：试抽探针（install 产物唯一依赖、**不接 vcpkg**）编译/链接/运行三关全通（`pls_DIR`/`pls_VERSION=0.1.0`/`pls_SHADER_DIR` 解析、13 个 shader 文件就位）✅

**详见**：两条坑（消费方必带 `/utf-8`——UTF-8 CJK 字节可能被解出末尾 `\` 造成**行连接**吞代码；`$<TARGET_RUNTIME_DLLS:>` **不递归**，只给直接链接的 DLL）→ `docs/decisions/backlog.md` 2026-09-11 条

---

## [v4 基建] pls_data_bridge 包导出 / data_bridge Package Export

**日期**：2026-09-11 ｜ **影响**：`examples/` 依赖图完整（3 个 target 直接链接它，故它也必须可 `find_package`）。

**变更**
- `install(TARGETS ... EXPORT ... NAMESPACE pls_data_bridge::)` + 头文件安装 + `configure_package_config_file` / `write_basic_package_version_file`；模板 `cmake/pls_data_bridge-config.cmake.in`；公开头目录改 `$<BUILD_INTERFACE>` / `$<INSTALL_INTERFACE>`。
- 配置包内 `find_dependency(pls CONFIG)` + `find_dependency(assimp CONFIG)` —— **必须**（静态库把 PRIVATE 依赖以 `$<LINK_ONLY:...>` 写进导出接口）；stb 无需处理。

**验收**：试抽探针 2（install 产物唯一依赖 + 走 vcpkg manifest）全部解析、编译链接、`write_png` 落盘、`EXIT=0` ✅

**详见**：第 9 条坑（多配置生成器下"未安装配置"→ 生成期 `IMPORTED_IMPLIB not set` 直接失败；修法 = 给导入目标挂 `MAP_IMPORTED_CONFIG_<配置>` **目标属性**，变量方式**实测无效**）→ `docs/decisions/backlog.md` 2026-09-11 条

---

## [v4 F.4 收尾] 用户 shader 落地判据 + scene_diff 接入 CTest / Shader Landing Criterion & GPU Test Group

**日期**：2026-09-11 ｜ **影响**：堵住 F.4b 交付留下的**假绿通道**（用户 shader 被拒后渲染**静默回退内置**：画面照旧"正常"、退出码也成功，机器分辨不了）。

**变更**
- **后端暴露用户 shader 三态**：`pls::UserShaderState`（`NotRequested` / `Active` / `Rejected`）+ `RenderEngine::user_shader_state(name)`；链路 `RenderEngine → RecordTraversal → RenderPath`（新增纯虚）→ `ModernPipeline` / `ScenePipeline`；判据复用**已有**的 `user_psos_` / `t1_psos_` / `rejected_shaders_`，未新造簿记。
- **修一处分类遗漏**：GL 对 T2 的显式拒绝原先直接返回 nullptr、**未记入** `rejected_shaders_` → 三态里只能报"从未请求"；已补记入 refused。
- `scene_diff`：新增 `--expect active|rejected`（默认 active），对**每个参与后端**断言；`SceneSetup.user_shader` 由**场景构建方如实填写**（不在工具里另抄一份映射，避免漂移）。

**验收**：T1 四端 4× `state=active -> OK`；T2a/T2b 现代三端 3× active；两条负例 `rejected -> OK`；**反证：去掉 `--expect rejected` 即 exit 1**（修复前 exit 0）；标准回归 8/8；ctest 18/18 ✅

**续：`scene_diff` 接入 CTest（`gpu` 组）**：注册在 `tools/CMakeLists.txt`（跑的是集成门禁，与 `tests/` 单测是两类东西）；`enable_testing()` 上提到源码根；**15 条用例**（T1/t1_mt、T2a/T2b、2 条负例、GL 拒 T2 用 `WILL_FAIL`、4 场景 × t0/4）+ fixture 入库 `tools/scene_diff/fixtures/`（**刻意不放进** `resources/shaders/`——那是随库安装的契约资产）。跑法：`ctest -L gpu` / `-LE gpu`。

**详见**：`docs/decisions/decisions.md` D81、`docs/verification/README.md`

---

## [v4 F.4 收尾] 自定义 uniform 验证实例（R4 实测）/ Custom Uniform Verification Instance

**日期**：2026-09-11 ｜ **性质**：**验证实例，非需求驱动**（把 `t1_contract_abi.md` §8 R4 的风险从"试算估计"变成实测数字）。**D82 结论不变**（ABI core 冻结、扩展走 T2 自声明）——本实例是**一次**为取得成本数据而做的扩展。

**结论（成本高度不对称）**：一个 per-draw 标量的成本 ≈ **19 个文件 + GL 端 +25% 顶点带宽**（现代端近零）。

**验收（A/B 双向）**：A 非恒等参数四端均改变画面；**B 默认恒等逐位精确**（**证据强度锚点**——排除"参数未送达/被读成常量"）；**"默认恒等不扰动"证明整条新管道零扰动**（既有 15 条 GPU 用例一条未改即全绿，17/17）。

**判据边界（诚实标注）**：A 单独**不能**区分「送达」与「读成 0」，B 才是锚点；数值量级篡改不在覆盖内（路径**无算术**，且已逐处核对三处布局与 GL AUTO offset）。对抗审查 HIGH=0，10 条 MEDIUM/LOW 的处置亦记于此。

**全部数字、链路、判据边界与审查处置表 → `docs/verification/uniform_cost.md`**

---

## [调研] DG 资源数组 / descriptor indexing 支持度实测（关闭「bindless 后置」未决项）

**日期**：2026-09-11 ｜ **影响**：关闭 `roadmap_v4.md` §3 **MD2**「bindless 后置（DG 支持度再评估）」，`D82` 无需修改。

**做法**：新增独立探针 `tools/dg_array_probe/`（不经 pls 封装、直链 DG 四后端）；5 个量级（L0 单纹理**对照** / L1 定长数组 + 均匀索引 / L2 逐像素索引 / L2n + `NonUniformResourceIndex` / L3 运行时尺寸无界数组），判据是"**采到了正确元素**"而非"没崩"。

**结论**：**bindless / 资源数组路线四端均不成立** —— L3「运行时尺寸数组」四端全灭（D3D11/GL 无能力；D3D12/VK 有能力但 SRB 建不出来）；**D3D12 是唯一支持 `NonUniformResourceIndex` 的后端**；**Vulkan 默认关闭**该能力（DG 只在 `EngineVkCreateInfo::Features` 里看到才启用 `VK_EXT_descriptor_indexing`——读源码极易看漏）；**GL 仅支持静态定长数组 + 均匀索引**。→ viable 方向是 **`Texture2DArray` + slice**（即 GL 端既有做法）或多 SRB。

**证据与失败原文 → `docs/verification/dg_resource_arrays.md`**；另把实测表固化为 **5 条能力断言**（`ctest -R dgarrays`，全量 **25/25**）——将来 DG 升级或后端行为变化会**主动报警**。

**遗留**：D3D12/VK 的 L3 卡在 `CreateShaderResourceBinding`，未查明是 DG 用法还是限制（**不影响结论**：D3D11/GL 已出局）；未覆盖 `Texture2DArray` + 动态 slice 替代路线。

---

## [里程碑 F 收官] 后端策略分叉全部完成

**日期**：2026-09-11 ｜ **影响**：v4 主目标达成——取消 DG OpenGL 后端对全后端架构的"否决权"。

**完成清单**：F.0 验收口径 / F.1 对拍基建 / F.2 后端分叉（F.2a + F.2b）/ F.3 槽位通道 / F.4a 契约基础设施 / F.4b-1 单文件双入口 / F.4b-2 T2a / F.4b-3 T2b / **F.4b-4 T1 契约轨（四端通用）** / F.4 收尾项。

**F.4 收尾三项处置**
- ✅ ① `scene_diff` 单次运行双材质对照 —— 作为 T1-P1 前置落地（`--scene t1` 阶段③，`--expect-replica` 复用）；
- ⛔ ② T1-P4 契约扩展 —— 收敛关闭（**D82**）：额外纹理不做 / ABI core 冻结 / 扩展走 T2 自声明轨（其中"bindless 后置"的唯一悬空线由上方调研实测关闭）；
- ⛔ ③ shader 热重载 —— **正式关闭**（**D83**）：评估判定**当前无用**（改 shader 重跑一条 `scene_diff` 只需数秒，而热重载要付"监听文件 + 重走 `load_shader` + 重建 PSO/SRB + 四端 PSO 缓存失效"的代价），保留触发条件。

**下一里程碑 = 四库拆分**（**D80**）：`pls`（总集）以 FetchContent 链接 `pls_scenegraph` + `pls_examples` + `pls_data_bridge`，四库在 GitHub 建库开源 —— **本期不做实现**。

**状态**：全量 `ctest` **25/25** ✓；无新增 lint。详见 `docs/planning/roadmap_v4.md` §2.2 / §4。

---

## [v4 收官补齐] `Material::double_sided` 落地（剔除模式成为 PSO 状态）

**日期**：2026-09-12 ｜ **影响**：补齐 v4 §1 承接清单里**唯一未兑现**的一项（v3 E.3 写着"随 F.2 落地"，实际只落了 emissive 与 `Material.sampler`）。

**变更**
- `backend/material_util.h`：新增 `double_sided(geometry)` —— 有 material 取字段；**无 material 返回 `true`（双面）**作为**安全默认**（保持既有行为，避免无材质几何突然消失）。
- 两条路径各**两份内置 PSO**（0 = 单面/背面剔除、1 = 双面/不剔除）；用户 shader 的 PSO 缓存键加"是否双面"维度 → `(shader, double_sided)`。**SRB 键已含 PSO 指针 → 无需额外改**。
- **`FrontCounterClockwise` 首次显式设定为 `True`**（依据 glTF 2.0「正面三角形绕序为逆时针」）：D3D 默认 `False`、GL 默认逆时针 → 不显式设置则**两端"正面"定义相反**（此前该字段**全仓 0 命中**）。
- GL 端 `t1_psos_`（per-geometry 缓存）失效判定扩为"shader 名 **或剔除模式**变化"。

**验收（判据不止一条——"画面没变"同时是"剔除没生效"的表现，故必须反证）**
- `ctest` 全量 **25/25**；`--scene t1` 与基线**逐位相同**（四端一致；`[replica] builtin vs t1: max=0` ×4）→ 零扰动；
- **反证 A**（无条件下剔除正面）：画面**改变**（vk 89.83 vs 基线 90.69）→ **剔除确实到达 GPU**（判据非空转，**现代端**）；
- **反证 B**（反转三元 `false→NONE`）：画面**不变** → 盒体确实取 `false` 分支（`double_sided()` 解析正确）；
- **分支覆盖**：程序化盒体 = 单面剔除 / ToyCar（glTF `doubleSided:true`）= 双面不剔除 → 两条分支均被现有场景覆盖。

> ⚠️ **GL 端补充实测（同日）**：同一反证在 **GL** 上**不改变画面**（与基线逐位相同）→ **DG 的 GL 后端
> 不应用 PSO 的 `CullMode`** ⇒ GL 端 `double_sided` 的变体**被创建但无视觉效果**（GL 行为等价于始终
> 双面 = **零回归**，也拿不到剔除收益）。**不是"OpenGL 不支持剔除"——是 DG 的 GL 后端没把它映射下去。**
> 详见 `docs/troubleshooting/gl_backend.md` **§8.10**。

**结论**：闭合实体被剔除的背面本就不可见 → **"零扰动"是剔除正确的表现**，而非没生效。至此 **v4 全部条件闭合**（§1 承接清单最后一项已补齐）。

**详见**：`docs/planning/roadmap_v4.md` §4 第 6/7 条、`docs/reference/shader_contract.md` §2.6、`docs/decisions/backlog.md` 2026-09-12 条（逐 draw 管线状态四端能力边界）
