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
| `asg_examples/` | 面向使用方的演示（三例：`viewer` / `checker_texture` / `model_viewer`；均为窗口程序） | ✅ **已可独立构建**（V5.3.1，2026-10-08：双形态 + `CMakePresets.json` + `vcpkg.json`；四后端起窗冒烟 ✓） |
| `asg_verification/` | **质量保障资产**（对拍 / 基准 / 排障 / 探针；注册全部 `gpu` 门禁；自带 `assets/{ToyCar,FlightHelmet}`） | ✅ **已可独立构建**（V5.6，2026-09-29：自带 CMake / presets / `vcpkg.json`，独立 configure → build `EXIT=0`） |
| `cmake/` · `docs/` | 构建胶片 / 文档 | 随总集 |

## 进展

- **已收官**：里程碑 A~F（最小 Viewer + 多后端 → 相机交互 → 纹理 → 模型加载 → 渲染演进 →
  **GL 与现代化的分离**，v4 于 2026-09-12 收官）。
- **glTF 现状**（D90：目标格式 = glTF 2.1，双档输出）：写侧 `{Compat, External/Binary/Embedded}`、
  `{Native, External}`（2.1：`shapes` / 节点 `boundingVolume` / 稳定身份）与 `{Native, Binary}`
  （2.1 JSON 装进 **GLB v2** 容器）；  **纹理**（`images` / `samplers` / `textures` + 旁路 PNG）；**节点可见性** `KHR_node_visibility`（写 + 读，C43）；
  读侧自身往返（**多 primitive → `Mesh`**、**`shapes[]`/`boundingVolume` 读回重建 `Geometry::shape`** —— `Shape` 已拆 `Asset` 纯参数、引入 `Mesh` 物体层，`D110`）；**灯** `KHR_lights_punctual`、**相机** `cameras[]`、**`extras`** JSON 桥（D94）；
  外部判据 = **官方 Khronos 校验器**（**11 条** external 用例）。逐条对应表见
  [docs/planning/target_format_mapping.md](docs/planning/target_format_mapping.md)。
- **材质线已做（2026-10-09 ~ 10-12）**：半透明（`alphaMode` MASK + BLEND + 透明队列排序）· **法线贴图**
  （`normalTexture`，屏幕导数 `B` 路线 TBN）· **AO**（`occlusionTexture`）· emissive（+ `KHR_materials_emissive_strength`）·
  MR 真贴图 · **PBR 六项（base color / MR / normal / occlusion / emissive / alphaMode）已齐**。
- **未做**（主要）：**动画 / 蒙皮 / morph** · **实例化** · **MSAA** · **阴影** · **多线程资源上行** ·
  External Assets / `Packaged`（TF13）· GLB v3（64 位容器；规范 GLB 章未核）· 材质扩展族的**剩余项**
  （transmission / volume / iridescence…；**clearcoat / ior / specular 已于 2026-12-01 完成着色**，
  含 5 张材质贴图）· `KHR_texture_transform`（评估页已出，待拍板）·
  `EXT_texture_webp`（**读写**，评估页已出，待拍板）· `KHR_mesh_quantization`（读侧 ✅ / 写侧未做）
  —— 逐条登记 + 排期见 [docs/planning/roadmap_v6.md](docs/planning/roadmap_v6.md) §B。
- **门禁**：`ctest --preset default -LE gpu` ⇒ **20/20**（单测 **5** 组 + **11** 条官校 external + **2 项只读审计**
  （跨仓耦合 / 资产入库）+ 文档断言 2 条；external 组**仅在 configure 时找到 glTF-Validator 才注册** ⇒
  找不到时 **9/9**）；GPU 组（`-L gpu`，**46 条**）需本机 GPU 环境（**全量 66**）。
- 规划见 [docs/planning/roadmap_v8.md](docs/planning/roadmap_v8.md)（**现行**：候选清单，已在落地）·
  [docs/planning/roadmap_v5.md](docs/planning/roadmap_v5.md)（**已条件收官**；G5 详案保留为重启原案）与
  [docs/planning/capability_plan.md](docs/planning/capability_plan.md)；逐条进展见 [CHANGELOG.md](CHANGELOG.md)。

