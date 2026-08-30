# PLS — Please, Let it show

PLS 是一个个人渲染场景图（scene graph）项目，C++20 编写。设计上借鉴了
[VulkanSceneGraph](https://github.com/vsg-dev/VulkanSceneGraph)（VSG）的架构
思想——侵入式引用计数、`Object`/`ref_ptr`、节点树与状态集——但底层渲染交给
[Diligent Engine](https://github.com/DiligentGraphics/DiligentEngine)，以便跨
平台（D3D11/D3D12/OpenGL/Vulkan/Metal）。

> 项目目前处于早期骨架阶段。

## 目录结构

```
pls_project/
├── CMakeLists.txt          # 顶层 CMake（C++20）
├── CMakePresets.json       # 构建预设（vcpkg toolchain）
├── vcpkg.json              # vcpkg manifest 依赖清单
├── docs/                   # 文档
├── include/pls/            # 公共头文件（功能域划分）
│   ├── core/               #   基础设施（Object / ref_ptr / allocator）
│   ├── maths/              #   数学（vec3 / vec4 / mat4）
│   ├── nodes/              #   场景图（Node / Group）
│   ├── io/                 #   日志（Logger）
│   └── backend/            #   渲染后端（RenderEngine，Diligent）
├── src/                    # 源文件（与 include 功能域对应）
├── thirds/                 # 三方库（DiligentCore 源码落点，构建时自动下载）
├── examples/               # 示例程序
└── tests/                  # 单元测试
```

### 库结构

PLS 采用**单库 + 功能域划分**（对齐 VSG 的模块划分），命名空间统一为 `pls::`：

```
pls::  （单库 pls，动态库）
├── core      —— 基础设施（Object / ref_ptr / allocator），零外部依赖
├── maths     —— 数学（vec / mat），header-only
├── nodes     —— 场景图节点（Node / Group），依赖 core
├── io        —— 日志（Logger / ConsoleLogger），依赖 core
└── backend   —— 渲染后端（RenderEngine），唯一 include Diligent 的模块（PRIVATE）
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

`pls::render` 在配置阶段通过 `FetchContent` 自动拉取 DiligentCore（
`GIT_TAG master`，最新版），源码落在 `thirds/DiligentCore/`（已 gitignore，
不入库）。当前只集成 DiligentCore，后续有需要再扩展 Tools/FX。

## 运行测试

```bash
ctest --preset default
```

## 设计要点

- **侵入式引用计数**：`pls::Object` 提供 `ref()/unref()`，配合 `pls::ref_ptr<T>`
  管理生命周期，语义对齐 `vsg::ref_ptr`。
- **可插拔分配器**：`pls::Allocator` 抽象内存分配。
- **场景图 DAG**：`Group` 通过 `ref_ptr<Node>` 持有子节点，节点可共享。
- **分层解耦**：`core`/`maths`/`nodes`/`io` 不依赖任何图形 API，Diligent 类型仅
  出现在 `backend` 层（PRIVATE 依赖），保持编译隔离与可测试性。
