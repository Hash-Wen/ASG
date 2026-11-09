# 贡献指南

> 本文件面向**人类贡献者**。AI 代理的作业规约见 `AGENTS.md`（两者内容不同，不要混用）。
> 项目定位与技术概述见 `README.md`。

## 1. 环境要求

| 项 | 要求 |
|---|---|
| OS | **Windows 10/11 x64**（当前唯一验证平台，Linux 见 `docs/planning/roadmap_v8.md` §B.11） |
| 编译器 | **Visual Studio 2022**（MSVC v143） |
| 构建 | **CMake ≥ 3.24**（与根 `cmake_minimum_required` 一致；preset 用到 `inherits` / `${presetName}`） |
| 依赖 | `vcpkg`（manifest 模式，见 `vcpkg.json`） |
| Diligent | **预编译 install 产物**（不在 vcpkg 里，见 `docs/decisions/decisions.md` D99） |
| GPU | 需要支持 **Vulkan / D3D12 / D3D11 / OpenGL** 任一；四端对拍需要四者都可用 |

两个机器相关的环境变量（**不入库**，需自行设置）：

```powershell
$env:VCPKG_ROOT          = 'D:\path\to\vcpkg'
$env:DILIGENT_INSTALL_DIR = 'D:\path\to\DiligentEngine\install'   # 可选，未设时按仓根相邻布局找
```

## 2. 构建与测试

**一键脚本**（检查前置 → 配置 → 构建 → 冒烟测试）：

```powershell
.\scripts\bootstrap.ps1              # Debug + 跑 [core] 冒烟
.\scripts\bootstrap.ps1 -Config Release
.\scripts\bootstrap.ps1 -SkipTests   # 只构建
```

手动步骤：

```powershell
# 配置（生成 .build/）
cmake --preset default

# 构建
cmake --build .build --config Debug -j

# 单元测试（CPU，分五组）
foreach ($t in @('[core]','[nodes]','[io]','[app]','[config]')) {
    .\.build\bin\Debug\asg_tests.exe $t
}

# GPU 四端对拍（内部串行：`RESOURCE_LOCK asg_gpu_device`）
ctest --test-dir .build -C Debug -L gpu --output-on-failure
```

**只建库本体**（最快，跳过示例与验证）：`cmake --preset default -DASG_BUILD_EXAMPLES=OFF -DASG_BUILD_VERIFICATION=OFF`

> ⚠️ **仓内 `.ps1` 必须存成「UTF-8 with BOM」**：PowerShell 5.1 对**无 BOM** 的 UTF-8 会按 ANSI（GBK）读，
> 中文注释里的字节会撞掉引号配对，报「字符串缺少终止符」「`<` 运算符保留」之类**看不出因果**的错。
> 本地验证语法（不执行）：
>
> ```powershell
> $e = $null; $t = $null
> [System.Management.Automation.Language.Parser]::ParseFile((Resolve-Path 'scripts\bootstrap.ps1').Path, [ref]$t, [ref]$e) | Out-Null
> if ($e.Count) { $e | ForEach-Object { "L$($_.Extent.StartLineNumber): $($_.Message)" } } else { 'OK' }
> ```

## 3. 提交前自检

- [ ] 单元测试五组全绿（`[core]` / `[nodes]` / `[io]` / `[app]` / `[config]`）
- [ ] 改动涉及渲染 → 跑 `ctest -L gpu`
- [ ] 改了 `include/asg/nodes/*.h` 的**成员类型或顺序** → **`--clean-first` 全量重编**（增量构建对内联函数里折进的成员偏移跟踪不可靠，症状是「编译过、回归绿、运行时把 double 当指针」，详见 `docs/decisions/backlog.md` 2026-11-04）
- [ ] `CHANGELOG.md` 有条目（格式见下）

## 4. 提交约定

**一次提交只做一件事**，并回答三个问题（写进 `CHANGELOG.md` 的条目即可）：

1. **为什么改**（问题/缺口）
2. **改了什么**（落点文件与关键设计）
3. **怎么验证的**（测试名 / 实测数据；**没跑的要写明没跑**）

`CHANGELOG.md` 条目格式：

```markdown
## [v8 C9] 一句话标题

**日期**：YYYY-MM-DD ｜ **性质**：**功能 / 性能 / 数据 / 工程**（落点域）｜ **验证**：✅ 全量 669 / 165 / 2313 / 95 / 180；<其它证据>

- 关键改动（含「为什么这么设计」）
- 踩过的坑（如果有，写清症状与处置）
```

## 5. 文档纪律（重要）

本项目把**文档漂移**当作真问题治理（曾连续三次把「已收官」写成「待做」）。规矩：

| 文档 | 只说 |
|---|---|
| 代码 | **现状**的唯一权威 |
| `docs/decisions/backlog.md` | 已拍板但未实施的方向（**不写步骤**） |
| `docs/decisions/open_issues.md` | 遗留问题索引（一句话 + 出处 + 状态） |
| `docs/planning/roadmap_vN.md` | 排期与候选清单 |

**一个能力项收官，必须回写所有引用它的文档**（`CHANGELOG` → `backlog` → `open_issues` → `roadmap`）。
**其余文档引用、不复制**数值和状态 —— 复制就会漂移。

## 6. 代码风格

- 遵循仓根 `.clang-format` / `.clang-tidy` / `.editorconfig`
- 注释写**为什么**，不写**是什么**（代码本身已经说明「是什么」）
- 数值/状态类事实只写一处；其它地方引用

## 7. 不要做的事

- 不引入「无消费者」的抽象（没有调用方的接口、没有使用场景的配置项）
- 不在诊断开关里改变渲染路径（关掉诊断必须逐位不变）
- 不用 `printf` 做每帧日志（同步 I/O 曾把帧率从 239 打到 10）
