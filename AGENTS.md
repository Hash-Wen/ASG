# AGENTS.md

本文件是 AI 助手（CodeBuddy、Claude Code 等）协作开发 asg 项目的**唯一入口**。请在任何编码任务开始前完整阅读本文件，并严格遵守其中约定。

---

## 1. 开发准则（代码哲学，优先于一切）

以下是本项目的**顶层行为准则**，统领所有编码决策。来源参考 Vercel 工程师 Marcos Hernanz 的 AI 规则总结，已结合 asg 个人项目语境调整。编写代码时始终以此为准绳：

1. **不保留向后兼容**：本仓库是**全新个人项目，无历史包袱、无外部用户**。过时的接口直接删，不写兼容层、不写 migration、不留 fallback。（⚠️ 若项目将来有真实用户或上生产环境，本条须改为"保持向后兼容"。）

2. **用满足当前需求的最简实现**：不做预防性抽象，不加多此一举的配置层。能少写就少写，能简单就别复杂。避免引入为"将来可能"设计的过度设计。

3. **先跑通最小端到端，再往上加**：系统分层长。先让一个最小的完整链路（如 configure→编译→最小示例）跑起来，再逐步扩展。**绝不为尚未完成的复杂度拆掉当前能跑的东西。**

4. **模块化、关注点分离**：各组件职责单一、边界清晰（对应库内 `core` / `maths` / `nodes` / `state` / `io` / `ui` / `app` / `backend` 八个功能域，见 §4）。

5. **优先成熟的、有人维护的库**：没有明确理由不要自己重写（已用 Diligent Engine 即遵循此条）。

6. **先查已有依赖能做什么，再考虑加新包**：不假设库内没有现成能力。新增依赖前，先确认现有依赖（含 Diligent 自带工具）能否满足。

7. **架构决策往长远做**：不接受"先这样、以后再换"的临时方案；但长远设计要与第 2 条的"最简实现"平衡——**面向现在做简单实现，面向未来做不堵死演进的设计**。

8. **借鉴成熟产品的已验证模式**：遇到同一问题，先看主流成熟产品怎么解决（本项目以 VulkanSceneGraph 为架构参照），用已验证的模式，不从零发明。

> **为什么有这套准则**：这 8 条没有一条在说"少写代码"，但处处都在导向"少写没用的代码"——能不写的不写，能复用的复用，能简单的别复杂。它是防止 AI 过度设计、堆积无用代码的护栏。

---

## 2. 项目定位

ASG（Agnostic Scene Graph）是一个**个人渲染场景图（scene graph）项目**。

