# tests —— 单元测试工程

框架 **Catch2 v3**（vcpkg manifest 依赖，`Catch2::Catch2WithMain` 自带 main 入口），
由 CMake 注册进 CTest。被测库为单库 `pls`（按功能域划分 core/maths/nodes/state/io/ui/app/backend）。

## 1. 目录与文件组织

- **目录 = 被测域**：`tests/core/`、`tests/maths/`、`tests/nodes/`… 与 `include/pls/<域>/` 一一对应。
- **文件 = 被测头文件面**：`<被测文件>_test.cpp`，如 `core/array3d_test.cpp` 测 `include/pls/core/array3d.h`。
- **backend 域不设单测**：依赖 DG 设备/窗口渲染环境，成本高且不稳定，其行为由 `tools/` 下的验证工具（对拍 / 基准 / 排障）验证，并以 **CTest `gpu` 组自动执行**（用例注册在 `tools/CMakeLists.txt`，跑法见 §3）。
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
ctest --preset default -R pls_core    # 只跑 [core] 组
ctest --preset default -R pls_all     # 全量
ctest --preset default -N             # 列出已注册测试

# GPU 集成组（**非本目录单测**：跑 tools/scene_diff，注册在 tools/CMakeLists.txt，label=gpu，≈34s）
ctest --preset default -L gpu         # 只跑 GPU 集成组
ctest --preset default -LE gpu        # 跳过 GPU 组（只跑本目录单测，快）

# 直接运行二进制（bin/<配置>/pls_tests.exe），TestSpec 语法：
pls_tests "[core]"                    # 含 [core] 的用例
pls_tests "[array3d]"                 # 指定文件面（等价“按文件跑”）
pls_tests "[core][compare]"           # 单 spec 内多 tag = AND
pls_tests "[core] ~[compare]"         # 排除；多个 spec 空格分隔 = OR
pls_tests "*array3d*"                 # 用例名通配
pls_tests --list-tests                # 列出全部用例名
pls_tests --list-tags                 # 列出全部 tag
```

## 4. 覆盖策略备注

- core/maths/io/ui 等纯逻辑域用单元测试覆盖，目标高覆盖（90%+ 可行）。
- 序列化 round-trip 用例需要 ObjectFactory 注册被测类型与格式插件；公共注册/工具
  函数放 `tests/helpers/`（注意 CMake GLOB 会把 helpers 的 .cpp 收进测试二进制，
  公共工具应只含无 TEST_CASE 的纯函数/注册，或改显式源列表）。
- backend/DG 相关不追求单测覆盖率，用 examples + `--durations yes` 观察。
