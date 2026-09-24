# asg 消费方工程模板 / asg Consumer Project Template

用**最小的可运行工程**演示如何以 **install 产物**消费 asg（`find_package(asg CONFIG)`），
并把 2026-09-11「试抽探针」踩过的**三条坑**一次固化。

> ✅ **状态（2026-09-14）：已落地并通过三关复跑**（**不接 vcpkg、仅用 install 产物**）——
> configure ✅ / build ✅ / run ✅（输出见 §2），运行目录含 `plsd.dll` + `glfw3.dll` + `shaders/`（13 文件）。
> **反证已做**：删掉 `plsd.dll` → **静默无输出**、退出码 **`0xC0000135`**（`STATUS_DLL_NOT_FOUND`，**无可读报错**）
> ⇒ §「坑 ②」的整目录拷贝块**不是装饰**。证据登记：`docs/verification/README.md`。

## 1. 文件

| 文件 | 说明 |
|---|---|
| `CMakeLists.txt` | 模板本体：三条坑 + `find_package` + shader 部署 + DLL 整目录拷贝 |
| `main.cpp` | 最小可运行程序（只用 `core`/`nodes`/`io`，验证 头文件 / 链接 / 运行 三关） |
| `README.md` | 本文件 |

## 2. 用法

```bash
# 1) 装 asg（在 asg 源码树里）
cmake --install .build --config Debug              # → <prefix>（默认 .install）

# 2) 把本目录拷出来，改工程名与源文件

# 3) 配置 + 构建 + 运行
cmake -S . -B build -DCMAKE_PREFIX_PATH="<prefix>"
cmake --build build --config Debug
./build/bin/Debug/my_app
```

期望输出（节选）：

```
info: asg consumer template: linked OK
info: root children = 1
```

## 3. 验收（三关 + 两个产物）

| 关 | 判据 |
|---|---|
| ① 头文件 | 配置 + 编译通过（`#include <asg/...>` 可解析） |
| ② 链接 | 链接通过（`asg.dll` 导入库符号可解析） |
| ③ 运行 | exe 能启动并打印上面两行（`asg.dll` 及其依赖在 exe 同目录） |

两个可查产物：

- `build/bin/<配置>/shaders/` —— shader 契约资产**就位**（否则运行期找不到 shader）；
- `build/bin/<配置>/asg*.dll` —— 运行期 DLL 就位（含 `asg.dll` 的动态依赖）。

**反证（建议做）**：注释掉 DLL 拷贝那一段 → 运行应报 `0xC0000135`
（**无任何可读报错**）—— 这证明该块不是装饰。

## 4. 三条坑（摘要）

| # | 坑 | 后果 | 处置 |
|---|---|---|---|
| ① | 消费方未带 `/utf-8` | asg 头里的 UTF-8 CJK 注释可能被解出末尾反斜杠 → **行连接**吞代码（报错行号还偏小） | `if(MSVC) add_compile_options(/utf-8)` |
| ② | 用 `$<TARGET_RUNTIME_DLLS:>` 拷 DLL | 它**不递归**，只给直接链接的 DLL → 加载期 `0xC0000135`，**无可读报错** | **整目录拷** `pls_RUNTIME_DIR` |
| ③ | 多配置生成器的未安装配置 | 生成期 `IMPORTED_IMPLIB not set ... "MinSizeRel"` | 包配置已用 `MAP_IMPORTED_CONFIG_<配置>` **目标属性**兜底；**消费方别去覆盖它** |

## 5. 环境变量（可选）

| 变量 | 作用 |
|---|---|
| `PLS_SHADER_PATH` | 覆盖 shader 搜索目录（默认 = **exe 同目录** `shaders/`） |
| `PLS_DG_INFO` | 回看 Diligent 的 INFO 级日志（默认已降噪到 debug） |
| `PLS_BENCH` | 输出 CPU 提交耗时统计 |

完整登记见 `docs/reference/env_variables.md`。
