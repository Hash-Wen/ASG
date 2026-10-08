# glTF-Validator（库仓稳定工具位）

本目录是**官方 Khronos glTF-Validator 的固定放置点** —— 即 `asg_scene_graph/CMakeLists.txt`
自动搜索 HINTS 的第一项 `${PROJECT_SOURCE_DIR}/.tools/gltf_validator`（见该文件 L80-87 的注释）。
`gltf_validator.exe` **本身不入库**（`.gitignore` 的 `.tools/` + 全局 `*.exe` 双重忽略），
**只有本说明文件入库**。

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

## 放好后三步自检

```bash
# 1) 工具本身能跑
asg_scene_graph/.tools/gltf_validator/gltf_validator.exe --version

# 2) 配置期应打印"发现"（否则仍是"缺失"分支 ⇒ 门禁少 7 条）
cmake --preset default
#    期望：-- glTF-Validator: <路径> ⇒ 注册外部校验用例 gltf_external_validate

# 3) 7 条官校用例在册且通过
ctest --preset default -N -LE gpu          # 期望 Total Tests: 14（缺失时为 7）
ctest --preset default -C Debug -R gltf_external_validate
```

## CI / 关键环境：别依赖目录约定

```bash
-DASG_GLTF_VALIDATOR=<绝对路径>/gltf_validator.exe   # 优先级最高（最稳）
-DASG_REQUIRE_GLTF_VALIDATOR=ON                      # 找不到 ⇒ configure 直接失败，防静默漏跑
```
