# PLS 路线图 v2：架构纠正 + 里程碑 B/C/D

> 本路线图接续 v1（`docs/roadmap.md`，里程碑 A M0~M5，**已全部完成并存档**）。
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

> VSG 1.1 中 Image/Sampler 经 `DescriptorImage` 绑定，渲染时后端据此建 DG `ITexture`。PLS 本阶段由 `backend` 在 `RecordTraversal` 中消费这两个纯数据对象建 DG 资源（详见 5.4），`DescriptorImage` 视需要再引入。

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

以下均来自 `docs/roadmap.md`（v1）明确标注，v2 逐项继承并标注去向。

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
| `Geometry` compare / read/write 序列化 | geometry.h 注释 | 搁置（依赖 io 域与容器工具） |

### 3.3 明确不做（v2 维持或新增）

| 条目 | 说明 |
|------|------|
| 触摸 / 惯性 throw / 视点动画 | VSG Trackball 裁剪项（与 v1 一致，新增） |
| 多窗口下每窗口独立 Trackball | B 先挂单窗，multi_backend 延后 |
| MTL 材质 / `vn` 法线 | obj 先不光照，法线留光照里程碑 |
| `stb_image` 加载真实图片 | C 用程序化棋盘格；真实图片 D 后按需引入 |
| 纹理过滤/各向异性/纹理阵列 | 采样参数只留最简集合 |
| 独立 `threading` 域 | 维持不做 |

---

## 4. 里程碑 B：相机交互（鼠标轨道 + 键盘漫游）

**目标**：Trackball 操纵器（参考 `vsg::Trackball`）接管相机，鼠标 + 键盘控制查看场景。

### 4.1 步骤

| # | 步骤 | 域 | 内容 | 依赖 |
|---|------|----|------|------|
| B1 | 事件接入 | app | `Window` 加 GLFW 回调（button/motion/scroll/key）→ 内部事件结构；提供事件注册/回调列表 | 无 |
| B2 | `ViewMatrix` / `LookAt` | app | `app/view_matrix.h`：`ViewMatrix` 抽象（`mat4 transform()`）；`LookAt : Inherit<ViewMatrix, LookAt>`，公有 `vec3 eye/center/up`，构造时正交化 up；`transform()` 复用 `maths::lookAt` | 无 |
| B3 | `Trackball` | app | 鼠标：左键 rotate（轨迹球坐标叉积求轴 + asin 求角）、中键 pan（沿视线移动 eye+center）、右键/滚轮 zoom（改 eye-center 距离）；键盘：平移 `a/d/e/q/w/s`、旋转 `j/l/i/k/u/o`、视点键（空格回预设）；支持 `viewpoint` 预设 | B1 |
| B4 | Camera 集成 | app | `Camera` 改持 `ref_ptr<ViewMatrix> view_matrix_`（替代裸 mat4）；`set_look_at` 改为创建 LookAt；Trackball 与 Camera 共享同一 LookAt 实例 | B2 |
| B5 | Viewer 挂载 | app | `Viewer` 帧循环把事件喂给 Trackball（`advance` 阶段）；`examples/viewer` 与 `examples/multi_backend` 挂上 Trackball | B1/B3/B4 |

### 4.2 验收

- 左键拖拽旋转、中键平移、滚轮缩放两个彩色三角形，无漂移；
- WASD/QE 平移、JKIL/UO 旋转、空格回视点正常；
- `Camera::view_matrix_` 经 `LookAt::transform()` 动态更新，渲染正确。

---

## 5. 里程碑 C：纹理系统（贴图盒子）

**目标**：Geometry 重构为 VSG 式分离数组 + `state` 域纹理纯数据 + backend 纹理管线，渲染贴图盒子。

### 5.1 步骤

| # | 步骤 | 域 | 内容 | 依赖 |
|---|------|----|------|------|
| C1 | Geometry 重构 | nodes | `Geometry` 拆为分离数组：`vertex_array`（vec3）、`tex_coord_array`（vec2）、`color_array`（vec3，兼容现有彩色示例）、`indices`；`Vertex` struct 删除；`assign` 相应调整 | 无 |
| C2 | `state` 域 | state | `Image`（像素 `Data` + 宽高/格式）、`Sampler`（过滤/寻址参数），纯数据零依赖 | 无 |
| C3 | 立方体生成器 | maths/nodes | 带 UV 的盒子生成（6 面、每面独立 UV、24 顶点 + 36 索引），复用 `maths::Box` | C1 |
| C4 | backend 拆分 + 纹理管线 | backend | 按 2.3 拆分 `RecordTraversal`；顶点布局改分离数组绑定（UV attribute）；`Image`/`Sampler` → DG `ITexture` + sampler；HLSL shader 加采样；管线绑定 | C1/C2 |
| C5 | 程序化棋盘格 | 示例 | 代码生成棋盘格纹理（零新依赖），验证「顶点 → 纹理 → 采样」端到端 | C2/C4 |

### 5.2 验收

- 贴图盒子纹理方向正确（UV 无翻转/错位），随相机旋转正常（验证 B）；
- 现有彩色三角形示例经重构后仍正常渲染（color_array 路径）。

---

## 6. 里程碑 D：模型加载 + 日志

**目标**：补上 v1 暂缓的 Logger；`pls_data_bridge` 工程落地；obj 模型正确加载渲染。

### 6.1 步骤

| # | 步骤 | 域/工程 | 内容 | 依赖 |
|---|------|---------|------|------|
| D1 | `Logger` | io | 自实现、零依赖（v1 暂缓项补齐）：级别过滤、格式化输出、错误码接口；供 obj 解析报错使用 | 无 |
| D2 | `pls_data_bridge` 骨架 | bridge | `ReaderWriter` 插件式接口 + 扩展名分派（简化 Options）；CMake 独立工程（与 examples 平级），链接 pls + assimp | 无 |
| D3 | obj 解析 | bridge | assimp（`aiMesh` 提取 `v/vt/vn/f` 子集）→ `Geometry` 分离数组（position + uv + indices；`vn` 法线先丢，光照里程碑再接）；顶点去重/索引化 | D1/D2/C1 |
| D4 | 索引缓冲绘制 | backend | 后端 `DrawIndexed`（Geometry 已带 `indices`） | C4 |
| D5 | 示例收口 | 示例 | 加载简单 obj + 贴图，Trackball 控制查看 | B/C/D3 |

### 6.2 验收

- obj 模型正确加载渲染（位置/UV/面正确）；加载失败有日志输出；
- 报错路径走 `Logger`，不静默失败。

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

v1（`docs/roadmap.md`）记录 M0~M5 的目标、验收与边界，**保持原样作为里程碑 A 的历史存档**，不再修改。里程碑 A 的 CHANGELOG 记录见 `CHANGELOG.md`。
