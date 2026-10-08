# glTF-Validator（库仓稳定工具位）

本目录是**官方 Khronos glTF-Validator 的固定放置点** —— 即 `asg_scene_graph/CMakeLists.txt`
自动搜索 HINTS 的第一项 `${PROJECT_SOURCE_DIR}/.tools/gltf_validator`（见该文件 L80-87 的注释）。
`gltf_validator.exe` **本身不入库**（`.gitignore` 的 `.tools/` + 全局 `*.exe` 双重忽略），
**只有本说明文件入库**。

> ✅ **已就位（2026-10-08）**：本目录含 `gltf_validator.exe`（**5,520,896 B**）= 官方
> `gltf_validator-2.0.0-dev.3.10-win64.zip` 解压产物，以及包内 `LICENSE` / `NOTICES`（**Apache-2.0**）。
> 自检：`gltf_validator.exe --version` ⇒ `glTF 2.0 Validator, version 2.0.0-dev.3.10` ✓

## 为什么放这里，而不是 `.ai_scratch/`

- `.ai_scratch/` 按 `AGENTS.md` **§7-8** 是**一次性 / 可丢弃**的临时区。2026-10-08 实测代价：
  校验器原放在 `.ai_scratch/gltfval/`，被清理后 **7 条 `gltf_external_validate*` 用例静默不注册**
  （非 GPU 组 14 → **7**）且**不报警** —— 见 `CHANGELOG.md` **C26** 边界、`docs/decisions/backlog.md`
  「2026-10-08：glTF-Validator 缺失」条。
- 本目录以 `PROJECT_SOURCE_DIR` 锚定 ⇒ **库仓独立构建**与**被伞仓 `add_subdirectory` 纳入**
  两种布局**都命中这一份**（无需在伞仓根另放；也满足 V5.1.1 跨仓耦合审计：不去够伞仓根）。

## 放什么

官方预编译包解压出的 **`gltf_validator.exe`**：

- 包名 `gltf_validator-2.0.0-dev.3.10-win64.zip`（Khronos glTF-Validator）
- 许可 **Apache-2.0**；**Dart AOT 单文件 ⇒ 零运行时依赖**
- 下载 / 用法指引另见 `asg_scene_graph/cmake/validate_gltf.cmake` 注释与
  `docs/planning/gltf_export_modes.md` §8（验收项 2「可被第三方读」）

**本次实际取值（2026-10-08，可作再下载时的比对锚点）**：zip **2,320,898 B**（= 官方资产清单字节数）

```
SHA256 = C5068F51205DEEDC28ACC3529EE7E11EE60E853454F673093398EBA80142202C
SHA512 = 923E66AAB00146FFAE1B545BF606C28B4F3F05476EB4BDDFAC6F3283760202D956C18A30E9983D0796388737F94B0FC33E6FDF0722E42F6DFC0B512C619A4885
```

⚠️ **本机下载通道（2026-10-08 实测，代价两条失败命令）**：shell **无直连外网** —— `curl` 连
`github.com:443` 直接超时；但**系统代理只配在 WinINET**
（`HKCU\Software\Microsoft\Windows\CurrentVersion\Internet Settings`：`ProxyEnable=1` /
`ProxyServer=127.0.0.1:7890`），而 **`curl` 默认不读 WinINET**。⇒ 用 **`Invoke-WebRequest`**
（PowerShell 5.1 走 WinINET，实测下载成功且字节数与官方清单一致），或显式 `curl -x 127.0.0.1:7890`。
（同一教训已记入 `AGENTS.md` §7-12。）

## 放好后三步自检（2026-10-08 已实跑 ✓）

```bash
# 1) 工具本身能跑
asg_scene_graph/.tools/gltf_validator/gltf_validator.exe --version

# 2) 配置期应打印"发现"（否则仍是"缺失"分支 ⇒ 门禁少 7 条）
cmake --preset default
#    期望：-- glTF-Validator: <路径> ⇒ 注册外部校验用例 gltf_external_validate

# 3) 7 条官校用例在册且通过
ctest --preset default -N -LE gpu          # 期望 Total Tests: 16（缺失校验器时为 9）
ctest --preset default -C Debug -R gltf_external_validate
```

**本次实测结论**：① `--version` ⇒ `glTF 2.0 Validator, version 2.0.0-dev.3.10` ✓；
② 配置期打印 `-- glTF-Validator: <路径> ⇒ 注册外部校验用例 gltf_external_validate` ✓（**发现链已被实证，非假设**）；
③ `ctest -N -LE gpu` = **14** ✓（缺失时 7）；④ 7 条 `gltf_external_validate*` = **7/7 Passed**（1.69s）✓。

## CI / 关键环境：别依赖目录约定

```bash
-DASG_GLTF_VALIDATOR=<绝对路径>/gltf_validator.exe   # 优先级最高（最稳）
-DASG_REQUIRE_GLTF_VALIDATOR=ON                      # 找不到 ⇒ configure 直接失败，防静默漏跑
```
