# ASG 架构设计

> 本文档描述 asg 项目的整体架构、分层设计、功能域职责与关键设计决策（ADR）。
> 目录结构、编码规范、构建约定详见 `AGENTS.md`；**现行实现规划**见 `docs/planning/roadmap_v6.md`（质量 / 能力线，`D100`）。
> （`roadmap_v4.md` 已收官 2026-09-12；`roadmap_v5.md` **已条件收官 2026-10-09** —— 其早期"下一里程碑 = 四库拆分
> **D80**"的陈述**已作废**：**G5 拆仓 ⏸ 暂缓**（`D98`，继续单仓管理）。）

---

## 1. 概述

ASG（Agnostic Scene Graph）是一个个人渲染场景图项目，设计上借鉴 VulkanSceneGraph（VSG），但将底层渲染交给 Diligent Engine 以简化跨平台支持。

核心设计目标：

- 场景图是**纯数据结构**，与具体图形 API 解耦。
- 渲染是场景图的**消费者**，通过访问者（visitor）模式遍历场景图并生成绘制命令。
- 分层清晰，编译隔离，核心逻辑可脱离 GPU 独立测试。

**当前阶段（2026-10-09）**：该链路（`asg::Viewer` 开窗 → 场景图 → Camera/MVP → Diligent 渲染）**早已打通** ——
里程碑 A~F 与 v5 主体均已完成（见 `CHANGELOG.md`）；**现行里程碑 = v6「质量 / 能力线」**（`docs/planning/roadmap_v6.md`）。
⚠️ 本行原描述是**里程碑 A 时期的目标**，保留为历史。

---

## 2. 分层架构

asg 是**单库 `asg`（SHARED）+ 功能域划分**：一个 CMake target（工程名 `asg_scene_graph`，导出名 **`asg::scenegraph`**），
内部按功能域组织头文件（`include/asg/<域>/`）与源文件（`src/<域>/`）。

```
┌─────────────────────────────────────────────────────────┐
│  examples（示例 / 应用层）                                  │
├─────────────────────────────────────────────────────────┤
│  asg 单库（SHARED，命名空间统一 asg::）                      │
│                                                         │
│   app       （Viewer/View/Camera/Window/Trackball，对齐 vsg/app）│
│   ui        （事件数据：PointerEvent/KeyEvent 等，header-only） │
│   backend   （Diligent 渲染后端）← 唯一依赖 Diligent 的域      │
│   state     （渲染状态纯数据：Image/Sampler）                  │
│   nodes     （场景图数据：Node/Group/Geometry）               │
│   io        （日志：Logger）                                  │
│   maths     （数学：Vec/Mat/Quat/Transform）                 │
│   core      （基础设施：Object/ref_ptr/Visitor/Allocator）    │
└─────────────────────────────────────────────────────────┘
```

### 依赖规则

| 域 | 依赖 | 职责 |
|----|------|------|
| `core` | 零 | 侵入式引用计数（`Object`/`ref_ptr`）、访问者（`Visitor`/`ConstVisitor`/`Inherit`）、内存（`Allocator`） |
| `maths` | 零 | `Vec2/3/4`、`Mat2/3/4`、`Quat`、`Transform`、几何体（`Box`/`Plane`/`Sphere`） |
| `nodes` | `core` | 场景图节点 `Node`/`Group`/`Geometry`（纯数据，不依赖图形 API） |
| `io` | 零 | 日志 `Logger` |
| `backend` | Diligent（PRIVATE）+ `maths`/`nodes`（数据转换） | `RenderEngine` 封装 DG 设备/交换链/命令 |
| `app` | `backend` 接口 + `nodes` | `Viewer`/`View`/`Camera`/`Window`/`Trackball`/`CloseHandler` |

**关键约束**：

- `core`/`maths`/`nodes`/`state`/`io`/`ui` 六个域**零外部依赖**，不依赖任何图形 API。
- `backend` 是**唯一 include Diligent 头文件的域**，Diligent 以 PRIVATE 方式链接，不泄漏给使用方。
- `app` 域通过 `backend` 接口间接使用 Diligent，不直接碰 DG 头文件。
- **命名空间统一 `asg::`**：域划分只是目录/文件组织方式，不引入 `asg::core`/`asg::maths`/`asg::app` 等子命名空间（与 VSG 一致——VSG 目录分 `vsg/app/` 但命名空间统一 `vsg::`）。

---

## 3. 功能域职责

### 3.1 core（基础设施）

