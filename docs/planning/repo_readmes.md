# 五仓 README 骨架（V5.0 产出 · 暂存位；**2026-09-29 由四仓扩为五仓**）

> **用途**：五仓拆分（**G5 / 三期 —— ⏸ 暂缓**，`decisions.md` **D98** 单仓管理，2026-10-08）之前，先把各仓的 README **初稿**立起来，
> **不搬迁任何目录**。各节即该仓将来的 `README.md`；拆仓时把对应节拷成该仓根的 `README.md`，
> 并复制同一份根 `LICENSE`（**MIT，五仓统一 → `decisions.md` D85**）。
>
> **⚠️ 变更（2026-09-29）**：`tools/` 已按 `roadmap_v5` **MD1 定论**升格为**第 5 仓 `asg_verification`**
> （`decisions.md` **D96**）。它的 README **已是真实文件**（`asg_verification/README.md`）⇒ 本节不另立骨架，见 §5。
>
> **⚠️ 本文件是暂存位**：拆仓完成后，各节内容应删除（或改为指向实际 README 的指针），
> 本文件本身归档/删除——见 §6。
>
> **许可证核对结果**（V5.0.1：**逐项核对上游原文**，非凭印象）：
>
> | 依赖 | 许可证 | 核对来源 |
> |---|---|---|
> | **asg 自身** | **MIT** | 本仓 `LICENSE`（新建） |
> | VulkanSceneGraph（架构参照；**真迁移会取其代码**） | **MIT** | `VulkanSceneGraph/LICENSE.md`（Copyright © 2018 Robert Osfield）→ **迁移须保留其版权声明** |
> | DiligentEngine（渲染后端） | **Apache-2.0** | `DiligentEngine/INSTALL/Licenses/DiligentEngine-License.txt` |
> | glfw3（窗口） | **zlib/libpng** | vcpkg `share/glfw3/copyright` |
> | assimp（模型解析） | **BSD-3-Clause** | vcpkg `share/assimp/copyright` |
> | stb（图片解码） | **MIT 或 Public Domain（双许可，任选）** | vcpkg `share/stb/copyright` |
> | Catch2（单元测试） | **BSL-1.0** | vcpkg `share/catch2/copyright` |
> | RapidJSON（glTF `extras` 的 JSON 桥，io 域，**D94**） | **MIT** | vcpkg `share/rapidjson/copyright`（© 2015 THL A29 Limited / Milo Yip）+ 端口定义 `"license": "MIT"`（version-date 2025-02-26）。⚠️ 上游 copyright **点名 `bin/jsonchecker/` 是 JSON License（非自由，故不可引入）** ⇒ 已核实：端口**无 `jsonchecker` 特性**、安装树 `installed/x64-windows` **不含**该目录（`-Filter *jsonchecker*` 零命中）⇒ 入仓部分 = **MIT 主库 + 上游随附的 BSD 第三方组件（`msinttypes/`，见 copyright 的 "Other dependencies and licenses" 节）**，**无 JSON License 代码** |

---

## 1. `asg`（总集，最外层）

