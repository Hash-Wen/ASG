# tests —— 单元测试工程

框架 **Catch2 v3**（vcpkg manifest 依赖，`Catch2::Catch2WithMain` 自带 main 入口），
由 CMake 注册进 CTest。被测库为单库 `asg`（按功能域划分 core/maths/nodes/state/io/ui/app/backend）。

## 1. 目录与文件组织

- **目录 = 被测域**：`tests/core/`、`tests/maths/`、`tests/nodes/`… 与 `include/asg/<域>/` 一一对应。
- **文件 = 被测头文件面**：`<被测文件>_test.cpp`，如 `core/array3d_test.cpp` 测 `include/asg/core/array3d.h`。
- **backend 域不设单测**：依赖 DG 设备/窗口渲染环境，成本高且不稳定，其行为由 `asg_verification/` 下的验证工具（对拍 / 基准 / 排障）验证，并以 **CTest `gpu` 组自动执行**（用例注册在 `asg_verification/CMakeLists.txt`，跑法见 §3）。
- **起步节奏**：每个测试文件先实现**一个代表性用例**（对应完整 core 的“每文件先一个测试”），
  后续深化时在文件内按需增补用例，不必重构组织。

新增测试文件即放入对应域目录即可，`tests/CMakeLists.txt` 自动收集（GLOB CONFIGURE_DEPENDS）。

## 2. 用例命名与 tag 规范

所有用例必须能**按域/按文件面/按方向**独立筛选，靠「用例名 + tag」表达，不在文件内自造元数据表：

```cpp
TEST_CASE("core/array3d.h 3D 访问/拷贝/比较", "[core][array3d][data][compare]")
```

- **用例名**：`"<域>/<被测文件> <行为描述>"`——报告与 `--list-tests` 里一眼定位。
- **tag**：三个层次，全部小写、无空格、用 `[ ]` 包裹：
  1. 域：`[core]` `[maths]` `[io]` `[nodes]` `[state]` `[ui]` `[app]`（顶层 CTest 分组按它注册）；
  2. 文件面：`[array3d]` `[external]` `[memory_slots]` `[value]`…（=“指定某个文件跑”的筛选粒度）；
  3. 方向/类别：`[data]` `[serialize]` `[read]` `[write]` `[round_trip]` `[compare]` `[reference_count]` `[metadata]` 等，描述测哪个行为面，可多个。
- 文件顶部用一段中文注释写明：被测头文件、本文件当前覆盖的用例清单（便于深化时追加）。
- 单个用例内多步断言用 `SECTION` 表达；不同行为面直接拆成多个 `TEST_CASE`。

## 3. 运行与筛选（Catch2 TestSpec）

```bash
# CTest 组
ctest --preset default -R asg_core    # 只跑 [core] 组
ctest --preset default -R asg_app     # 只跑 [app] 组（camera 的缩放投影重算）
ctest --preset default -R asg_config  # 只跑 [config] 组（Settings 的链 / 派生 + 块名把关）
ctest --preset default -R asg_all     # 全量
ctest --preset default -N             # 列出已注册测试

# GPU 集成组（**非本目录单测**：跑 asg_verification/scene_diff / dg_array_probe / ibl_probe，注册在 asg_verification/CMakeLists.txt，
#             label=gpu，**86 条**；**串行 ≈449 s**，跑法与并行取舍见 §3.1）
ctest --preset default -L gpu         # 只跑 GPU 集成组
ctest --preset default -LE gpu        # 跳过 GPU 组（只跑本目录单测，快）

# 外部校验组（**非单测**：跑官方 Khronos glTF-Validator 校我们导出的 `.gltf`；
#            注册在 tests/CMakeLists.txt，label=external，12 条、秒级）
#            ⚠️ 仅当 configure 时找到校验器才注册（顶层 CMakeLists 的 ASG_GLTF_VALIDATOR；
#               未找到 ⇒ 该用例不存在，`-LE external` 只是把"跳过"写明）
ctest --preset default -L external    # 只跑外部校验组
ctest --preset default -LE external   # 跳过外部校验组

# 直接运行二进制（bin/<配置>/asg_tests.exe），TestSpec 语法：
asg_tests "[core]"                    # 含 [core] 的用例
asg_tests "[array3d]"                 # 指定文件面（等价“按文件跑”）
asg_tests "[core][compare]"           # 单 spec 内多 tag = AND
asg_tests "[core] ~[compare]"         # 排除；多个 spec 空格分隔 = OR
asg_tests "*array3d*"                 # 用例名通配
asg_tests --list-tests                # 列出全部用例名
asg_tests --list-tags                 # 列出全部 tag
```