| 组件 | 说明 |
|------|------|
| `Object` | 侵入式引用计数基类，对齐 `vsg::Object` |
| `ref_ptr` | 侵入式智能指针，对齐 `vsg::ref_ptr` |
| `Visitor` / `ConstVisitor` / `Inherit` | 访问者模式基础设施，对齐 `vsg::Visitor` |
| `Allocator` | 可插拔内存分配器接口 + 默认对齐分配实现 |

### 3.2 maths（数学）

| 组件 | 说明 |
|------|------|
| `Vec2/3/4`、`Mat2/3/4` | 向量/矩阵（列主序，兼容 Diligent/Vulkan/OpenGL） |
| `Quat`、`Transform` | 四元数与变换 |
| `Box`、`Plane`、`Sphere` | 几何体 |

### 3.3 nodes（场景图）

| 组件 | 说明 |
|------|------|
| `Node` | 场景图节点基类，对齐 `vsg::Node` |
| `Group` | 拥有子节点的组节点，对齐 `vsg::Group` |
| `Geometry` | 持有顶点数据的叶子节点（分离数组：vertex/texcoord/color + indices + image/sampler 纹理挂载） |

> `nodes` 域已落地：`Node`/`Group`/`Geometry`（分离数组）+ `create_box` 生成器。

### 3.4 io（日志）

| 组件 | 说明 |
|------|------|
| `Logger` | 统一日志入口 |

> `io` 域已落地：`Logger` + 序列化（`Input`/`Output`/ascii/binary/`ObjectFactory`/`ReaderWriter`），io 域 1~9 阶段已完成。

### 3.5 backend（Diligent 渲染后端）

| 组件 | 说明 |
|------|------|
| `RenderEngine` | 持有 Diligent 设备上下文、交换链、即时上下文，渲染入口 |

> 最小化阶段 `RecordTraversal`（场景图遍历 → DG 命令）也落在 `backend` 域（因需触碰 DG 命令缓冲）。

### 3.6 app（应用层）

| 组件 | 说明 |
|------|------|
| `Viewer` | 高层管理器：窗口 + 事件 + 帧循环，不碰底层渲染 API |
| `View` | `Camera` + 子场景的配对单元 |
| `Camera` | 投影 + 视图矩阵 + 视口（持 `ref_ptr<ViewMatrix>`） |
| `Window` / `WindowTraits` | 跨平台窗口抽象 + 创建参数（GLFW 实现） |
| `ViewMatrix` / `LookAt` | 视图矩阵抽象 + LookAt 实现 |
| `Trackball` | 鼠标（旋转/平移/缩放）+ 键盘漫游相机操纵器 |
| `CloseHandler` | Esc 关闭窗口事件处理器 |

---

## 4. 关键设计决策（ADR）

### ADR-001：核心与渲染引擎解耦，Diligent 依赖隔离在 backend 域

- **决策**：场景图逻辑（`core`/`maths`/`nodes`/`io`）不依赖任何图形 API，Diligent 头文件仅出现在 `backend` 域，且以 `PRIVATE` 方式链接。
- **理由**：编译隔离、可测试性、未来可替换渲染后端。
- **状态**：已采纳。

### ADR-002：单库 `asg` + 功能域划分（取代原「三库拆分」）

- **决策**：**一个 CMake target `asg::asg`（SHARED）**，内部按 `core/maths/nodes/io/backend` 功能域组织文件；命名空间统一 `asg::`。
- **理由**：个人项目追求简单，三库拆分（`foundation→graphics→render`）带来的链接边界收益有限，反而增加维护成本；单库 + 域划分足以保证关注点分离与编译隔离。
- **状态**：已采纳（**取代**旧 ADR-002「三库拆分」）。

### ADR-003：DiligentCore 迁出独立构建（取代原「FetchContent 直连」）