```markdown
# ASG — Agnostic Scene Graph（总集）

本仓是 **总集（assembly）**：自身**不含库代码**，负责组装**四个子仓**并提供项目文档与门禁。
**连接方式（2026-10-08 校正）**：**现行 = `add_subdirectory`**（单仓管理，`decisions.md` **D98**：拆仓暂缓、
**不上 `FetchContent`**）；`FetchContent` 方案属**重启拆仓时**的形态（`roadmap_v5` §0~§8 详案保留）。

| 子仓 | 角色 |
|---|---|
| `asg_scene_graph` | 库本体（场景图 / 渲染后端 / app） |
| `asg_data_bridge` | ⚠️ **占位仓**（v6 `C64`，2026-10-12：实现已整体摘除） |
| `asg_examples` | 示例 |

## 快速开始（一条命令）

    cmake --preset default
    cmake --build --preset default
    ctest  --preset default          # 含文档断言与 gpu 组；无 GPU 环境请加 -LE gpu

## 两种连接方式

- **发布态**（默认）：`FetchContent` + `GIT_TAG <tag>`（**不用分支**）；
- **开发态**：`-DFETCHCONTENT_SOURCE_DIR_ASG_SCENE_GRAPH=<本地源码树>` 等，免"改库→装库→编示例"摩擦。

## 文档与工具

- `docs/` —— 决策（`decisions/`）、规划（`planning/`）、验证（`verification/`）、规范（`standards/`）；
- `asg_verification/` —— 质量保障资产（对拍 / 基准 / 排障 / 探针）。**归属已定 = 第 5 仓**（`decisions.md` **D96**；本文 §5）。

## 许可证

MIT（见 `LICENSE`）。第三方依赖及其许可证见 `asg_scene_graph` / `asg_data_bridge` 两仓的 README。
```

## 2. `asg_scene_graph`（库本体）

```markdown
# asg_scene_graph

asg 的**库本体**：场景图 + 渲染后端 + app。命名空间 `asg::`。

## 内容

    include/asg/{core,maths,nodes,state,io,ui,app,backend}   # 公共头
    src/{...}                                                # 实现（单库 asg，SHARED）
    resources/shaders/                                       # shader 契约资产（随库安装）
    cmake/                                                   # 包配置模板（asg-config.cmake.in）
    tests/                                                   # Catch2 单元测试
    cmake/consumer_template/                                 # 消费方工程模板（三条实测坑）

## 依赖

| 依赖 | 用途 | 备注 |
|---|---|---|
| **DiligentEngine**（Apache-2.0） | 渲染后端 | **已迁出独立构建**；本库通过缓存变量 `DILIGENT_INSTALL_DIR` 引用其 install 产物（**必填**） |
| **glfw3**（zlib/libpng） | 窗口 | ⚠️ **暂留**——按 `roadmap_v5` **MD9**，窗口抽象落地后 `glfw3` **下移到示例层**，届时从本仓 `vcpkg.json` 移除 |
| **Catch2**（BSL-1.0） | 单元测试 | 仅测试期 |

## 构建 / 测试

    cmake --preset default            # 需注入 vcpkg toolchain + DILIGENT_INSTALL_DIR
    cmake --build --preset default
    ctest  --preset default -LE gpu   # 单元组（快）；gpu 组需 GPU 环境，见 docs/verification/README.md

## 消费方式

    find_package(asg CONFIG REQUIRED)
    target_link_libraries(app PRIVATE asg::scenegraph)
    # 暴露：asg_SHADER_DIR（shader 契约资产）、asg_RUNTIME_DIR（运行期 DLL）
    # 接入模板见 cmake/consumer_template/

## 随库文档

`docs/reference/shader_contract.md`（外部 shader 契约）、`docs/reference/env_variables.md`、
`docs/troubleshooting/gl_backend.md`（**后端能力边界**，含 GL 端四项已知限制）。

## 许可证

MIT。第三方依赖：DiligentEngine **Apache-2.0**、glfw3 **zlib/libpng**、Catch2 **BSL-1.0**。
```

## 3. `asg_data_bridge`（数据桥）

> ⚠️ **本节已过时（v6 `C64`，2026-10-12）**：该仓实现**已整体摘除**、只剩占位（`README.md` +
> 不产出 target 的 `CMakeLists.txt`）⇒ 下面的 README 骨架（`AssimpReaderWriter` / assimp 依赖 /
> `find_package(asg_data_bridge)` 消费方式 / 资产策略）**均不再适用**；保留为**重启时的起点参考**
> （重启条件见 `decisions/backlog.md`「2026-10-12：数据桥已摘除」）。

