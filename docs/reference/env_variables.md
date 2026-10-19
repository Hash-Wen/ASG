# 环境变量

> **现状（2026-10-19，v7 `C20`/`C21`）：运行期功能开关已全部收进配置 / 显式 API，本库只读 1 个环境变量。**

## 仍然存在的（1 个）

### `ASG_TEST_OUTPUT_DIR`

- **用途**：测试产物目录（`asg_tests` 里需要保留中间文件时用；`ctest` 的 `gltf_external_validate` 依赖它）。
- **谁读**：**只有测试**（`tests/io/gltf_test.cpp`）；**库本体不读**。
- **由谁设置**：`cmake/validate_gltf.cmake`。

## 配置机制自带的 env 入口（不是"绕过配置"）

### `ASG_SETTINGS_<段名大写>`

- `asg::Configuration` 的**默认 env 前缀**（`config/configuration.h`）：把一段 JSON 直接作为该段的值。
- 例：`ASG_SETTINGS_RENDER={"gpu_cull":1,"bench":1}`。
- 它**就是配置的一种来源**（与 JSON 文件同层），不是独立开关。

## 已删除（2026-10-19）—— 请不要再用

| 原变量 | 现在的做法 |
|---|---|
| `ASG_BENCH` | **`RenderSettings::bench`**（配置块 `"render"`，键 `bench`，`0`/`1`） |
| `ASG_DG_INFO` | **`RenderSettings::dg_info`**（同上，键 `dg_info`） |
| `ASG_GPU_CULL` | **`RenderSettings::gpu_cull`**（同上，键 `gpu_cull`） |
| `ASG_SHADER_PATH` | **`asg::set_shader_root(dir)`**（`include/asg/io/shader_path.h`；或 `RenderEngine::initialize*(..., shader_dir)`）。⚠️ 语义变了：传的是**直接含 `.hlsl` 的目录**，不再自动拼 `shaders/` |

### 为什么删

- **`ASG_BENCH` / `ASG_DG_INFO` / `ASG_GPU_CULL`**：它们是**运行期行为开关** ⇒ 归配置（`RenderSettings`），
  可被 JSON / `ASG_SETTINGS_*` / 代码设置，且有门禁覆盖。
- **`ASG_SHADER_PATH`**：它是**进程级路径**，不是行为开关。环境变量的毛病正是"进程级 + 全局污染"
  （同机多个程序、多次启动、CI 之间互相影响）。改为**显式 API**（参照 VSG 的
  `vsg::Options::paths` 显式注入思路）：由调用方在引擎初始化前设置，**不读环境**。

### 为什么 `shader_dir` 不做成配置块

`shader` 加载是**全局过程**：`shader_loader` 是自由函数，调用点散在 `ModernPipeline` /
`ScenePipeline` / `ComputePass`，且**早于任何引擎实例**。做成 per-engine 配置块会让"加载期"拿不到值；
做成进程级单例又只是把环境变量换个存放处。⇒ 采用**显式 API + 进程级语义**，并在文档里写清。

## 历史：C2 改名对照（仅供考古）

早期前缀是 `PLS_`，C2 时改为 `ASG_`：

| 旧名 | 新名 |
|---|---|
| `PLS_BENCH` | `ASG_BENCH`（已删除） |
| `PLS_DG_INFO` | `ASG_DG_INFO`（已删除） |
| `PLS_SHADER_PATH` | `ASG_SHADER_PATH`（已删除） |
| `PLS_TEST_OUTPUT_DIR` | `ASG_TEST_OUTPUT_DIR`（保留） |

同类**构建/配置面**也一并改名：编译宏 `ASG_BUILD_DLL` / `ASG_USE_DLL`（决定导出宏 `ASG_API`，见
`include/asg/export.h`）；CMake 开关 `ASG_GLTF_VALIDATOR` / `ASG_REQUIRE_GLTF_VALIDATOR` /
`ASG_SHADER_SOURCE_DIR`；包配置变量 `asg_SHADER_DIR` / `asg_RUNTIME_DIR` / `asg_DIR` / `asg_VERSION`
（这些是**构建期**变量，不是运行期环境变量）。
