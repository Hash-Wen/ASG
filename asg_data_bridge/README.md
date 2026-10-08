# asg_data_bridge

外部数据 → `asg` 纯数据（对齐 `vsgXchange`）：模型（obj / glTF / glb / fbx… 经 assimp）与图片（stb 读写）。
**静态库**，命名空间 `asg::db`（C++17 嵌套命名空间，**不并入** `asg::`）。

> ✅ **状态（2026-10-08 校正）**：本仓**已可独立构建 / 安装 / 被 `find_package` 消费** —— 自带顶层
> CMake（`project()` + C++20 + `/utf-8`）、`CMakePresets.json`、`vcpkg.json`（V5.2.2，2026-09-25 **C7**：
> manifest 安装 + 独立 build 产出 `asg_data_bridge.lib`）与包配置模板；总集内走 `add_subdirectory`、
> 独立时走 `find_package(asg)`，**同一份定义双形态**。**剩余**：V5.2.3（两种连接模式各跑通一次）/
> V5.2.5（包导出探针复跑），见 `roadmap_v5` §4.1。

## 内容

    include/asg/db/…                        # 公共头（#include <asg/db/...>）
    src/…                                   # 实现（静态库）
    cmake/asg_data_bridge-config.cmake.in   # 包配置模板（**已随仓** ✓，见 CHANGELOG C3）

## 依赖

| 依赖 | 许可证 | 备注 |
|---|---|---|
| `asg`（asg_scene_graph） | MIT | 公开头 `#include <asg/...>` |
| assimp | BSD-3-Clause | 静态库会把 PRIVATE 依赖写进导出接口 ⇒ 包配置里须 `find_dependency` |
| stb | MIT / Public Domain（双许可任选） | header-only；实现编进本静态库，公开头**不泄漏** stb |

## 消费方式（目标形态）

    find_package(asg_data_bridge CONFIG REQUIRED)   # 内部自动 find_dependency(asg, assimp)
    target_link_libraries(app PRIVATE asg_data_bridge::asg_data_bridge)

## 资产策略

✅ **已定案（2026-10-08，`roadmap_v5` V5.2.4）**：**本仓不持资产**（回归纯代码）。

- **默认资产 `ToyCar`**（CC0，5.56 MB / 11 文件）→ 随**验证仓**：`asg_verification/assets/ToyCar/`（含上游 `LICENSE.md`）；
- **`female02`**（three.js / MIT，0.71 MB / 6 文件）→ 同随验证仓：`asg_verification/assets/female02/`（**许可声明已补齐**）；
- **示例侧**弃用 `female02`，默认改用**同仓自带**的 `asg_examples/data_bridge_demo/box.obj`；
- ⇒ **零跨仓路径**：`repo_coupling_audit` 的两条历史豁免**已清零（命中 0 处）**，见 `cmake/check_coupling.cmake`。

## 许可证

**MIT**（拆仓时复制总集根的 `LICENSE`）。第三方：assimp **BSD-3-Clause**、stb **MIT / Public Domain**。
