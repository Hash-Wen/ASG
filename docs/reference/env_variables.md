# 环境变量清单 / Environment Variables

> 当前 asg 运行期读取的环境变量集中登记于此。值约定：未列默认即"未设置时不生效"。
> 远期计划：收敛进统一 Configuration（本地配置 > 环境变量 > 默认），见 `docs/decisions/backlog.md` B 项；
> 彼时本清单作为"哪些开关最终会被配置化"的索引保留。

---

## ASG_BENCH

- **语义**：开启每帧「渲染提交主体」CPU 耗时统计（`[record-bench]` 行，按后端标注），
  累计满 30 帧或退出前输出一次均值。
- **设置方式**：设置即开启（值为空/任意非空均可），如 `set ASG_BENCH=1`。
- **消费方**：`src/backend/modern_path.cpp` / `src/backend/gl_compat_path.cpp`（渲染路径构造时读一次并缓存）。
- **用法示例**：`mt_stress --count 1500 -m vk --threads 4` 前 `set ASG_BENCH=1`。

## ASG_DG_INFO

- **语义**：默认 DG（Diligent）Info 级日志降级到 asg `debug`（不显示）。设置该变量后，
  DG Info 提级为 asg `info` 显示（保留完整 DG 输出，如 Vulkan layers/extensions 清单）。
- **设置方式**：设置即开启，如 `set ASG_DG_INFO=1`。
- **消费方**：`src/backend/render_engine.cpp`（DG 日志回调 `dg_message_callback`）。
- **注意**：DG 的 WARNING/ERROR/FATAL 始终映射到 asg `warn/error/fatal`，不受本开关影响。

## ASG_SHADER_PATH

- **语义**：shader 外置资源（E.2）的搜索根目录**覆盖项**。非空时优先按
  `<ASG_SHADER_PATH>/shaders/<file>` 查找（缺省解析链见下）。
- **默认解析链**（未设置时）：exe 同目录 `shaders/` → 当前工作目录 `shaders/`。
- **消费方**：`src/backend/shader_loader.cpp`（`resolve_shader_file`；F.2 起由 `scene_pipeline.cpp` 移出共用）。
- **用法示例**：`set ASG_SHADER_PATH=D:\my_resources` 后运行各 example。
- **免重建迭代 shader**：资源默认由构建期 `copy_directory` 部署到 exe 目录，**改了 `resources/shaders/*`
  不重新构建不会生效**。调 shader 时设 `set ASG_SHADER_PATH=<repo>\resources` 即直接读源码树
  （已验证：读源码树时渲染结果与部署副本逐位一致），省去每轮重建。

---

## 命名迁移（2026-09-25，C11）：旧名**不再生效**

C2 改名时**代码侧已全部切到 `ASG_*`**（`export.h` 的 `ASG_BUILD_DLL` / `ASG_USE_DLL`、实现里的
`ASG_SHADER_PATH` / `ASG_BENCH` / `ASG_DG_INFO`），但文档一度仍写旧名 ⇒ 会把人引向**已不存在的开关**。
现按"**不兼容旧名**"定案：旧名**不再被读取**（设了没有任何效果），请改用新名。

| 旧（不再生效） | 新（当前） |
|---|---|
| `PLS_BENCH` | `ASG_BENCH` |
| `PLS_DG_INFO` | `ASG_DG_INFO` |
| `PLS_SHADER_PATH` | `ASG_SHADER_PATH` |
| `PLS_TEST_OUTPUT_DIR` | `ASG_TEST_OUTPUT_DIR`（**测试钩子**，由 `cmake/validate_gltf.cmake` 设置；库不读） |

同类**构建/配置面**也一并改名：编译宏 `ASG_BUILD_DLL` / `ASG_USE_DLL`（决定导出宏 `ASG_API`，
见 `include/asg/export.h`）；CMake 开关 `ASG_GLTF_VALIDATOR` / `ASG_REQUIRE_GLTF_VALIDATOR` /
`ASG_SHADER_SOURCE_DIR`；包配置变量 `asg_SHADER_DIR` / `asg_RUNTIME_DIR` / `asg_DIR` / `asg_VERSION`
（消费方用法见 `cmake/consumer_template/README.md`）。

---

## 通用环境变量 API（非 asg 专有）

- `asg::env(var)` / `asg::env_paths(var)`（`io/file_system`）：按平台分隔符读取环境变量/
  路径列表的通用工具。自身不绑定某个固定变量名，供需要读取其它环境变量的模块复用。