> 已完成的里程碑：A（最小可用 Viewer + 多后端渲染）、B（相机交互 Trackball）、C（纹理系统）、
> D（模型加载 + 日志）、E（渲染演进：多线程录制 / HLSL 外置 / 材质 / 光照）、
> F（**GL 与现代化的分离**：后端策略分叉）。进展详见 [CHANGELOG.md](CHANGELOG.md)。
>
> **v4「GL 与现代化的分离」已收官（2026-09-12，里程碑 F 全部完成）**：GL 不再约束现代端架构——
> 分叉为两条渲染路径（`ModernPath` per-draw uniform 槽 + 独立 mip 纹理 + per-material SRB；
> `GlCompatPath` attribute 折入 + `Texture2DArray`），并开放外部 shader 接入（T1 轨：**一份 HLSL 四端通用**）。
>
> **v5 已条件收官（2026-10-09；活跃剩余 = 0，见其头部横幅）**：五大目标 —— ✅ **G1** 能力清单 / **G2**
> （glTF 文件读写 + PBR + 灯 + 相机 + 可见性）/ **G3 的 IBL** 已落地；**G3 其余（View 挂载 / ImGui / Qt5）·
> G4 · `io`·`nodes` 真迁移 已移交 v6**；**G5 建仓拆仓 ⏸ 暂缓**（`D98`，继续单仓管理）。
> **当前里程碑 = v6「质量 / 能力线」**（2026-10-09 立项，`D100`）⇒
> [docs/planning/roadmap_v6.md](docs/planning/roadmap_v6.md)：半透明 → 法线·切线·AO → 多线程资源上行 / MSAA /
> 实例化 / 单面剔除 / 阴影 ＋ glTF 2.1 余量 ＋ 技术债；**当前批次 = 批次 1（半透明）**。
> - **G2 能力侧已落地**：PBR 材质全量语义（`pbrMetallicRoughness` + MR 贴图，D86）、多光源
>   `LightArray`（D87）、灯改为场景图节点（D88）、**split-sum IBL + 天空盒 + HDR 环境图**（D89）；
>   **glTF 文件级读写已实现**（`{Compat, *}` 三容器 + `{Native, External/Binary}`，含读侧往返与
>   官方校验器门禁，详见上「进展」）。
> - **未做**：`Packaged`（TF13）· GLB v3 · `io` / `nodes` 域**真迁移**（MD7，逐族审计）·
>   `G3` 的 `View` 挂载 / ImGui / Qt5（前置探针 **P-a** 未做）· **G5 的全部搬迁**。
>
> **目标模型格式 = glTF 2.1（D90，2026-09-16 拍板）**：放弃自造模型格式（D12），**率先以 glTF 2.1
> （Complex Scenes）为目标**；落地形态 = **2.1 优先的内部模型 + 双档输出** ——
> 档 A（2.1 完整：External Assets / Packaging / UID / `boundingVolume` / Shapes / GLB v3）供自身往返，
> 档 B（2.0 + GLB v2 兼容降级）供 Blender / Cesium 等现有工具链读。**现状**：档 A 的 UID /
> `boundingVolume` / Shapes / `{Native, External}` / `{Native, Binary}` 已落地；External Assets
> （Packaging）与 GLB v3 未做。
> 计划项逐条对应表见 [docs/planning/target_format_mapping.md](docs/planning/target_format_mapping.md)。
> 规划见 [docs/planning/roadmap_v5.md](docs/planning/roadmap_v5.md)（五目标总纲 + G5 详案）与
> [docs/planning/capability_plan.md](docs/planning/capability_plan.md)（能力项 × 1/2/3 期）。

## 目录结构

```
asg_project/                    # 总集（工作副本目录名；五仓以目录形态共存于此）
├── CMakeLists.txt              # 顶层 CMake（C++20）：选项 / Diligent 默认值 / 校验器发现 / 子目录 / 门禁
├── CMakePresets.json           # 总集 presets（vcpkg toolchain）
├── vcpkg.json                  # 总集 manifest（catch2 / glfw3 / rapidjson / stb）
├── LICENSE                     # MIT（D85；拆仓时复制到各仓）
├── asg_scene_graph/            # ★ 库本体 —— **自带**顶层 CMake / presets / vcpkg.json / cmake/ / tests/ / README
│   ├── CMakeLists.txt          #   独立仓顶层：DILIGENT_INSTALL_DIR 显式必填 + 校验器发现 + shader 安装 + tests 自注册
│   ├── CMakePresets.json       #   库仓 presets（VCPKG_ROOT / DILIGENT_INSTALL_DIR 走环境变量，不入库）
│   ├── vcpkg.json              #   库仓依赖（catch2 / glfw3 / rapidjson / stb）
│   ├── include/asg/            #   公共头（core / maths / nodes / state / io / ui / app / backend）
│   ├── src/                    #   实现（单库 asg，SHARED；target 在此定义）
│   ├── resources/shaders/      #   shader 契约资产（随库安装到 share/asg/shaders）
│   ├── cmake/                  #   包配置模板 + 外部校验脚本
│   ├── tests/                  #   Catch2 单测 + 外部校验用例（自带 README）
│   └── LICENSE · README.md     #   仓许可（MIT）+ 仓内最短构建 / 消费路径
├── asg_data_bridge/            # 数据桥 —— ✅ **已回归（2026-10-20）**：负责 .obj via assimp（递归 aiNode → Mesh）
├── asg_examples/               # 示例（三例；自带双形态 CMake / presets / vcpkg.json / README / LICENSE）✅ 可独立构建
├── asg_verification/           # ★ **第 5 仓**：质量保障资产（6 个目标 + gpu 门禁注册 + 自带 assets/）；独立化 ✅ V5.6
├── cmake/                      # 总集级 CMake 模块（check_changelog / check_coupling / check_doc_links / consumer_template）
├── docs/                       # 文档（standards / decisions / planning / reference /
│                               #   troubleshooting / verification / audit；总入口 docs/README.md）
└── .build/ · .install/ · vcpkg_installed/ · .ai_scratch/ · .codebuddy/
                                # 构建产物 / 依赖与本地目录（均已忽略，不入库）
```