- **决策**：DiligentEngine 独立构建。源码在 `F:\03_WORKSPACE\Clion\.github_codes\DiligentEngine\`，**基线 = 官方 master 分支**（`Source_latest`，本地 commit `bf9b8ae`，2026-09-07 构建；此前曾用 v2.5.6 稳定 tag，为排查 GL 后端缺陷于 2026-09 切回 master），独立构建于同层 `BUILD/`，install 产物在顶层 `INSTALL/`（含 `include/DiligentCore|DiligentFX|DiligentTools` 与 `lib/<组件>/<配置>/`）；asg 通过 `src/CMakeLists.txt` 的 `DILIGENT_INSTALL_DIR` 缓存变量引用该 install 产物（PRIVATE），不再下载/编译源码。目前只集成 DiligentCore。
- **理由**：Diligent 编译慢，独立构建可复用，避免每次配置 asg 都重编；GL 缺陷需在 master 复现验证（`troubleshooting/gl_backend.md` §8.3）。
- **状态**：已采纳（**取代**旧 ADR-003「FetchContent + GIT_TAG master」）。版本路径演进见 `decisions.md` D11。

### ADR-004：vcpkg manifest 模式管理第三方依赖

- **决策**：使用 `vcpkg.json` + `CMakePresets.json`，依赖版本入库、可复现。当前依赖：`catch2`（测试）、`glfw3`（窗口，已上移到 asg 库）、`stb`（**库本体**的 glTF 图片编解码，全项目唯一实例化点）、`rapidjson`（io 域 glTF `extras`）。⚠️ 原 `assimp`（`asg_data_bridge` 的模型导入）已随**桥出局**（`decisions.md` **D101** / `CHANGELOG` **C64**，2026-10-12）一并移除。
- **理由**：跨平台一致、依赖声明即文档。
- **状态**：已采纳。

### ADR-005：编码规范对齐 `docs/standards/cpp_project_standard.md`

- **决策**：命名、格式、现代 C++ 特性使用均遵循该规范，`snake_case` 文件/函数/变量、`PascalCase` 类型、中文注释。
- **理由**：第一个个人项目，追求严格一致性，为长期可维护性奠基。
- **状态**：已采纳，历史遗留旧风格正在整改中。

### ADR-006：侵入式引用计数作为规范例外

- **决策**：asg 采用仿 VSG 的 `Object` + `ref_ptr<T>` 侵入式引用计数；裸 `new` 仅出现在 `ref_ptr` 受控构造点，对象引用计数归零时 `delete this`。在 `cpp_project_standard.md` 中为「严禁裸 new」增加例外条款。
- **理由**：侵入式计数避免 `std::shared_ptr` 控制块开销，支持对象池复用、多继承安全、自定义分配器等 VSG 核心特性，是「仿 VSG」目标的关键。
- **状态**：已采纳。

### ADR-007：禁用异常 + 断言/错误码混合错误处理

- **决策**：项目禁用异常；内部不变量用 `assert`，可预见运行时错误（资源/初始化失败）用 `bool` 或 `std::optional<T>` 返回，必须检查所有返回值。
- **理由**：与 Google 风格及 Diligent 接口（多返回 bool/HRESULT）一致，避免异常带来的性能与 ABI 开销。
- **状态**：已采纳。

### ADR-008：命名空间统一 `asg::`，不分子命名空间

- **决策**：功能域仅作为**目录/文件组织方式**，命名空间统一 `asg::`，不引入 `asg::app`/`asg::core` 等子命名空间。即 `asg::Viewer`/`asg::View`/`asg::Camera`/`asg::Window`。
- **理由**：与现有代码一致，也与 VSG 一致（VSG 目录分 `vsg/app/` 但命名空间统一 `vsg::`），避免无意义的嵌套命名空间。
- **状态**：已采纳。

### ADR-009：新增 `app` 域承载 Viewer 体系

- **决策**：新增 `app` 域（`include/asg/app/` + `src/app/`），承载 `Viewer`/`View`/`Camera`/`Window`，对齐 VSG `vsg/app`；`app` 通过 `backend` 接口间接使用 Diligent，不直接碰 DG 头文件。
- **理由**：延续 VSG「窗口与 Viewer 分离」「View = Camera + 子场景」的分层思想，同时守住 ADR-001 的边界（DG 隔离在 backend）。
- **状态**：已采纳（已落地，里程碑 B 实现，见 `docs/planning/archive/roadmap_v2.md`）。

### ADR-010：Diligent 组件采用决策（Core / Tools / FX）

- **背景（易混淆点）**：DiligentCore **仓库内部**就含 `GraphicsEngine*`/`GraphicsTools`/`ShaderTools`/`Archiver` 等模块；而官方 *DiligentTools* 与 *DiligentFX* 是**另外的独立仓库**。asg 当前 install 只接 Core，但已在用 Core 内的 `GraphicsTools`（`MapHelper.hpp`、`GraphicsUtilities.h`）。
- **决策**：
  - 引擎/渲染一切需求优先在 DiligentCore 内满足，不因「想要官方功能」就无差别引入外部仓库；
  - **DiligentTools** 按需摘模块，明确的两条触发路径：① `Imgui`——做控制面板/单窗融合 UI 时引入（用官方实现，不自写）；② `TextureLoader`——改用 DDS/KTX2 压缩纹理、让 DG 生成 mip 链、加载 glTF 内嵌贴图时引入。`AssetLoader`/`NativeApp`/`RenderState*`/`HLSL2GLSLConverter` 不需要（已自持 assimp 桥与窗口）；
  - **DiligentFX** 全部暂缓：`PostProcess`（Bloom/TAA/AA）、`Hydrogent`（光照）、`Radient`（IBL 预滤波）等到「画面质量/光照」里程碑按需摘取；FX 依赖 Tools 的 TextureLoader（如环境图加载），引入顺序天然在 Tools 之后。
- **理由**：遵守「优先成熟库 + 不重复造轮子」但克制依赖面（AGENTS.md §1 第 5/6 条）；多窗口、多线程录制等当前缺失能力都在 Core/应用层，不需要 FX/Tools。
- **状态**：已采纳（2026-09-07 补充留档）。

### ADR-011：后端策略分叉——现代端一等、GL 一等复刻（共享语义 / 分叉提交）

- **背景**：DG 的 OpenGL 后端是 legacy 模拟后端，实测同一 PSO 连续 draw 间的**任何** per-draw 变化都不重放
  （换 SRB/纹理、per-draw uniform 三种机制、inline constants 均失效；master 仍复现、官方无修复预期，见
  `docs/troubleshooting/gl_backend.md` §8.3 / §8.5）。v3 期间为保 GL 画面一致，asg 被迫把世界矩阵、
  材质参数、纹理 slice **全部折进顶点属性**（E3-s-b 回退）——架构被 legacy 后端反向塑造。
- **决策**：**一套渲染语义、两套提交策略**。
  - **共享层（单一实现，不分叉）**：场景遍历与收集（`collect_draw_items`）、材质纯数据语义
    （`state/material.h`）、光照语义（`light_params.h`）、per-draw 内容的**填充逻辑**（`draw_item.h`）；
  - **分叉层（按后端切）**：per-draw 数据如何抵达 shader（现代端 uniform 槽位通道 vs GL 折顶点）、
    纹理组织（独立 mip 纹理 vs 单 `Texture2DArray` + slice）、PSO/SRB 绑定；
  - **现代端（VK / D3D11 / D3D12）为一等公民**：标准 descriptor + per-draw uniform 槽 + 独立 mip 纹理 +
    per-material SRB；**不接受 GL 的能力边界否决现代端架构**；
  - **GL 为一等复刻实现（非 dev-only）**：`-m gl/vk/d3d11/d3d12` 运行期自动切换，不做构建期排除，
    作为**验收对象**参与对拍；GL 端允许走扭曲路径（折入 / 转发 / 包装）复刻同一视觉效果；
  - **验收为双轨**：现代三端共享同一提交路径 → **同源档**（超限像素占比必须为 0）；GL 为独立复刻 →
    与 **VK（基准）** 走**跨实现档**（超限像素占比 ≤ 2%，实测校准）。
- **理由**：把「能否在 legacy 后端表达」从**架构约束**降级为**后端实现细节**——现代端恢复结构健康与性能
  空间（槽位通道、独立 mip、per-material SRB），GL 保留可运行与可验收，但不再反向塑造架构。
- **后果（须接受的代价）**：
  (a) 分叉层每个能力要写两遍（现代 + GL），靠"共享层单一实现 + 双轨对拍"防止漂移；
  (b) GL 能力上限更低（无 mip、`DILIGENT_MAX_LAYOUT_ELEMENTS = 16`、per-draw 容量受折入通道约束），
  跨端对拍**必须分档**、不能逐像素严格；
  (c) 外部 shader 接入必须分轨——T2（a/b）仅覆盖现代三端，**只有 T1 契约轨能四端通用**
  （见 `reference/shader_contract.md` §1 与 `planning/t1_contract_abi.md`）。
- **状态**：已采纳（2026-09-11）。口径见 `docs/planning/roadmap_v4.md` §3 MD1/MD3/MD5/MD6；
  落地为里程碑 F.0~F.4（状态见 `CHANGELOG.md` 与 roadmap 状态列）。

---

> 注：本文件聚焦**架构与决策**；具体实现里程碑、验收标准见 `docs/planning/roadmap_v4.md`（v1~v3 存档见 `docs/planning/archive/roadmap.md` / `roadmap_v2.md` / `roadmap_v3.md`）。