## 3.1 常用跑法（**默认精简**；严格 / 全量要显式发话）

`scene_diff` 自身默认**精简模式**（`--views 1`，只比正面）；而 **CTest 的 gpu 用例内部写死 `--views 3`**
（严格：绕焦点水平环 3 个方位 = 0°/120°/240°，每方位各跑一轮完整四端对拍）—— 门禁强度**不随默认值变化而降低**
（单一真源 = `asg_verification/CMakeLists.txt` 的 `_sd_gate_views`；2026-10-13 由 6 降 3，省一半时间）。
该硬约束的由来是一次真实代价：只比正面时，GL 不剔除背面导致的人物头发发黑**门禁全绿**、侧面一眼可见
（`troubleshooting/gl_backend.md` §8.10 / §8.16）。

| 场合 | 命令 | 实测成本 |
|---|---|---|
| 改一处后的日常验证 | 直接调工具：`scene_diff --scene <s> --views 1`（定向复查加 `--view-list i`） | 秒级 |
| 提交前 | `ctest --preset default -LE gpu`（单测+文档）+ `ctest --preset default -j 4 -R gpu_<受影响>` | 毫秒 + ~30 s |
| 全量（含严格）串行 | `ctest --preset default` | **≈7 min**（**113 条** = 非 GPU **23** + gpu **90**；gpu 组 **90 条 408.3 s**（2026-10-16，`C104`，含 `gpu_instancing_*` 4 条）；上一口径 = 86 条 448.9 s（2026-10-14）） |
| 全量（含严格）并行 | `ctest --preset default -j 4` | **93.8 s**（48 条时代的实测值，未随条数更新；**有假红风险**，见下） |
| 手工严格（不进 CTest） | `scene_diff --views 6 [--view-list 1,3]` | 定向 = 1/3 成本 |

**并行的取舍（`-j N`）—— 实测结论：能省 2.5×，但会偶发假红，任何红必须先单跑复核。**

- 提速是真的：8 条 `gpu_rg_*` 串行各自耗时加总 ≈108 s → `-j 4` 下 **31 s**（3.5×），8/8 与串行逐条一致。
- 假红也是真的（**实例，2026-09-15**）：35 条 `-j 4` 全量跑出 `gpu_lights` 一条红 → **单跑 12.0 s 通过**
  ⇒ 判为并行下 GPU/驱动状态争用，**不是回归**。
- **第二例（2026-10-09）**：**串行**全量 31 条跑出 `gpu_t1_mt`（多线程场景对拍）一条红 → **单跑 13.23 s 通过**
  ⇒ 同类状态争用，**不是回归**。⚠️ 本例出现在**串行**里 ⇒ "只有并行才会假红"**不成立**；规矩照旧且更该守：
  **见红一律先 `ctest -R <name>` 单跑复核**，再决定是否当回归处理。
- ⇒ 规矩：**并行只用于"快速过一遍"**；见到红**先 `ctest -R <name>` 单跑**再下结论（别把并行的红当缺陷报）。
  **提交/签收前的全量建议串行**（≈4 min）—— 全绿这件事本身要可信。

## 4. 覆盖策略备注

- core/maths/io/ui 等纯逻辑域用单元测试覆盖，目标高覆盖（90%+ 可行）。
- 序列化 round-trip 用例需要 ObjectFactory 注册被测类型与格式插件；公共注册/工具
  函数放 `tests/helpers/`（注意 CMake GLOB 会把 helpers 的 .cpp 收进测试二进制，
  公共工具应只含无 TEST_CASE 的纯函数/注册，或改显式源列表）。
- backend/DG 相关不追求单测覆盖率，用 examples + `--durations yes` 观察。
