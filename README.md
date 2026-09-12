# PLS — Please, Let it show

PLS 是一个个人渲染场景图（scene graph）项目，C++20 编写。设计上借鉴了
[VulkanSceneGraph](https://github.com/vsg-dev/VulkanSceneGraph)（VSG）的架构
思想——侵入式引用计数、`Object`/`ref_ptr`、节点树与状态集——但底层渲染交给
[Diligent Engine](https://github.com/DiligentGraphics/DiligentEngine)，以便跨
平台（D3D11/D3D12/OpenGL/Vulkan/Metal）。

> 项目已完成里程碑 A（最小可用 Viewer + 多后端渲染）、B（相机交互 Trackball）、C（纹理系统）、D（模型加载 + 日志）、E（渲染演进：多线程录制 / HLSL 外置 / 材质 / 光照）。进展详见 [CHANGELOG.md](CHANGELOG.md)，当前路线图见 [docs/planning/roadmap_v4.md](docs/planning/roadmap_v4.md)。
>
> **v4「GL 与现代化的分离」已收官（2026-09-12，里程碑 F 全部完成）**：GL 不再约束现代端架构——分叉为
> 两条渲染路径（`ModernPath` per-draw uniform 槽 + 独立 mip 纹理 + per-material SRB；`GlCompatPath`
> attribute 折入 + Texture2DArray），并开放外部 shader 接入（T1 轨：**一份 HLSL 四端通用**）。
> 下一里程碑 = 四库拆分（`pls` / `pls_scenegraph` / `pls_examples` / `pls_data_bridge`），**未排期**。

## 目录结构

```
pls_project/
├── CMakeLists.txt          # 顶层 CMake（C++20）
├── CMakePresets.json       # 构建预设（vcpkg toolchain）
├── vcpkg.json              # vcpkg manifest 依赖清单
├── docs/                   # 文档（按性质分类：standards/decisions/planning/reference/
│                           #   troubleshooting/verification/audit；总入口 docs/README.md）
├── include/pls/            # 公共头文件（功能域划分）
│   ├── core/               #   基础设施（Object / ref_ptr / allocator）
│   ├── maths/              #   数学（vec3 / vec4 / mat4）
│   ├── nodes/              #   场景图（Node / Group / Geometry）
│   ├── state/              #   渲染状态纯数据（Image / Sampler）
│   ├── io/                 #   日志 + 序列化（Logger / Input / Output）
│   ├── ui/                 #   事件数据（PointerEvent / KeyEvent 等）
│   ├── app/                #   应用控制（Viewer / Camera / Trackball）
│   └── backend/            #   渲染后端（RenderEngine / RecordTraversal，Diligent）
├── src/                    # 源文件（与 include 功能域对应）
├── examples/               # 示例程序
└── tests/                  # 单元测试
```

### 库结构

PLS 采用**单库 + 功能域划分**（对齐 VSG 的模块划分），命名空间统一为 `pls::`：

```
pls::  （单库 pls，动态库）
├── core      —— 基础设施（Object / ref_ptr / allocator），零外部依赖
├── maths     —— 数学（vec / mat），header-only
├── nodes     —— 场景图节点（Node / Group / Geometry），依赖 core
├── state     —— 渲染状态纯数据（Image / Sampler），零外部依赖
├── io        —— 日志 + 序列化（Logger / Input / Output），零外部依赖
├── ui        —— 事件数据（PointerEvent / KeyEvent 等），零外部依赖
├── app       —— 应用控制（Viewer / View / Camera / Window / Trackball）
└── backend   —— 渲染后端（RenderEngine / RecordTraversal），唯一 include Diligent 的模块（PRIVATE）
```

## 构建

使用 vcpkg manifest 模式 + CMakePresets：

```bash
cmake --preset default
cmake --build --preset default
```

`CMakePresets.json` 已配置好 `VCPKG_TOOLCHAIN_FILE`（本机 vcpkg 位于
`F:\03_WORKSPACE\Clion\.vcpkg`）。

### Diligent Engine 集成

DiligentEngine 已迁出**独立构建**，不再由 PLS 在配置阶段拉取。基线 = **官方 master 分支**
（2026-09 切源；原 v2.5.6 已弃置；master 无 release tag，官方最新 tag 仍为 v2.5.6）：
源码在 `F:\03_WORKSPACE\Clion\.github_codes\DiligentEngine\Source_latest`（submodule 结构），
独立构建于同层 `BUILD/`，install 产物在顶层 `INSTALL/`。
PLS 通过 `src/CMakeLists.txt` 的 `DILIGENT_INSTALL_DIR` 缓存变量 PRIVATE 引用该产物
（头文件 + 静态库），不再下载/编译源码。当前只集成 DiligentCore，后续有需要再扩展 Tools/FX。

> install 布局注意：头文件按组件分层在 `include/DiligentCore/` 子目录；各图形后端独立产出
> `GraphicsEngine*_64<d|r>.lib`（不合并进 `DiligentCore.lib`）；工厂函数为 `GetEngineFactory*`；
> master 另需显式链接 `volk` / `xxhash` / `nvapi64`（详见 `AGENTS.md` §5）。

## 运行测试

```bash
ctest --preset default
```

## 设计要点

- **侵入式引用计数**：`pls::Object` 提供 `ref()/unref()`，配合 `pls::ref_ptr<T>`
  管理生命周期，语义对齐 `vsg::ref_ptr`。
- **可插拔分配器**：`pls::Allocator` 抽象内存分配。
- **场景图 DAG**：`Group` 通过 `ref_ptr<Node>` 持有子节点，节点可共享。
- **分层解耦**：`core`/`maths`/`nodes`/`state`/`io`/`ui` 不依赖任何图形 API，Diligent 类型仅
  出现在 `backend` 层（PRIVATE 依赖），保持编译隔离与可测试性。