```markdown
# asg_data_bridge

外部数据 → asg 纯数据（对齐 `vsgXchange`）。**静态库**，命名空间 `asg::db`（CMake 目标为 `asg_data_bridge::asg_data_bridge`）
（**不并入** `asg::`）。

## 职责

- 模型读取：`AssimpReaderWriter`（obj / glTF / glb / fbx…），产出 `asg` 的 `Node` 树与 `Geometry`；
- 图片读写：stb（读 `stb_image` / 写 `stb_image_write`）↔ `asg::Image`。

## 依赖

| 依赖 | 许可证 | 备注 |
|---|---|---|
| `asg` | MIT | 公开头直接 `#include <asg/...>` |
| assimp | **BSD-3-Clause** | 静态库把 PRIVATE 依赖写入导出接口 → 包配置里 `find_dependency` |
| stb | **MIT 或 Public Domain** | header-only；实现已编译进本静态库，公开头**不泄漏** stb |

## 消费方式

    find_package(asg_data_bridge CONFIG REQUIRED)   # 内部自动 find_dependency(asg, assimp)
    target_link_libraries(app PRIVATE asg_data_bridge::asg_data_bridge)

## 资产策略

✅ **已定案**（`roadmap_v5` V5.2.4，2026-10-08）：大资产**不进库仓**（桥仓回归纯代码）；
**默认资产 `ToyCar`**（CC0，5.56 MB；`resource/` 目录总计 6.27 MB）与 **`female02`**（three.js / MIT，0.71 MB）
**随验证仓** `asg_verification/assets/`；示例侧弃用 female02、默认改用同仓 `box.obj` ⇒ **零跨仓路径**。

## 许可证

MIT。第三方：assimp **BSD-3-Clause**、stb **MIT / Public Domain**。
```

## 4. `asg_examples`（示例）

**不另立骨架**：该仓 README **已就位为真实文件** —— `asg_examples/README.md`（2026-10-08 独立化，
`roadmap_v5` **V5.3.1** 落地：双形态 CMake + `CMakePresets.json` + `vcpkg.json`）。拆仓时直接使用该文件
（含「示例表 / 接入方式（三条坑）/ 独立构建 / 依赖 / 许可证」），并复制根 `LICENSE`。

## 5. `asg_verification`（第 5 仓）

**不另立骨架**：该仓 README **已就位为真实文件** —— `asg_verification/README.md`（2026-09-29，
`decisions.md` **D96** 第一段产出）。拆仓时直接使用该文件（含「角色 / 跑法 / 门禁注册 / 依赖 /
与 `docs/verification/` 的分工」），并复制根 `LICENSE`。

> 与 §2~§4 的区别：那三节是**尚不存在**的仓 README 初稿（暂存位）；本仓的 README 已在本仓目录内**真实存在**。

---

## 6. 版本策略（MD4，五仓共用）

- 四个子仓 + 总集**各自 semver**，起步 `0.1.0`；
- 总集以 **tag pin** 子仓版本（**不用分支**）；
- **契约变更**（`shader_contract` / per-draw 布局等）须**同步 bump 库 minor** 并**更新总集 pin**。

## 7. 维护约定

- 本节内容属 **V5.0 产出**；**拆仓（G5）时**：各节 → 该仓 `README.md`，并复制根 `LICENSE`；
- **落地进度（2026-09-24，A5）**：§1 / §2 / §3 / §4 四节已按**改名后（`asg_*`）与实测事实**重写并落成真实
  `README.md`（§1 在根 README：四仓关系图 + 现状对齐 + 目录名待改提示；`asg_scene_graph/` 全流程实测 ✓；
  `asg_data_bridge/`（2026-09-25 **C7**）与 `asg_examples/`（2026-10-08 **V5.3.1**）**均已独立可构建** ✓）。各仓 README 以**实际文件**为准，
  本文件不再重复其正文；余下 §5（版本策略）待落；
- 拆仓完成后：本文件**删除或改为指针**，同时更新 `docs/README.md` 文档地图；
- 许可证若在上游变更 → 回来更新 §「许可证核对结果」表并注明日期。
