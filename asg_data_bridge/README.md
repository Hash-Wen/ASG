# asg_data_bridge

外部数据 → `asg` 纯数据（对齐 `vsgXchange`）：模型（obj / glTF / glb / fbx… 经 assimp）与图片（stb 读写）。
**静态库**，命名空间 `asg::db`（C++17 嵌套命名空间，**不并入** `asg::`）。

> ⚠️ **状态（2026-09-24）**：本仓**尚未**"独立可构建" —— 当前由总集 `add_subdirectory(asg_data_bridge)`
> 构建，且不自带 `vcpkg.json` / presets（`roadmap_v5` V5.2.2 / V5.2.5 待做）。库仓 `asg_scene_graph` 已
> 先行完成这套（自带顶层 CMake + presets + manifest + 包配置 + 干净探针三关），本仓将同型复制。

## 内容

    include/asg/db/…                        # 公共头（#include <asg/db/...>）
    src/…                                   # 实现（静态库）
    resource/…                              # ⚠️ 大资产（ToyCar 6.27 MB / female02 / test_2quad）—— 归属待定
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

⚠️ **待定**（`roadmap_v5` V5.2.4）：大资产**不进库仓**；示例/测试资产放哪、由谁携带，拆仓前须定案。
现状遗留：`asg_examples` 与 `asg_verification/` 仍按相对路径 `../asg_data_bridge/resource/...` 取资产 —— 该跨仓耦合
已由 `repo_coupling_audit` 登记进**允许清单**（新增即失败），待 V5.2.4 收口。

## 许可证

**MIT**（拆仓时复制总集根的 `LICENSE`）。第三方：assimp **BSD-3-Clause**、stb **MIT / Public Domain**。