> ⚠️ **仓库目录移动 / 改名后必须重配置**：CMake 缓存里存的是**绝对路径**，路径一变就会直接报
> `CMakeCache.txt ... is different than the directory ...`（甚至指向已不存在的旧目录，构建无法继续）。
> 处置：关掉 IDE，删 `.build/` 与 `vcpkg_installed/`，或执行 `cmake --preset default --fresh`。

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
cmake --preset default                          # 配置（VS 2022 x64 + vcpkg manifest）
cmake --build --preset default --config Debug    # 构建 → .build/bin/Debug/
```

### 只聚焦库本体（可选：命令行覆盖开关，不必加 preset）

`CMakePresets.json` 只保留**一套 `default`**（configure / build / test 同名）。要"只建库本体"就在
命令行覆盖开关：

```bash
cmake --preset default -DASG_BUILD_EXAMPLES=OFF -DASG_BUILD_VERIFICATION=OFF
cmake --build --preset default --config Debug   # 只建 asg_scene_graph（库 + 自带单测/门禁）
ctest  --preset default -C Debug -LE gpu        # 只跑非 GPU 那几组（doc / audit / 单测 / 外部校验）
```

- 开关：`ASG_BUILD_EXAMPLES` / `ASG_BUILD_VERIFICATION`（OFF ⇒ 对应仓不 `add_subdirectory`）；
- ⚠️ **代价**：`gpu` 门禁**全部**不注册（它们随 verification 仓一起关掉）—— 这是"快速迭代库本体"的取舍；
- `-D` 优先于 preset，但**会留在 `.build/CMakeCache.txt` 里** ⇒ 想回到全量要显式传 `=ON`
  （或 `cmake --preset default --fresh` 重新配置）。

> v6 `C64`（2026-10-12）曾整体摘除数据桥，**2026-10-20 已回归**（负责 `.obj` via assimp，无条件
> `add_subdirectory`、无开关）；模型加载：`.gltf/.glb` 走库内原生 glTF 读器，`.obj` 走桥。

`CMakePresets.json` 已配好构建目录 `.build/`、安装前缀 `.install/`，以及 vcpkg toolchain。**机器相关
路径走环境变量（不入库）**：配置前先设 `VCPKG_ROOT=<你的 vcpkg 根>`（`CMAKE_TOOLCHAIN_FILE` →
`$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake`）；`DILIGENT_INSTALL_DIR` **可选**（未设时按
「环境变量 → 仓根相邻布局默认值 → 明确报错」取值，见下「Diligent Engine 集成」）。**仓库目录移动 /
改名过**时先跑一次 `cmake --preset default --fresh`（原因见上「目录结构」末注）。

### Diligent Engine 集成

DiligentEngine 已迁出**独立构建**，不再由 asg 在配置阶段拉取。基线 = **官方 master 分支**
（2026-09 切源；原 v2.5.6 已弃置；master 无 release tag，官方最新 tag 仍为 v2.5.6）。
**构建方自行准备**一份 install 产物：源码为 submodule 结构（DiligentCore / DiligentTools / DiligentFX /
DiligentSamples），独立构建于源码同层 `BUILD/`，install 产物在顶层 `INSTALL/`。
asg 通过**库仓顶层**（`asg_scene_graph/CMakeLists.txt`）的 `DILIGENT_INSTALL_DIR` 缓存变量引用该产物
（头文件 + 静态库），不再下载/编译源码。该变量**显式必填**：总集按「环境变量 → 仓根相邻布局默认值
（`<仓根>/../.github_codes/DiligentEngine/INSTALL`）→ 报错」取值，独立构建由 presets / `-D` 提供，
未设会以明确信息 FATAL。当前集成 DiligentCore 与 **DiligentFX**（IBL 预计算）。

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
ctest --preset default              # 全部（单元组 + gpu 集成组 + 文档断言）
ctest --preset default -LE gpu      # 跳过 GPU 集成组（无 GPU 环境可用）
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