- **语言**：C++20
- **架构参考**：[VulkanSceneGraph](https://github.com/vsg-dev/VulkanSceneGraph)（VSG）——侵入式引用计数、`Object`/`ref_ptr`、节点树、状态集、访问者（visitor）等设计
- **渲染后端**：[Diligent Engine](https://github.com/DiligentGraphics/DiligentEngine)（跨平台；**当前接入 D3D12 / Vulkan / OpenGL / WebGPU 四端** —— D3D11 已于 2026-11-23 移除，WebGPU 于 2026-11-24 接入）
- **构建系统**：CMake + vcpkg（manifest 模式）
- **这是用户的第一个个人项目，追求严格的一致性与工程规范。**
- **当前阶段**：里程碑 B/C/D/E（渲染演进：多线程录制 / HLSL 资源外置 / 材质 / 光照）与 ST 场景变换均已完成（历史归档见 `docs/planning/archive/roadmap_v2.md`、`docs/planning/archive/roadmap_v3.md`）；**v4「GL 与现代化的分离」：F.0 验收口径 / F.1 自动对拍基建 / F.2 后端分叉 / F.3 槽位通道 / F.4a 契约基础设施 / F.4b-1~4（单文件双入口 + T2a/T2b 外源接入 + T1 契约轨四端通用）均已完成**——分叉落地为 `RenderPath`（`GlCompatPath`：attribute 折入 + 双 Texture2DArray；`ModernPath`：per-draw uniform 槽 + 独立 mip 纹理 + per-material SRB + `Material.sampler`），emissive 已两端渲染；`asg_verification/scene_diff` 三场景四端对拍 PASS（同源档逐像素严格 max=0；GL↔VK 跨实现档「超限占比 ≤2%」，实测 ≤1.5%）。`gpu` CTest 组 + 非 GPU 组全绿（**现行规模与运行环境见 `docs/verification/README.md` §6**）。**T1-P4 契约扩展已收敛**（额外纹理**不做** / **ABI core 冻结** / 扩展走 T2 自声明，见 `docs/decisions/decisions.md` **D82**）。**里程碑 F 已全部完成**（F.4 收尾项 ③「shader 热重载」经评估**正式关闭**——当前无用、留触发条件，见 `docs/decisions/decisions.md` **D83**）。**v8 已收官（2026-12-01，`tag v8.1`）**（`docs/planning/roadmap_v8.md`）；**当前里程碑 = v9「产品化 / 开放化」（已排期）**（`docs/planning/roadmap_v9.md`；v7 已收官 2026-10-27，v6「质量 / 能力线」已收官 = `D100`）—— v5「五大目标」**已条件收官**（2026-10-09，活跃剩余 0）——**目标形态已由 D80 的「四库」修订为「五仓 + 总集」**：`asg`（总集）+ `asg_scene_graph` / `asg_data_bridge` / `asg_examples` / **`asg_verification`**（见 **D96**）。**v5 已交付**：V5.0 / V5.1 / V5.2 / V5.3 / V5.4.2 / V5.6 全部完成（`CHANGELOG` C3~C45）；质量 / 能力线 + G3 / G4 / `io`·`nodes` 真迁移**已移交 v6**（`D100`）；**G5 拆仓已暂缓**（`decisions.md` **D98**，2026-10-08）—— **继续单仓管理**：`add_subdirectory` 组装、不上 `FetchContent`；远端 = **GitHub 私库**。⇒ 现行交接见 `docs/planning/roadmap_v6.md`（其 §D = v5 结转账）；v4 收官时遗留的承接清单见 `docs/planning/roadmap_v4.md` §4。里程碑 A（最小可用 Viewer）已完成并存档于 `docs/planning/archive/roadmap.md`。GL 路径分叉已于 v7 `M7` **收敛**（四端共用 `ModernPath`；旧的 texture array + 属性折入路线已作废，见 §5）；全后端收敛单一 HLSL。技术债：Trackball 已按 VSG 原版重写（**C37**），仅剩 ③ 缩放无下限（待拍板）/ ④ 指针捕获（跨平台未验证）⇒ `roadmap_v6.md` §B.3 **V6.12**；`Camera::Viewport` 死代码**已接上**（**C38**）。**v6 `C64`（2026-10-12）「桥出局」后，数据桥已回归（2026-10-20 口径）** —— `asg_data_bridge` 负责 ASG 主线不支持的格式（`.obj` via assimp，递归 `aiNode` 聚合多材质部分为 `Mesh`，`D110`）；图像解码走主线 `asg::read_image_file`。详见 `CHANGELOG` **C64** 与 `docs/decisions/backlog.md`「2026-10-12：数据桥已摘除」「2026-10-20：数据桥回归」。

---

## 3. 目录结构

```
asg_project/                    # 总集工作副本（五仓以**目录**形态共存；**单仓管理**：G5 拆仓 ⏸ 暂缓 = `D98`）
├── CMakeLists.txt              # 顶层 CMake（C++20；组装四子仓 + 注册门禁）
├── CMakePresets.json           # 构建预设（VS 2022 x64 + vcpkg toolchain）
├── vcpkg.json                  # 总集 manifest（catch2 / glfw3 / stb / rapidjson）
├── LICENSE · README.md · CHANGELOG.md
├── AGENTS.md                   # 本文件（AI 入口）
├── .clang-format · .editorconfig · .gitattributes
├── asg_scene_graph/            # ★ 库本体仓（下详；自带 CMake/presets/vcpkg.json/包配置/README/LICENSE）
├── asg_data_bridge/            # 数据桥仓 —— ✅ **已回归（2026-10-20 口径）**：负责 ASG 主线不支持的格式（.obj via assimp）
│                               #   （递归 aiNode：多 mesh 节点 → Mesh 聚合多材质部分，D110）；图像解码走主线
├── asg_examples/               # 示例仓（面向使用方演示 API；自带 CMake/presets/vcpkg.json/README/LICENSE —— V5.3.1，2026-10-08）
├── asg_verification/           # ★ **第 5 仓**：质量保障资产（对拍/基准/排障/探针；注册全部 gpu 门禁；**自带 `assets/{ToyCar,FlightHelmet}`**）—— MD1 已定（**D96**）
├── cmake/                      # 总集 CMake 模块（check_changelog / check_coupling /
│                               #   check_doc_links / check_doc_code_refs / consumer_template）
├── .github/                    # CI：workflows/ci.yml（托管 build+install / 自托管 gpu 两层）
│                               #     + vcpkg-overlay/kubazip（端口 SHA512 覆盖，见 §8.1）
└── docs/                       # 文档（按性质物理分类；总入口 = docs/README.md 文档地图）
    ├── README.md               #   文档地图（分类入口，文档增删须回来更新）
    ├── standards/              #   ① 约束：cpp_project_standard.md（通用 C++ 规范）
    ├── decisions/              #   ② 决策：decisions.md（**项目级总账**）、architecture.md（架构 + ADR）、backlog.md（未决）
    ├── planning/               #   ③ 规划：**roadmap_v8.md（现行）** + roadmap_v7（已收官 2026-10-27）/ roadmap_v6（已收官）/ roadmap_v5（已收官）/ capability_plan / target_format_mapping /
    │                           #      gltf_export_modes / repo_readmes / t1_contract_abi / auxiliary_split
    │                           #      + roadmap_v4.md（已收官 2026-09-12）+ archive/（v1~v3 已归档）
    ├── reference/              #   ④ 事实：env_variables.md、shader_contract.md、gltf_support.md（glTF 支持清单）、vsg_migration/（差异档案，冻结）
    ├── troubleshooting/        #   ⑤ 排障：gl_backend.md（GL/DG 后端能力边界与踩坑）
    ├── verification/           #   ⑥ 验证：性能基线 / 对拍基准登记
    └── audit/                  #   ⑦ 审计：core/（core 域 ↔ VSG 逐项对照审计工作区）
```

**库本体（`asg_scene_graph/`）内部**——单库 `asg`（SHARED），命名空间 `asg::`：

```
asg_scene_graph/
├── include/asg/                # 公共头（使用方 #include <asg/...>）
│   ├── export.h                #   统一导出宏 ASG_API
│   ├── core/                   #   基础设施（Object/ref_ptr/Visitor/Allocator…）
│   ├── maths/                  #   数学（vec/mat/quat/transform…）
│   ├── nodes/                  #   场景图（Node/Group/Geometry）
│   ├── state/                  #   渲染状态纯数据（Image/Sampler）
│   ├── io/                     #   日志 + 序列化（Logger、Input/Output、ascii/binary/**JSON** 格式、ObjectFactory）
│   ├── config/                 #   配置机制（`Settings` 可派生上下文 + `Configuration` 原始输入 env/文件/CLI + 块名字表；**D106**）
│   ├── ui/                     #   事件数据（UIEvent/WindowEvent/PointerEvent/KeyEvent/ScrollWheelEvent/FrameEvent）+ Keyboard 按键状态机
│   ├── app/                    #   应用控制（Viewer/View/Camera/Window/Trackball/CloseHandler）
│   └── backend/                #   Diligent 渲染后端（render_engine/record_traversal）
├── src/                        # 源文件（与 include/asg 的域一一对应）
├── resources/shaders/          # shader 契约资产（随库安装到 share/asg/shaders）
├── tests/                      # 单元测试（Catch2 v3，按域/文件分目录；tag 规范见其 README.md）
├── cmake/                      # 包配置模板（asg-config.cmake.in）
└── CMakeLists.txt · CMakePresets.json · vcpkg.json · README.md · LICENSE
    · AGENTS.md                 #   本仓协作约定（编码规范随仓；V5.1.2）
```

---

## 4. 核心库分层与依赖

asg 是**单库 `asg`（SHARED）+ 功能域划分**，命名空间统一为 `asg::`，头文件统一放在 `include/asg/<域>/`，源文件在 `src/<域>/`。**库本体位于 `asg_scene_graph/` 仓**（该仓自带顶层 CMake / presets / `vcpkg.json` / 包配置，已可独立构建；导出目标为 **`asg::scenegraph`**）。

**功能域划分**：

| 域 | 职责 | 外部依赖 |
|----|------|---------|
| `core` | 基础设施：侵入式引用计数（`Object`/`ref_ptr`）、访问者（`Visitor`/`ConstVisitor`/`Inherit`）、内存（`Allocator`）、错误处理值类型（`Status`/`StatusCategory`/`Result`）等 | 零 |
| `maths` | 数学：`Vec2/3/4`、`Mat2/3/4`、`Quat`、`Transform`、几何体（`Box`/`Plane`/`Sphere`）等 | 零 |
| `nodes` | 场景图数据结构：`Node`/`Group`/`Geometry`（分离数组：vertex/texcoord/color + indices + image/sampler 纹理挂载） | 零（纯数据，不依赖图形 API） |
| `state` | 渲染状态纯数据：`Image`/`Sampler`（对齐 VSG `vsg/state`） | 零（纯数据，不依赖图形 API） |
| `io` | 日志 + 序列化：`Logger`（D1 已落地）+ `Input`/`Output` 抽象、`IoOptions`、`ObjectFactory`、`ReaderWriter`、ascii/binary/**JSON** 格式类（**io 域 1~9 阶段已完成** + `C92` 新增 JSON 后端，见 `docs/reference/vsg_migration/08_io_mapping.md`） | 零 |
| `config` | **配置机制**（`decisions.md` **D106**）：`Settings`（可派生上下文：`set<T>` / `find<T>`（**逐键合并**本层→父层）/ `derive`）+ **`Configuration`**（原始输入：env / 文件 / CLI 三层收集 → `build()` 组链）+ 块名字表与编译期把关（`config/block_names.h`）；**零业务字段**，各功能自带**值类型配置块**（如 `state::RenderSettings`） | **仅 `io`**（块的 JSON 编解码走 io 域的 `Input`/`Output`，含 **JSON 后端**）⇒ 单向 `config → io`，`io` 不认识 `config` |
| `ui` | 事件数据：`UIEvent`/`WindowEvent`/`PointerEvent`/`KeyEvent`/`ScrollWheelEvent`/**`FrameEvent`** + **`Keyboard` 按键状态机**（对齐 VSG `vsg/ui`） | 零（`Keyboard` 是 ui 域唯一 .cpp；其余为纯数据 header-only） |
| `app` | 应用控制：`Viewer`/`View`/`Camera`/`Window`/`Trackball`/`CloseHandler`（对齐 VSG `vsg/app`） | 通过 backend 接口间接使用 Diligent |
| `backend` | Diligent 渲染后端：`RenderEngine` 封装 DG 设备/交换链 + `RecordTraversal` 遍历绘制 | Diligent（PRIVATE） |

**关键约束**：

- `core` / `maths` / `nodes` / `state` / `io` / `ui` 六个域**零外部依赖**，不依赖任何图形 API。
- `config` 域**只依赖 `io`**（单向）：`io` 只提供通道（`Input`/`Output`），**不得**认识 `Settings`（否则成环）。
- `backend` 是**唯一 include Diligent 头文件的域**，Diligent 以 PRIVATE 方式链接，不泄漏给使用方。
- `app` 域（对齐 VSG `vsg/app`）承载 `Viewer`/`View`/`Camera`/`Window`/`Trackball`/`CloseHandler`，通过 `backend` 接口间接使用 Diligent（见 `docs/planning/archive/roadmap_v2.md`）。
- **`asg_data_bridge` 工程**（对齐 vsgXchange）：✅ **已回归（2026-10-20 口径）** —— 负责 **ASG 主线不支持的格式**（`.obj` 起步，用 **assimp**）；图像解码仍走主线 `asg::read_image_file`（不重复 stb）。产物与 glTF 读器同构（递归 `aiNode`：单 mesh → `Geometry`、多 mesh → `Mesh` 聚合多材质部分、有子节点 → `Group`，`D110`）。**库 vs 桥的边界判据（`D102`，⚠️ **2026-10-16 修订**）**：看「**本体的 `nodes` / 贴图 / 几何等数据结构与渲染机制能否承载该扩展**」—— **能承载 ⇒ 库本体**（**默认值**，因目标是**全面支持 glTF**：`EXT_texture_webp` / `KHR_texture_basisu` / `KHR_draco_mesh_compression` / `EXT_meshopt_compression` / `EXT_mesh_gpu_instancing` / `EXT_texture_avif`）；**实在承载不了**（需引入本体没有的领域概念 / 运行时求值·交互 / 解析**非 glTF** 格式 —— 如 obj / fbx 这类**多格式解析**）⇒ 才考虑**桥 / assimp / 三方扩展**。「是否注册（Ratified）」「传递依赖脏」**降级为优先级 / 排期依据**。详述 = `docs/decisions/backlog.md`「2026-10-16：glTF 扩展归属判据修订」。
- **`asg_verification` 工程**（**第 5 仓**，`decisions.md` **D96**）：质量保障资产 —— 四端对拍（`scene_diff`）/ 材质区分（`material_diff`）/ 并行基准（`mt_stress`）/ 后端最小验证与排障（`gl_minimal`）/ DG 能力探针（`dg_array_probe` / `ibl_probe`）；**`gpu` 门禁的注册地**；**自带资产** `assets/{ToyCar,FlightHelmet}`（**均为 glTF**；`female02` 已随 `gpu_uv_tiled` 注销而移出，见 `C64`）。**不经 asg 封装、直链 DG 四后端**的那几个目标由 `DILIGENT_INSTALL_DIR` 提供路径。与示例的边界见 `asg_verification/CMakeLists.txt` 头部注释。

---

## 5. 依赖管理约定

- **vcpkg**：manifest 模式（`vcpkg.json`），**vcpkg 根走环境变量 `VCPKG_ROOT`**（机器相关，不入库），由 `CMakePresets.json` 注入 toolchain（`$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake`）。当前依赖：`catch2`（测试）、`glfw3`（窗口，已上移到 asg 库）、`stb`（**库本体**的 glTF 图片编解码，`src/io/image_codec.cpp` —— 全项目唯一实例化点）、**`rapidjson`（io 域 glTF `extras` 的 JSON 桥，D94；header-only / MIT，PUBLIC 但只经 `asg/io/extras.h` 可见）**。另三个 **PRIVATE**、**非 header-only** 的：`draco` + `meshoptimizer`（io 域**几何压缩**扩展 `KHR_draco_mesh_compression` / `EXT_meshopt_compression` 的解码器）、**`libwebp`（io 域图片容器扩展 `EXT_texture_webp` 的编解码器，2026-10-13，`D102`）** —— 三者都要**链接**，运行时 DLL 由 `$<TARGET_RUNTIME_DLLS:asg>` 自动部署；因 `asg` 是 **SHARED**，PRIVATE 依赖**不进** `INTERFACE_LINK_LIBRARIES` ⇒ 导出包**无需** `find_dependency`（与 RapidJSON 这条 PUBLIC 的区别正在此处）。
- **DiligentEngine**：来源由 `ASG_DILIGENT_MODE` 决定（`asg_scene_graph/CMakeLists.txt:39-91`，**不读环境变量**）——
  **`auto`（默认）**：给了 `-DDILIGENT_INSTALL_DIR=<path>` 就用预编译 install 产物，否则源码模式；
  **`source`**：`FetchContent` 拉**公开 fork** `Hash-Wen/DiligentCore`（tag `asg-v1.0`，`GIT_SUBMODULES_RECURSE TRUE`）⇒ clone 即构建、零外部依赖（CI 与陌生人走这条）；
  **`install`**：强制消费 install 产物（未给路径 ⇒ FATAL）。
  **为什么用 fork**（2026-12-03 定）：上游 `ThirdParty/CMakeLists.txt` **无条件** `add_subdirectory(abseil-cpp)`，与 vcpkg 重定义的 `add_library` 冲突（`Target "absl_strings" links to itself`）；fork 把它包进 `if(DILIGENT_BUILD_TESTS)`（abseil 只被 googletest 使用）。详见 fork 的 `ASG_FORK_NOTES.md`。
  ⚠️ 源码模式默认 `ASG_DILIGENT_WEBGPU=ON` 会拉 Dawn 的 **10+ GB** 子模块（首次 configure 15~25 分钟）；只要三端就加 **`-DASG_DILIGENT_WEBGPU=OFF`**（此时 `-m webgpu` 明确报错）。
  **install 布局**（install 模式）：`include/DiligentCore/` 分层头 + `lib/DiligentCore/<配置>/` 静态库；各图形后端独立产出、须逐个显式链接；工厂函数 `GetEngineFactory*`；master 另需显式链接 `volk` / `xxhash` / `nvapi64`。
  **集成现状（2026-11-08 校正）**：**DiligentCore 已集成；DiligentFX 已移除** —— IBL 烘焙改为**自研** `src/backend/ibl_cache.cpp`，不再链接 `DILIGENT_FX_LIB_DIR`；**DiligentTools 未集成**（`D89`「已核前置 ②」明确不需要）。
  - **master 布局注意**（与 v2.5.6 相同）：头文件在 `include/DiligentCore/` 子目录下，include 路径须指到该层级；各图形后端独立产出 `GraphicsEngine{D3D11,D3D12,OpenGL,Vk}_64<d|r>.lib`，需逐个显式链接；工厂函数为 `GetEngineFactory*`。
  - **master 与 v2.5.6 的链接差异**：master 重新单独产出 `volk.lib`/`xxhash.lib`（Vulkan 后端引用），且 D3D11/D3D12 后端引用 `NvAPI_*`（`nvapi64.lib`，由 DG 构建 FetchContent 拉取，已手动复制进 `INSTALL/lib/DiligentCore/{Debug,Release}`）——三者均须显式链接。
  - **GL 后端（v7 `M7` 起已统一，旧结论作废）**：`GlCompatPath` 已删除，**GL 与其余三端共用 `ModernPath`**（独立纹理 + per-material SRB + per-draw 槽）。旧的「DG GL 不重放 per-draw 状态」已被 `dg_gl_replay_probe` 实测推翻（P1~P5：cbuffer offset / 切 PSO / 换纹理 / compute UAV / indirect，四端全 ok；见 `docs/troubleshooting/gl_backend.md` §8.3/§8.5 顶部）。⚠️ 因此旧文档里的 `texture array + 顶点折入` 路线（§8.4）与 `docs/planning/instancing.md`（2026-10-16，M7 之前）的相关结论**只作历史参考**。
- **新增依赖原则**：优先 vcpkg manifest。
- **数据桥工程**（对齐 vsgXchange）：**已摘除（v6 `C64`，2026-10-12）** —— 原依赖 `assimp`（多格式解析）+ `stb`（图片解码）；`assimp` 已从**根 / `asg_examples` / `asg_verification` 三份 manifest** 一并移除，`stb` 保留给库本体。当前模型加载 = 库内原生 `GltfReaderWriter`（**只吃 glTF**）；非 glTF 多格式的重启前置见 `docs/decisions/backlog.md`。

---

## 6. 编码规范（强制执行）

**所有代码必须遵循 `docs/standards/cpp_project_standard.md` 与 `.clang-format`。** 关键要点摘要：

- **命名**：
  - 文件/目录：`snake_case`（`ref_ptr.h`、`texture_manager.cpp`）
  - 函数：`snake_case`（`load_texture`、`get_global_allocator`）
  - 变量/参数：`snake_case`（`vertex_count`）
  - 成员变量：`snake_case_`（后缀 `_`，如 `width_`）
  - 类/结构体/枚举：`PascalCase`（`TextureManager`、`enum class DepthFunc`）
  - 枚举值：`PascalCase`（`DepthFunc::LessEqual`）
  - ⚠️ **特殊个例**：`ref_ptr`（侵入式智能指针）沿用 VSG/市场惯例采用 `snake_case`（`asg::ref_ptr<T>`），**例外于"类型用 PascalCase"**，为保持与 VSG 生态一致。
  - 模板参数：`PascalCase`（`typename T`、`typename ValueType`）
  - 常量/`constexpr`：`snake_case`；宏：`UPPER_CASE`
  - Getter：不加 `get_` 前缀；bool 函数加 `is_`/`has_`/`can_` 前缀
- **格式**：Google 风格 + 4 空格缩进 + `int* ptr`（指针左对齐）+ 120 列 + 大括号 Attach。
- **头文件**：`#pragma once`；include 顺序（对应头文件 → 项目头 → 第三方 → 标准库 → 系统）；禁止头文件 `using namespace`。
- **现代 C++**：RAII、`constexpr`、`noexcept`、`enum class`、`std::optional`、`std::span`、`[[nodiscard]]`、`override`/`final`、`= default`/`= delete`。
- **注释**：**倾向中文**，说明"为什么"而非"是什么"。

> ⚠️ 当前代码库中存在**历史遗留的旧命名风格**（`_camelCase` 成员、`camelCase` 函数、`PascalCase` 文件名），正在按规范逐步整改。**新代码一律遵循上述规范，不得再引入旧风格。**

### 6.1 asg 项目特殊约定（高于通用规范）

以下约定是针对 asg 渲染场景图项目的补充与例外，**优先于 `cpp_project_standard.md` 的通用条款**：

1. **侵入式引用计数是允许的例外**：asg 采用仿 VSG 的 `object` + `ref_ptr<T>` 侵入式引用计数。裸 `new` 仅允许出现在 `ref_ptr` 的受控构造点（如 `ref_ptr<Node>(new Node())` 或工厂函数），对象在引用计数归零时 `delete this`。**禁止在业务逻辑中散落裸 `new`/`delete`**，禁止在侵入式体系外混用 `std::shared_ptr` 管理同一对象。
   - ⚠️ **`cast` 有两个同名入口，所有权不同（实测踩坑，2026-10-10）**：`ref_ptr<T>::cast<U>()` 返回 `ref_ptr<U>`（**持有**，会 `ref()`）；`Object::cast<T>()` 返回**裸指针**且**不增引用计数**（**借用**，对齐 VSG）。`ptr->cast<U>()` 中 `ptr` 是 `ref_ptr` 时，`operator->` 先解出裸指针 ⇒ **调到的是后者**。故**禁止**在临时 `ref_ptr` 上链式转型——`obj->clone(CopyOp{})->cast<Material>()` / `read(path).cast<Group>()`（后者是 `.` 故安全）：临时对象在语句末析构 ⇒ 引用计数归零 ⇒ 拿到的指针立刻悬垂（读字段 = 读已释放内存，**时红时绿**）。正确写法：先**具名** `ref_ptr` 保活，再 `.cast<U>()`。详见 `object.h` 的 `cast` 注释。

2. **错误处理策略**：项目**禁用异常**（与 Google 风格、Diligent 接口一致）。错误处理优先级：
   - 内部不变量/前置条件 → `assert`
   - 可预见的运行时错误（资源加载失败、初始化失败）→ 返回 `Status` / `Result<T>`（`core/status.h` / `core/result.h`，错误处理**值类型体系**，与 Object/ref_ptr 引用计数体系平行；详见 `docs/reference/vsg_migration/01_core_mapping.md`「Status/Result」）
   - 必须检查所有返回值

3. **`noexcept` 分层使用**：
   - `core`/`maths`/`nodes` 的纯数据、数学、引用计数代码 → 激进使用 `noexcept`
   - `backend` 域（涉及 Diligent 调用、资源 I/O）→ 谨慎使用，避免误导

4. **图形资源所有权**：Diligent 资源（`IBuffer`/`ITexture`/`IPipelineState` 等）优先用 Diligent 自带的 `RefCntAutoPtr` 管理，仅封装在 `backend` 域内部；不泄漏到 `core`/`maths`/`nodes`/`io` 等纯数据域。

5. **数学/矩阵约定**：矩阵采用列主序（column-major），与 Diligent/Vulkan/OpenGL 一致；`maths` 域类型不依赖 Diligent 类型，若需互转在 `backend` 域做显式转换。

6. **跨平台与动态库导出（Linux 兼容）**：
   - 单库 `asg` 使用**一个统一导出宏 `ASG_API`**，定义在 `include/asg/export.h`。
   - 导出宏必须**同时兼容 Windows 与 Linux**：Windows 动态库用 `__declspec(dllexport/dllimport)`，Linux/macOS 用 `__attribute__((visibility("default")))`，其他编译器退化为空宏。
   - 构建动态库时由 CMake 定义 `ASG_BUILD_DLL`；使用方定义 `ASG_USE_DLL`；构建静态库时不定义任何导出宏（空宏）。
   - 模板类 / header-only 类型（如 `ref_ptr`、`Vec2/3/4`）**不加导出宏**。
   - 平台相关代码用 `#if defined(_WIN32)` / `#else` 隔离，避免直接引用平台专属头文件到公共接口。

7. **枚举类型选择约定**（对齐 VSG，避免 `enum class` 一刀切）：
   - 纯分类标记（值之间无算术/位运算/字符码互转）→ `enum class`（如 `AllocatorType`、`AllocatorAffinity`、`Backend`、`CoordinateConvention`）。
   - 需算术偏移（连续键码 `KEY_F1 + 偏移`）、位运算（掩码组合 `|`/`&`）、字符码互转（ASCII 映射）、区间比较 → 无作用域 `enum`（对齐 VSG 原版，如 `KeySymbol`、`KeyModifier`、`ButtonMask`）。

---

## 7. 工作约定（针对 AI 助手）

1. **大任务先拆解，后动手**：承接大任务（跨文件、跨域、多步骤的里程碑任务）时，先完成拆解再开写，不直接动手：
   - **评估整体任务**：通读相关文档（`AGENTS.md`、**现行路线图 `docs/planning/roadmap_v6.md`**（质量 / 能力线，`D100`；`roadmap_v5.md` 已条件收官 2026-10-09、`roadmap_v4.md` 已收官 2026-09-12）、涉及域的架构说明），明确任务范围、目标与验收标准；
   - **对齐里程碑**：确认任务归属当前哪个里程碑/步骤（如 B1~B5 / C1~C5 / D1~D5），只做该步，不越界抢跑后续里程碑；
   - **确认整体技术路线**：关键技术决策先与用户对齐（见第 2 条「先确认，后动手」），优先参考 VSG 已验证模式，不临时发明新方案；
   - **拆解任务**：把任务拆成可独立验证的子任务，标清依赖关系（对应路线图「依赖」列）；
   - **划分步骤**：每个子任务写出具体动作（读什么、改什么、怎么验收），形成任务清单后再动手；
   - **分阶段推进**：每阶段只做「读该读的、改该改的」，完成即验证，再进入下一阶段（与第 7 条防死循环策略配合）。
2. **先确认，后动手**：涉及架构、命名、依赖等关键决策时，先向用户确认方案，不要抢跑。
3. **先读规范再写码**：开始任何编码前，先阅读 `docs/standards/cpp_project_standard.md`。
4. **保持一致性**：严格遵循统一风格，不引入个人偏好写法。
5. **中文注释**：新代码注释使用中文。
6. **提交规范**：仅在用户明确要求时提交，完整流程：
   - **提交前**：`git status` 确认改动范围，`git log --oneline -5` 对齐现有提交风格；
   - **提交信息格式**：遵循 conventional commits（如 `[FEAT]:`、`[PERF]:`、`[FIX]:`、`[REFACTOR]:`、`[STYLE]:`、`[TEST]:`、`[DOC]:`），**中文 + 英文双语**书写（如 `[FEAT]: 新增日志模块 / Add logging module`），中英文之间用 ` / ` 分隔，英文首字母大写；
   - ⚠️ **Windows cmd 下禁止 `git commit -m "<中文>"` 直接传参**：中文经 cmd 命令行传递链会被编码破坏，实际存进 git 对象的是乱码字节（终端可能显示正常，但存储是坏的，换 UTF-8 环境即现形）。必须把 message 写入 UTF-8 文件，用 `git commit -F <msg_file>` 提交，绕开命令行传参；
   - **提交后验证**：`git log -1 --format=%s` 检查 message；cmd 终端显示乱码可能是 GBK 代码页显示层的假象，与存储层乱码是两回事，以存储字节为准（`git cat-file commit <hash>`），走 `-F` 流程即可信任；
   - **收尾**：删除临时 msg 文件，`git status` 确认工作区干净。
7. **大任务防死循环（上下文管理）**：执行大任务时，若出现「同一文件被反复读取」「刚读过的内容又要重读」等征兆，说明上下文已接近上限——**立即停止读取循环**，改用替代策略，不得继续无意义地重读：
   - **探索委托子代理**：大范围代码探索交给 `code-explorer` 子代理，只接收其总结回传，不让源码全文进入主对话；
   - **中间结论落盘**：把探索/分析的关键结论写入笔记文件（如 `.codebuddy/notes/`），后续读笔记而非重读源码，将记忆"外置"；
   - **关键约定存 memory**：长期有效的项目事实用 `update_memory` 持久化，避免每次重读长文档；
   - **批量并行读 + 按需精读**：一次调用并行读多个文件；大文件用 `offset`/`limit` 只读目标段落，不整读；
   - **分阶段推进**：任务先拆成明确阶段，每阶段只做「读该读的、改该改的」，不做无目的反复搜索（与第 1 条拆解流程配合）。
8. **临时产物统一收纳 `.ai_scratch/`**：AI 产出、与代码无关的临时文件（验证日志、测试输出、排查痕迹、**git 提交信息临时文件**等）一律写入项目根 `.ai_scratch/`（已加入 `.gitignore` 忽略），**不得散落项目根**。区分两类 AI 产物：
   - **`.ai_scratch/`** → 一次性/可丢弃的临时输出（跑完即可清，但保留排查痕迹）；
   - **`.codebuddy/notes/`** → 需持久化的分析结论/笔记（长期参考）。
9. **VSG 迁移对照约定**（早期要求，迁移类任务适用）：
   - 以本地 VSG 源码为基准逐文件对照（路径由工作区约定给出，**不入本仓**）；
   - **不丢失原版函数**——裁剪须给出明确理由并记录（记入 `docs/reference/vsg_migration/`）；
   - 检查是否牵连 VSG 其他定义类的依赖；
   - 实现体现 C++20 风格，并适配 `docs/standards/cpp_project_standard.md` 与本文件 §6。
10. **批量改写前先确认没有进程持有句柄（2026-09-28 实测，代价最大的一条）**：编辑器 / 索引器 / **AI 面板自身**
    会以"**允许读、拒绝写**"的共享模式持有文件 ⇒ 此时 **改 ✗ / 删 ✗ / 换名 ✗ 全部失败**，报错是
    `ERROR_SHARING_VIOLATION(32)`（"正由另一进程使用"，属性只读/盘类型均已排除）。规矩：
    - **先点名持有者，再动手**：`resmon` → CPU → 展开「关联的句柄」→ 搜文件名 ⇒ 直接看到进程名；
      **不要在同一把锁上反复重试** ✗（实测三次尝试、三套写入通道全被拒）；也**不要**先归罪 `clangd` ✗（它只是索引器，杀掉后 IDE 自启 ≠ 持有者）；
    - **改写脚本要自我保护**：逐文件报告 `changed` / `failed`，占用即**自动回退**到一致状态（样板：`.ai_scratch/finish_family5.bat`）；
      绝不留下"半改"——半改会连锁出一批**假红**用例（实测 9/13 失败，且失败点全指向"新旧名不匹配"）；
    - **判据要区分"占用失败"与"内容未变"**：只看到 `changed = 0` 不能证明成功 ⇒ 必须另查残留（`git grep -a -I`）✓。

11. **一次性脚本的编码与「报错 ≠ 失败」（2026-09-29 实测）**：Windows PowerShell 5.1 的 `powershell -File`
    对**无 BOM** 的 `.ps1` 按**当前 ANSI 代码页**（本机 936）解析 ⇒ 脚本里的**中文字面量必乱码**。
    实测症状：动作（按 ASCII 锚点改写文件）**已正确完成**，却在收尾 `Write-Output ... -f` 处报
    `Error formatting a string: Input string was not in a correct format`，错误信息里的中文显示为 `淇濈暀`
    —— 这是**输出层乱码 + 误报**，不是数据损坏（与 CMake 的 `/utf-8`、MSVC 的 C4819 同源，只是另一个面）。规矩：
    - **AI 生成的一次性脚本（`.ps1` / `.bat`）输出信息一律 ASCII**（英文或标识符即可）；**中文只放数据文件**
      （msg / 清单 / 配置），**不放进脚本字面量** ✓；
    - 一定要在脚本里写中文 ⇒ **给脚本加 UTF-8 BOM**，并把该约束写进脚本头注释；
    - **逻辑锚点只用 ASCII**（`StartsWith` / 正则 key / 路径）⇒ 即使输出层乱码，动作仍**确定**；
    - **报错 ≠ 动作失败**：脚本报错后**必须另查实际产物**（本次 = 查 `CHANGELOG.md` 行数 1598 与备份 1632、
      确认段落标题在不在）—— 与上一条"占用失败 vs 内容未变"同一判据：**只信产物，不信退出码与日志** ✓。

12. **外网下载通道与完整性（2026-10-08 实测）**：本机 shell **无直连外网**（`curl https://github.com/...`
    直接 `Failed to connect ... :443`），而**系统代理只配在 WinINET**
    （`HKCU\Software\Microsoft\Windows\CurrentVersion\Internet Settings` 的 `ProxyServer=127.0.0.1:7890`）
    —— **`curl` 默认不读 WinINET**。规矩：
    - **下载工具 / 资产先试 `Invoke-WebRequest`**（PowerShell 5.1 走 WinINET），或显式 `curl -x <host:port>`；
      两者都失败再按"无网络"处理，**别在同一通道上连试**；
    - **完整性看官方清单，不只看"下到了"**：比对**上游公布的字节数**（本次 win64 zip = **2,320,898 B**）＋
      本地 `Get-FileHash`（SHA256/SHA512 记进 `asg_scene_graph/.tools/gltf_validator/README.md`）——
      "下到了文件" ≠ "下对了文件"；
    - 工具本体**不入库**（`.tools/` 忽略、`*.exe` 全局忽略），**只把说明与锚点入库**。

13. **构建纪律：改了公共头就必须全量构建（2026-10-14 实测教训）**：`include/asg/**` 里的**值类型**
    （如 `RenderSettings`）是**跨 DLL 边界**的 —— 使用方在自己的 TU 里**构造**它、库按**自己的布局**解读！
    只重建库目标（`cmake --build .build --config Debug --target asg`）会让各 exe 停在**旧布局**上，
    运行期按新布局读字段 = **越界读栈垃圾**。**症状极具迷惑性**：exe **静默以退出码 3 结束**
    （MSVC `abort()` 的退出码）、**一条日志都不打**（`abort` 不刷 stdio 缓冲）、Windows 事件日志里
    **没有崩溃记录**、回归网报"大面积失败"而 `--output-on-failure` **什么都打不出来**
    （当日 `gpu` 组 **30/72** 假失败，排查被引向代码）。**规矩**：
    - 改 `include/asg/**`（尤其**增删值类型字段**）之后，一律跑 `cmake --build .build --config Debug`
      （ALL_BUILD ⇒ **全部目标**），再跑门禁；`-C Debug` 的 CTest 之前若不能确定产物是否同步，先全量构建。
    - **判据**：`gpu` 组大面积失败 **+ 无任何错误输出 + 退出码 3** ⇒ **先怀疑构建不一致，再怀疑代码**；
      最快的验证不是读代码，而是**全量重建后重跑**（若立刻全绿即为构建问题）。
    - 根因背景（为什么轻量）：`RenderSettings` 这类值类型由使用方构造，`target_compile_features(asg PUBLIC cxx_std_20)`
      只传播编译器标准、**不会**同步 exe 与 dll 的**结构体布局** —— 这层一致性**没有 CMake 层面的保障**，
      只能靠"改公共头 ⇒ 全量构建"这条人工纪律。

---

## 8. 常用命令

```bash
# 配置（vcpkg manifest 模式，VS 2022 x64）
cmake --preset msvc                       # 日常（不含验证仓）；要跑 gpu 门禁用 msvc-full
cmake --build --preset debug

# 测试（组织/tag/命名规范见 asg_scene_graph/tests/README.md）
# ⚠️ 条数会随用例增删变化：权威源 = docs/verification/README.md §6。
#    2026-12-08 实测（.build-full / Debug）：全量 **167** = 非 GPU **26** + gpu **141**。
ctest --preset debug                      # 全部（非 GPU 26 + gpu 141 = 167；gpu 组 ≈450s 量级）
ctest --preset debug -R asg_core          # 只跑 core 域组
ctest --preset debug -LE gpu              # 跳过 GPU 集成组（只跑单元测试，快）
asg_tests.exe "[core]"                    # 直接跑 exe + Catch2 tag 过滤（bin/<配置>/）

# 安装（产出可分发的库包：include/ + lib/ + bin/ + share/asg/shaders）
cmake --install .build --config Debug      # → <prefix>/（默认 .install，见 CMakePresets）

# 外部工程消费（以 install 产物为唯一依赖，不需要源码树）
#   find_package(asg CONFIG REQUIRED) → asg::scenegraph / asg_SHADER_DIR / asg_RUNTIME_DIR
#   配置：-DCMAKE_PREFIX_PATH=<prefix>；消费方须自带 /utf-8 并拷贝运行期 DLL
#   （完整前置清单见 docs/decisions/backlog.md「examples 独立成工程」）

# 代码格式化（clang-format）
clang-format -i <file>
```

### 8.1 CI（GitHub Actions，2026-12-08 起实跑）

`.github/workflows/ci.yml` 两层，**分层依据 = 有没有 GPU**：

| 层 | Runner | 内容 | 触发 |
|---|---|---|---|
| `build-and-install` | **托管** `windows-2022` | Configure → Build → `cmake --install` → 产物断言 → `ctest -LE gpu -E doc_code_refs` | push / PR / 手动（自动） |
| `gpu-verify` | **自托管** `[self-hosted, windows, x64, gpu]` | `ctest -L gpu -LE perf`（四端逐像素对拍） | **仅 `workflow_dispatch` 且勾 `gpu`** |

要点（都是实测结论，别再踩）：

- **托管 runner 没有 GPU** ⇒ `gpu` 组不上托管 CI（`MD3`）；把 `gpu-verify` 挂在 push 上只会永久 Queued（2026-12-01~08 的 14 次 run 全是 `cancelled`，从未成功）。
- **必须 `windows-2022` 镜像**：`windows-latest`（2026-12）已是 **VS 2026 / v18**，而 vcpkg 构建端口写死 `Visual Studio 17 2022` generator ⇒ `could not find any instance of Visual Studio`。
- **Diligent 走源码模式**：托管 runner 上没有 `DILIGENT_INSTALL_DIR` ⇒ `-DASG_DILIGENT_MODE=source -DASG_DILIGENT_WEBGPU=OFF`（后者必需，否则拉 Dawn 10+ GB）。
- **vcpkg 端口 hash**：baseline 里的 `kubazip` SHA512 与 GitHub 现行归档不符 ⇒ `.github/vcpkg-overlay/kubazip/` 覆盖（若上游修好，删 overlay 与 CI 里的 `-DVCPKG_OVERLAY_PORTS`）。
- **`doc_code_refs` 在 CI 跳过**：该脚本把 Diligent / VSG 外部源码树硬编码成本机绝对路径（`cmake/check_doc_code_refs.cmake:51-59`），托管环境没有这些树 ⇒ 指向 DG 上游源码的引用一律误判悬空。**本地仍跑**，不算假装覆盖。
- 耗时（首次）：Configure ≈20 min + Build ≈16 min，合计 **≈37 min**；`_deps` + `vcpkg_installed` 命中缓存后 **≈10 min**。

---

## 9. 文档维护规则

**权威源分工**（同一信息只在一处维护，其他位置用引用）：

| 信息类型 | 权威源 | 更新时机 |
|---|---|---|
| 行为准则 / 编码约定 | `AGENTS.md` | 低频，慎重 |
| 通用 C++ 规范（参考） | `docs/standards/cpp_project_standard.md` | 低频 |
| 架构决策（ADR） | `docs/decisions/architecture.md` §4 | 决策落定即追加 |
| **项目级决策总账** | `docs/decisions/decisions.md`（D1~**D106** + P 待定） | 决策落定 / 状态演进时 |
| **对外概览**（里程碑 / 能力 / 目标格式 / 依赖） | `README.md`（根） | 每个里程碑结束 + 对外能力或目标格式变更时 |
| 里程碑技术决策（局部编号 MD） | 当前 roadmap §3 | 决策落定即追加 |
| 当前规划 / 里程碑状态 | **`docs/planning/roadmap_v6.md`（现行：质量 / 能力线，`decisions.md` **D100**）** + `docs/planning/roadmap_v5.md`（**已条件收官 2026-10-09**；G5 详案保留为重启原案，`D98`）+ `docs/planning/roadmap_v4.md`（**已收官 2026-09-12**） | 每步完成 |
| 变更流水 / 验收数据 | `CHANGELOG.md` | 每个里程碑 |
| 未决方向 / 想法 | `docs/decisions/backlog.md` | 有想法即记档 |
| 运行期开关 | `docs/reference/env_variables.md` | 新增 / 删除开关时 |
| VSG 迁移差异 | `docs/reference/vsg_migration/`（**冻结**） | 仅当差异决策变化 |
| 后端踩坑 / 能力边界 | `docs/troubleshooting/gl_backend.md` | 新增结论时追加 |
| 验证证据 | `docs/verification/` + 正文 | 验收后 |
| 文档总入口 | `docs/README.md` | 文档增删时 |

**里程碑结束回写清单**（每次里程碑完成，逐项检查）：

1. `docs/decisions/decisions.md`：本周期**新拍板的决策**登记为 D 条；待定项（P）状态更新；被推翻 /
   演进的旧条目加「现状」标注（不改原文）；
2. 当前 roadmap：状态列 ✅ + 验收结果；
3. `CHANGELOG.md`（**每步 ≤30 行**，D84）：变更要点 + 验收一行结论 + 指向权威文档的链接；**性能 / 回归等数据表写进 `docs/verification/`**（踩坑归 `troubleshooting/gl_backend.md`）；
4. `docs/reference/env_variables.md`：新增 / 移除的环境变量；
5. `docs/troubleshooting/gl_backend.md`：新的后端能力边界结论；
6. `docs/verification/README.md`：新增验证证据登记；
7. `docs/reference/vsg_migration/`：仅当与 VSG 的差异决策变化时；
8. 文档增删 / 性质变化 → 更新 `docs/README.md` 文档地图；
9. **`README.md`（根）**：里程碑状态行、**对外能力**（新后端能力 / PBR / IBL 等）、**目标模型格式**与第三方依赖表。
   ⚠️ 本清单此前**漏了本项** ⇒ README 无触发点、结构性过期（2026-09-16 补入）。

**证据留存规则**：

- 需长期引用的验证数据（性能基线、对拍结果）**写进正文**（`CHANGELOG.md` / roadmap 表格）或
  `docs/verification/`，**不得只放 `.ai_scratch/` 并引用**——该目录为临时产物、不入库、随时可清；
- 过程产物（原始日志、中间输出、排查痕迹）放 `.ai_scratch/`，可随时删除。

**工作方式收敛（2026-09-11 复盘定；见 `docs/decisions/decisions.md` **D84**）**：

1. **审查门槛化**——三方对抗审查（`graphics-adversarial-review`）只在**契约层 / 分叉层 / 并发 / 内存**
   这类**不可逆**改动上动用；文案措辞、目录调整、状态行回写**不审**（复盘依据：当日 10 条审查发现里
   4 条是文档措辞，投入产出比差）。审查是**外援**（作者自陈能力边界）→ **慎用 ≠ 不用**，关键在
   **门槛可控**：门槛内用它是**买保险**，门槛外用它是**买安慰**。
2. **记录篇幅收敛**——`CHANGELOG.md` 每步 **≤ 30 行**；实现细节、推演过程、审查记录挪 `docs/`
   （那里本来就有位置）。当"记录"本身需要维护时，它已从资产变成负债。
3. **断言优先于叙述**——能用"将来会**主动报警**的断言"表达的结论，不要只写成文字：**文字会烂，
   断言不会**。样板：`gpu_dgarrays_*`（把一段能力结论固化成 5 条 CTest 断言）。
4. **切分 / 提取必须确定性（2026-09-28 实测，见 `CHANGELOG.md` C15/C16）**——断言里"从文本切出行 / 提取链接"是
   最容易**假绿或假红**的一环，实测三条禁令：
   - **不要用 `list()` 承载正文行**：同一份 CHANGELOG（真实 1533 行）切出 **1530 / 1537** 两种数字 ——
     `;` 会把含分号的行切成两半（+7），`list()` 又会丢项（−3）⇒ 行号与行长全错；
   - **不要用 `file(STRINGS)`**：含 CJK 的文件会被按**非行边界**切分（`cmake/check_coupling.cmake` 头注 ✓）；
   - **不要用 `REGEX MATCHALL "\n"` 数换行**：实测少算（1532 vs 实际 1536 ✗）。
   - 正确样板：`cmake/check_changelog.cmake`（**单遍扫描**，只维护"当前行号 / 最后一个有效行号 / 标题队列"）。
   - 两条硬要求：① 失败报告要打印**实际判过的对象**（样板：`[tried <绝对路径>]` —— C15 就是靠它一眼看穿"目标被串位" ✓）；
     ② 断言要有**与语料无关的自检**（正则/扫描坏了必须 FATAL，不许静默通过 ✓）。
