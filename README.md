# ASG — Agnostic Scene Graph

**ASG** 是一个个人渲染**场景图**（scene graph）项目，C++20 编写。设计上借鉴
[VulkanSceneGraph](https://github.com/vsg-dev/VulkanSceneGraph)（VSG）的架构思想——侵入式引用计数、
`Object`/`ref_ptr`、节点树与状态集——但底层渲染交给
[Diligent Engine](https://github.com/DiligentGraphics/DiligentEngine)，以便跨平台（D3D12 / Vulkan / OpenGL / WebGPU）。

> **命名口径**：品牌写 **`ASG`**（展开 = **Agnostic Scene Graph**）；**代码标识符一律小写 `asg`** ——
> 命名空间 `asg::`（桥 `asg::db::`）、头路径 `<asg/...>`、导出宏 `ASG_API`、包 / 目标
> `asg` / `asg::scenegraph`、选项与环境变量 `ASG_*`。
>
> 历史：本仓原名 `pls`（Please, Let it show），2026-09-24 统一改名为 `asg`；**旧名 `pls` 全局弃用**
>（不保留任何兼容，旧名不再有效果），过程见 [CHANGELOG.md](CHANGELOG.md) 的 C10~C14。

## 仓库构成（五仓形态 · 单仓管理）

**远端**：`Hash-Wen/ASG`（**私库**；公开与否为独立决定）。

本仓是**总集（assembly）**：自身不含库代码，负责组装四个子仓并提供项目文档与门禁。
**拆仓（`roadmap_v5` 的 G5）已决定暂缓**（`decisions.md` **D98**，2026-10-08）—— **继续单仓管理**：五个仓以
**目录**形态共存于同一仓，由 `add_subdirectory` 组装（**不上 `FetchContent`**、不建五仓远端）。子仓化成果
（各自 CMake / presets / `vcpkg.json` / 包配置 / README / LICENSE）**保留为增益**：库仓 / 示例 /
验证仓**均已可独立构建**，库仓可安装并被 `find_package` 消费（数据桥**已回归** —— 负责 `.obj` via assimp，2026-10-20）。**重启条件**：出现第一个外部消费者 /
第二个长期协作者 / 需库仓独立发行。

| 目录 | 角色 | 状态（2026-09-29） |
|---|---|---|
| `asg_scene_graph/` | **库本体**（场景图 / 渲染后端 / app；自带顶层 CMake + presets + `vcpkg.json` + 包配置 + 测试） | ✅ **可独立构建 / 安装 / 消费**（干净探针 `EXIT=0`；门禁见其 `README.md`） |
| `asg_data_bridge/` | 数据桥（模型 → `asg` 纯数据，对齐 `vsgXchange`） | ✅ **已回归（2026-10-20）**：负责 ASG 主线不支持的格式（`.obj` via assimp，递归 `aiNode` 聚合 `Mesh`）；图像解码走主线 `asg::read_image_file` |
| `asg_examples/` | 面向使用方的演示（**6 例**：`checker_texture` / `instancing` / `lod_viewer` / `model_viewer` / `osgb_probe` / `viewer`） | ✅ **已可独立构建**（V5.3.1，2026-10-08：双形态 + `CMakePresets.json` + `vcpkg.json`；四后端起窗冒烟 ✓） |
| `asg_verification/` | **质量保障资产**（对拍 / 基准 / 排障 / 探针；注册全部 `gpu` 门禁；自带 `assets/{ToyCar,FlightHelmet}`） | ✅ **已可独立构建**（V5.6，2026-09-29：自带 CMake / presets / `vcpkg.json`，独立 configure → build `EXIT=0`） |
| `cmake/` · `docs/` | 构建胶片 / 文档 | 随总集 |

## 进展

- **已收官**：里程碑 A~F（最小 Viewer + 多后端 → 相机交互 → 纹理 → 模型加载 → 渲染演进 →
  **GL 与现代化的分离**，v4 于 2026-09-12 收官）。
- **glTF 现状**（D90：目标格式 = glTF 2.1，双档输出）：写侧 `{Compat, External/Binary/Embedded}`、
  `{Native, External}`（2.1：`shapes` / 节点 `boundingVolume` / 稳定身份）与 `{Native, Binary}`
  （2.1 JSON 装进 **GLB v2** 容器）；  **纹理**（`images` / `samplers` / `textures` + 旁路 PNG）；**节点可见性** `KHR_node_visibility`（写 + 读，C43）；
  读侧自身往返（**多 primitive → `Mesh`**、**`shapes[]`/`boundingVolume` 读回重建 `Geometry::shape`** —— `Shape` 已拆 `Asset` 纯参数、引入 `Mesh` 物体层，`D110`）；**灯** `KHR_lights_punctual`、**相机** `cameras[]`、**`extras`** JSON 桥（D94）；
  外部判据 = **官方 Khronos 校验器**（external 组；**缺校验器时该组不注册**）。逐条对应表见
  [docs/planning/target_format_mapping.md](docs/planning/target_format_mapping.md)。
- **渲染能力（v6 / v7 / v8 累计）**：半透明（MASK + BLEND + 透明队列排序）· **法线贴图** · **AO** · emissive ·
  MR 真贴图 · **split-sum IBL（自研烘焙，DiligentFX 已移除）** · 多光源 · **阴影** · **MSAA** ·
  **实例化**（`EXT_mesh_gpu_instancing`）· **GPU 剔除**（`--gpu-cull`，四端）· **多线程资源上行**
  （`PrepPool` + 分帧额度）· **动画 / 蒙皮 / morph** · 色调映射（ACES / Reinhard）·
  **材质扩展着色**：`clearcoat` / `ior` / `specular` + **5 张材质贴图**（2026-12-01，`D141`）。
- **未做**（主要）：External Assets / `Packaged`（TF13）· GLB v3（64 位容器）·
  `transmission` / `volume` / `iridescence` · `KHR_texture_transform`（评估页已出，待拍板）·
  `KHR_mesh_quantization` **写侧**（读侧 ✅）· GPU-driven **一般几何**（现仅实例化 + 索引几何）·
  `clearcoatNormalTexture.scale` 读入。逐条登记见 [docs/planning/roadmap_v9.md](docs/planning/roadmap_v9.md) 与
  [docs/decisions/backlog.md](docs/decisions/backlog.md)。
- **门禁**（2026-12-08 实测，权威源 [docs/verification/README.md](docs/verification/README.md) §6）：
  全量 **167** = 非 GPU **26**（单测 6 组 + doc / audit / external 门禁；external 13 条
  **仅 configure 时找到 glTF-Validator 才注册**）+ **gpu 141**（四端对拍 / 探针 / 基准，需本机 GPU，≈450s 量级）。
- **CI**（2026-12-08 起实跑）：托管 `windows-2022` 跑 **build + install + 非 GPU 门禁**
  （push / PR 自动；首次 ≈37 min，命中缓存 ≈10 min）；**GPU 组只能本机**（托管 runner 无 GPU）⇒
  仅 `workflow_dispatch` 手动触发。细节见 [AGENTS.md](AGENTS.md) §8.1。
- 规划见 [docs/planning/roadmap_v9.md](docs/planning/roadmap_v9.md)（**现行**：产品化 / 开放化，已排期）·
  [docs/planning/roadmap_v8.md](docs/planning/roadmap_v8.md)（**已收官 2026-12-01，`tag v8.1`**）·
  [docs/planning/capability_plan.md](docs/planning/capability_plan.md)；逐条进展见 [CHANGELOG.md](CHANGELOG.md)。

> 已完成里程碑：A（最小 Viewer + 多后端）、B（Trackball）、C（纹理）、D（模型加载 + 日志）、
> E（多线程录制 / HLSL 外置 / 材质 / 光照）、F（GL 与现代化的分离）、
> v6（质量 / 能力线）· v7（渲染能力 / 运行时基建 / 质量基建）·
> **v8（四端 + per-draw `StructuredBuffer` + 材质着色线，2026-12-01 收官，`tag v8.1`）**。
> 逐条见 [CHANGELOG.md](CHANGELOG.md)。
>
> **⚠️ 历史口径（勿再当作现状引用）**：v4 的**双路径分叉**（`ModernPath` / `GlCompatPath`）已于 v7 `M7`
> **合并** —— `GlCompatPath` 删除、**GL 与其余三端共用 `ModernPath`**；`dg_gl_replay_probe` 实测已推翻
> 「DG GL 不重放 per-draw 状态」。T1/T2 外部 shader 接入轨不变（**一份 HLSL 四端通用**）。
>
> **v5 已条件收官（2026-10-09，活跃剩余 = 0）**；**G5 建仓拆仓 ⏸ 暂缓（`D98`）** ⇒ 继续**单仓管理**
> （五仓以目录形态共存、`add_subdirectory` 组装，不上 `FetchContent`）。
> v6 / v7 / v8 均**已收官**（v6 = `D100`；v8 = 2026-12-01，`tag v8.1`）。
>
> **目标模型格式 = glTF 2.1（D90，2026-09-16 拍板）**：放弃自造模型格式（D12），**率先以 glTF 2.1
> （Complex Scenes）为目标**；落地形态 = **2.1 优先的内部模型 + 双档输出** ——
> 档 A（2.1 完整：External Assets / Packaging / UID / `boundingVolume` / Shapes / GLB v3）供自身往返，
> 档 B（2.0 + GLB v2 兼容降级）供 Blender / Cesium 等现有工具链读。**现状**：档 A 的 UID /
> `boundingVolume` / Shapes / `{Native, External}` / `{Native, Binary}` 已落地；External Assets
> （Packaging）与 GLB v3 未做。
> 逐条对应表见 [docs/planning/target_format_mapping.md](docs/planning/target_format_mapping.md)；
> 现行规划 = [docs/planning/roadmap_v9.md](docs/planning/roadmap_v9.md)（产品化 / 开放化，已排期）。

## 目录结构

```
asg_project/                    # 总集（工作副本目录名；五仓以目录形态共存于此）
├── CMakeLists.txt              # 顶层 CMake（C++20）：选项 / Diligent 默认值 / 校验器发现 / 子目录 / 门禁
├── CMakePresets.json           # 总集 presets（vcpkg toolchain）
├── vcpkg.json                  # 总集 manifest（catch2 / glfw3 / stb / rapidjson /
│                               #   libwebp / ktx / draco / meshoptimizer / assimp）
├── LICENSE                     # MIT（D85；拆仓时复制到各仓）
├── asg_scene_graph/            # ★ 库本体 —— **自带**顶层 CMake / presets / vcpkg.json / cmake/ / tests/ / README
│   ├── CMakeLists.txt          #   独立仓顶层：ASG_DILIGENT_MODE(auto/source/install) + 校验器发现 + shader 安装 + tests 自注册
│   ├── CMakePresets.json       #   库仓 presets（VCPKG_ROOT 走环境变量；Diligent 路径用 -D / CMakeUserPresets）
│   ├── vcpkg.json              #   库仓依赖（catch2 / glfw3 / stb / rapidjson / libwebp / ktx / draco / meshoptimizer / assimp）
│   ├── include/asg/            #   公共头（core / maths / nodes / state / io / ui / app / backend）
│   ├── src/                    #   实现（单库 asg，SHARED；target 在此定义）
│   ├── resources/shaders/      #   shader 契约资产（随库安装到 share/asg/shaders）
│   ├── cmake/                  #   包配置模板 + 外部校验脚本
│   ├── tests/                  #   Catch2 单测 + 外部校验用例（自带 README）
│   └── LICENSE · README.md     #   仓许可（MIT）+ 仓内最短构建 / 消费路径
├── asg_data_bridge/            # 数据桥 —— ✅ **已回归（2026-10-20）**：负责 .obj via assimp（递归 aiNode → Mesh）
├── asg_examples/               # 示例（6 例：checker_texture / instancing / lod_viewer / model_viewer /
│                               #   osgb_probe / viewer；自带双形态 CMake / presets / vcpkg.json / README / LICENSE）
├── asg_verification/           # ★ **第 5 仓**：质量保障资产（对拍 / 基准 / 排障 / 探针 + gpu 门禁注册 + 自带 assets/）
├── cmake/                      # 总集级 CMake 模块（check_changelog / check_coupling /
│                               #   check_doc_links / check_doc_code_refs / consumer_template）
├── .github/                    # CI：workflows/ci.yml（托管 build+install / 自托管 gpu 两层）
│                               #   + vcpkg-overlay/kubazip（端口 SHA512 覆盖）
├── docs/                       # 文档（standards / decisions / planning / reference /
│                               #   troubleshooting / verification / audit；总入口 docs/README.md）
└── .build/ · .install/ · vcpkg_installed/ · .ai_scratch/ · .codebuddy/
                                # 构建产物 / 依赖与本地目录（均已忽略，不入库）
```

> ⚠️ **仓库目录移动 / 改名后必须重配置**：CMake 缓存里存的是**绝对路径**，路径一变就会直接报
> `CMakeCache.txt ... is different than the directory ...`（甚至指向已不存在的旧目录，构建无法继续）。
> 处置：关掉 IDE，删 `.build/` 与 `vcpkg_installed/`，或执行 `cmake --preset msvc --fresh`。

### 库结构

库采用**单库 + 功能域划分**（对齐 VSG 的模块划分），命名空间统一 `asg::`：

```
asg::  （单库 asg，动态库；导出名 asg::scenegraph）
├── core      —— 基础设施（Object / ref_ptr / allocator），零外部依赖
├── maths     —— 数学（vec / mat），header-only
├── nodes     —— 场景图节点（Node / Group / Geometry），依赖 core
├── state     —— 渲染状态纯数据（Image / Sampler / Material / Light），零外部依赖
├── io        —— 日志 + 序列化（Logger / Input / Output）+ glTF `extras` JSON 桥（rapidjson，D94）
├── ui        —— 事件数据（PointerEvent / KeyEvent 等），零外部依赖
├── app       —— 应用控制（Viewer / View / Camera / Window / Trackball）
└── backend   —— 渲染后端（RenderEngine / RenderPath），唯一 include Diligent 的模块（PRIVATE）
```

## 构建

使用 vcpkg manifest 模式 + CMakePresets：

```bash
cmake --preset msvc       # 配置（VS 2022 x64 + vcpkg manifest）→ .build/
cmake --build --preset debug   # 构建 → .build/bin/Debug/
```

preset 一览（`CMakePresets.json`）：

| 名字 | 用途 |
|---|---|
| `msvc` | **日常**：库 + 单测 + 示例（**不编 `asg_verification`**，因此没有 `gpu` 门禁） |
| `msvc-full` | 额外编验证仓（四端对拍 / 探针）→ 独立目录 `.build-full/`，用完可整个删 |
| `debug` / `release` / `full-debug` | 对应的 build / test preset（已带 `--config`） |

### 只聚焦库本体（命令行覆盖开关，不必加 preset）

```bash
cmake --preset msvc -DASG_BUILD_EXAMPLES=OFF
cmake --build --preset debug                    # 只建 asg_scene_graph（库 + 自带单测/门禁）
ctest  --preset debug -LE gpu                   # 只跑非 GPU 那几组（doc / audit / 单测 / 外部校验）
```

- 开关：`ASG_BUILD_EXAMPLES` / `ASG_BUILD_VERIFICATION`（OFF ⇒ 对应仓不 `add_subdirectory`）；
- ⚠️ **代价**：`gpu` 门禁**全部**不注册（它们随 verification 仓一起关掉）—— 这是"快速迭代库本体"的取舍；
- `-D` 优先于 preset，但**会留在 `.build/CMakeCache.txt` 里** ⇒ 想回到全量要显式传 `=ON`
  （或 `cmake --preset msvc --fresh` 重新配置）。

> v6 `C64`（2026-10-12）曾整体摘除数据桥，**2026-10-20 已回归**（负责 `.obj` via assimp，无条件
> `add_subdirectory`、无开关）；模型加载：`.gltf/.glb` 走库内原生 glTF 读器，`.obj` 走桥。

`CMakePresets.json` 已配好构建目录 `.build/`、安装前缀 `.install/`，以及 vcpkg toolchain。
**只有 `VCPKG_ROOT` 走环境变量**（vcpkg 惯例，`CMAKE_TOOLCHAIN_FILE` →
`$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake`），配置前先设好。
**仓库目录移动 / 改名过**时先跑一次 `cmake --preset msvc --fresh`（原因见上「目录结构」末注）。

### Diligent Engine 集成

DiligentEngine **不用预先准备**：`ASG_DILIGENT_MODE` 默认 `auto` ——

| 你给了 `-DDILIGENT_INSTALL_DIR=<path>`？ | CMake 行为 |
|---|---|
| 给了 | **install 模式**：直接消费那份预编译产物（configure 秒级） |
| 没给 | **source 模式**：`FetchContent` 拉 `Hash-Wen/DiligentCore`（我们的 fork，tag `asg-v1.0`）源码构建 |

⇒ **陌生人 clone 后零外部依赖**：首次 configure 会拉 10+ GB（Dawn 的 submodule）并编 40~90 分钟，
之后有缓存。只想要三端、省掉这 10 GB：`-DASG_DILIGENT_WEBGPU=OFF`。

**路径不走环境变量**：本机已有 install 产物时，写进 `CMakeUserPresets.json`（已在 `.gitignore`）或命令行
`-D`。示例：

```json
{ "configurePresets": [{ "name": "msvc-local", "inherits": "msvc",
  "cacheVariables": { "DILIGENT_INSTALL_DIR": "F:/.../DiligentEngine/INSTALL" } }] }
```

为什么用 fork：上游 `ThirdParty/CMakeLists.txt` **无条件** `add_subdirectory(abseil-cpp)`，与 vcpkg
重定义的 `add_library` 冲突（`Target "absl_strings" links to itself`）；fork 把它包进
`if(DILIGENT_BUILD_TESTS)`（abseil 只被 googletest 使用）。详见 fork 的 `ASG_FORK_NOTES.md`。

> install 布局注意：头文件按组件分层在 `include/DiligentCore/` 子目录；各图形后端独立产出
> `GraphicsEngine*_64<d|r>.lib`（不合并进 `DiligentCore.lib`）；工厂函数为 `GetEngineFactory*`；
> master 另需显式链接 `volk` / `xxhash` / `nvapi64`（详见 `AGENTS.md` §5）。

### 作为库被消费（install 产物）

库仓**自带** presets 与 install（不依赖总集）⇒ 最短路径见
[`asg_scene_graph/README.md`](asg_scene_graph/README.md)；在总集内亦可：

```powershell
cmake --install .build --config Debug                  # → <prefix>（默认 .install）
```

消费方侧：

```cmake
find_package(asg CONFIG REQUIRED)
target_link_libraries(app PRIVATE asg::scenegraph)     # 导出名 scenegraph，产物名仍是 asg
```

暴露变量：`asg_SHADER_DIR`（shader 契约资产）、`asg_RUNTIME_DIR`（运行期 DLL）。
**可直接套用的最小工程模板**见 [`cmake/consumer_template/`](cmake/consumer_template/README.md) ——
它固化了三条实测坑（`/utf-8`；DLL **整目录**拷；`MAP_IMPORTED_CONFIG` 回退），并对上述两个变量加了
**齐备性断言**（缺失即 configure 失败）。另有两条**库侧**已修、只有独立消费才暴露的坑 —— C++20 必须
随 target 导出、PUBLIC 依赖必须在包配置里 `find_dependency` —— 见 `asg_scene_graph/README.md` 与
CHANGELOG 的 C3 节。

## 运行测试

```bash
ctest --preset debug              # 全部（单元组 + gpu 集成组 + 文档断言；gpu 组需 msvc-full）
ctest --preset debug -LE gpu      # 跳过 GPU 集成组（无 GPU 环境可用）
```

## 设计要点

- **侵入式引用计数**：`asg::Object` 提供 `ref()/unref()`，配合 `asg::ref_ptr<T>`
  管理生命周期，语义对齐 `vsg::ref_ptr`。
- **可插拔分配器**：`asg::Allocator` 抽象内存分配。
- **场景图 DAG**：`Group` 通过 `ref_ptr<Node>` 持有子节点，节点可共享。
- **分层解耦**：`core`/`maths`/`nodes`/`state`/`io`/`ui` 不依赖任何图形 API，Diligent 类型仅
  出现在 `backend` 层（PRIVATE 依赖），保持编译隔离与可测试性。

## 许可证

本项目采用 **MIT** 许可证，见 [LICENSE](LICENSE)。

第三方依赖及其许可证（**已逐项核对上游原文**，核对记录见
[docs/planning/repo_readmes.md](docs/planning/repo_readmes.md)）：

| 依赖 | 许可证 | 用途 | 链接方式 |
|---|---|---|---|
| [Diligent Engine](https://github.com/DiligentGraphics/DiligentEngine) | Apache-2.0 | 渲染后端 | **静态**库，库内 **PRIVATE**（头不外泄） |
| [glfw3](https://www.glfw.org/) | zlib/libpng | 窗口 | **动态**（`glfw3.dll` 随包安装，由 `asg_RUNTIME_DIR` 拷到 exe 旁） |
| [stb](https://github.com/nothings/stb) | MIT 或 Public Domain（二选一） | 图片解码/编码（**库本体**：glTF 内嵌图 + HDR 读入 / PNG 落盘） | header-only，实现编入 **asg.dll**（`src/io/image_codec.cpp`，全项目唯一实例化点） |
| [RapidJSON](https://github.com/Tencent/rapidjson) | MIT | glTF `extras` 的 JSON 读写（io 域，D94） | header-only，库内 **PUBLIC** ⇒ 包配置 `find_dependency(RapidJSON)` |
| [Catch2](https://github.com/catchorg/Catch2) | BSL-1.0 | 单元测试 | 仅测试期（不进产物） |
| [VulkanSceneGraph](https://github.com/vsg-dev/VulkanSceneGraph) | MIT | 架构参照 | 无链接（**真迁移取其代码时须保留其版权声明**） |

> 各子仓目录已各带一份 **MIT** `LICENSE`（`Copyright (c) 2026 HASH-WEN`，四仓同一版权行 —— D85）；
> 逐仓的依赖清单与许可证见其 `README.md`。核对来源（`INSTALL/Licenses/` 与 vcpkg `share/<port>/copyright`）
> 记录在 [docs/planning/repo_readmes.md](docs/planning/repo_readmes.md)。
