# PLS 路线图 v5：四库拆分与开源发布 / Four-Repository Split & Open-Source Release

> **状态（2026-09-12）：启动准备 —— §3 六项拍板前不动工。**
> 上一里程碑 v4 已收官（`planning/roadmap_v4.md`，里程碑 F 全部完成）；本里程碑按 `decisions.md`
> **D80** 启动。**注意**：本文件目前是**方案草案**，§3 的决策未定，尚无任何目录搬迁发生。
>
> **先验决策与事实引用（不再重复论证）**：
> - `decisions.md` **D80**：四库 + FetchContent 总集（**取代**早期"examples 单独迁出"设想）；
> - `decisions.md` **D79**：验证/工具独立为 `tools/`，门禁资产不随示例出走；
> - `decisions/backlog.md` 2026-09-11「`examples/` 独立成工程（前置清单，已"试抽"探明）」——
>   已完成前置 + **剩余 6 条**（含三条实测踩出的消费方坑）；
> - v4 交付的库发布能力（`find_package(pls)` / `pls_data_bridge` 包导出 / shader 资产随库安装 /
>   install 产物自包含）→ `CHANGELOG.md`「pls 包导出」「data_bridge 包导出」两节；
> - 契约冻结（**D82** ABI core 冻结）→ 迁出摩擦不会被高频契约改动放大。

---

## 0. 背景与范围

**背景**：v4 做完后端分叉后，瓶颈从"渲染架构"转到**库的对外形态**：当前单仓承载库 + 数据桥 +
示例 + 工具 + 文档，既无法独立发布，也无从回答"陌生人能否消费"。D80 已定目标形态：

```
pls（总集，最外层）
 ├── FetchContent ──> pls_scenegraph   （库本体：场景图 / 渲染后端 / app）
 ├── FetchContent ──> pls_examples     （示例）
 └── FetchContent ──> pls_data_bridge  （数据桥）
```

**要解决的**：四仓可独立 clone / configure / build / tag；总集一条命令拉起全部；四仓在 GitHub 开源。

**范围边界（明确不做）**：

- ❌ 不重写提交历史（不做 `filter-branch` 级改写；用 `subtree split` 或新仓首提交，见 §3.5）；
- ❌ 不换构建系统（仍 CMake + vcpkg manifest），不接 vcpkg port / Conan 等分发渠道（本期只保证
  `find_package` 与 FetchContent 两条消费路径）；
- ❌ **不改任何渲染行为**：纯工程结构 + 文档，`ctest` 判据与四端对拍结果必须与 v4 一致。

---

## 1. 动工前已具备（v4 遗产，勿重复做）

| 能力 | 证据 |
|---|---|
| 库可被 `find_package(pls CONFIG REQUIRED)` 消费（`pls_DIR` / `pls_VERSION` / `pls_SHADER_DIR`） | 试抽探针三关全通；`CHANGELOG.md`「pls 包导出」节 |
| `pls_data_bridge` 包导出（含 `find_dependency(pls, assimp)` + `MAP_IMPORTED_CONFIG` 修法） | 试抽探针 2（走 vcpkg）；「data_bridge 包导出」节 |
| shader 契约资产随库安装到 `share/pls/shaders` | `pls_SHADER_DIR` 暴露 |
| `install` 产物**自包含**（`pls.dll` 运行期依赖随库装） | 同上 |
| `tools/` 已与 `examples/` 分家，且不引用 `${CMAKE_SOURCE_DIR}`（抽取预留） | **D79**；`tools/CMakeLists.txt` |
| 契约已冻结 → 迁出后不会天天"改库→装库→编示例" | **D82** |

---

## 2. 剩余前置（来自 backlog，动工前补齐）

| # | 前置项 | 状态 |
|---|---|---|
| 1 | 消费方 CMake 模板必须带 `/utf-8`（否则 pls 头文件里的 UTF-8 CJK 注释可能被解出行连接、吞代码） | ⬜ 写进模板 + README |
| 2 | DLL 拷贝策略：`$<TARGET_RUNTIME_DLLS:>` **不递归** → 整目录拷 `pls_RUNTIME_DIR` 或自带 vcpkg（否则加载期 `0xC0000135`，无可读报错） | ⬜ 写进模板 |
| 3 | 多配置生成器的未安装配置 → 生成期 `IMPORTED_IMPLIB not set` | ✅ 已在包配置修（`MAP_IMPORTED_CONFIG_<配置>` 目标属性）／⬜ 文档说明 |
| 4 | 各仓自己的 `vcpkg.json`（glfw3 / catch2 / assimp / stb） | ⬜ |
| 5 | `tools/gl_minimal` 直链 DG 四后端 → 需自带 `DILIGENT_INSTALL_DIR` 一类配置 | ⬜ |
| 6 | 搬迁本身（`git subtree split` 或 `git mv`） | ⬜ |

---

## 3. 待拍板决策（**动工前必须定**；括注为建议，非结论）

### 3.1 各仓边界与 `tools/` 归属

- `pls_scenegraph`：现 `include/` + `src/` + `resources/shaders` + `cmake/` 包模板 + `tests/`；
- `pls_data_bridge`：现 `pls_data_bridge/`（**不带** `resource/model` 大资产）；
- `pls_examples`：现 `examples/`；
- **`tools/` + `docs/` + 总集 CMake** → 建议**放总集仓**。
  **理由**：`tools/`（`scene_diff` 等）同时依赖 `pls` + `pls_data_bridge` + shader 资产，只有"同时看得见
  三仓"的地方能自然承载；且**门禁与 CI 天然同处**（陌生人 clone 总集即可 `ctest` 跑全部门禁）。
  代价：库仓不再自带对拍门禁 ✗ → 由总集 CI 承担。
  （备选：`tools/` 随 `pls_examples` 仓——语义上"下游消费者"，但示例仓因此变重。**请拍板**。）
- 命名沿用 D80（`pls_scenegraph` 虽含渲染后端不止场景图，但改名牵动 D80 / 文档 / URL → 建议不改）。

### 3.2 总集与三仓的连接方式

建议：**发布态** `FetchContent` + `GIT_TAG <tag>`（不用分支）；**开发态**保留
`FETCHCONTENT_SOURCE_DIR_<NAME>` 指向本地源码树的能力 —— 这是避免"改库→装库→编示例"摩擦的关键开关，
须写进总集 CMake 与 README。

### 3.3 CI 范围

建议：GitHub Actions（**Windows + Linux**）= 配置 + 构建 + **单元测试** + **文档断言**
（`doc_changelog_length`）；**GPU 门禁不上托管 CI**（托管 runner 无 GPU）→ `gpu` 组与四端对拍在本机 /
自托管跑，并把"谁在什么环境跑、怎么跑"写进 `docs/verification/README.md`。

### 3.4 版本策略

建议：三仓各自 semver（当前 `0.1.0`）；总集以 **tag pin**；契约变更须同步 bump 库 minor + 更新总集 pin。

### 3.5 历史与许可证

建议：`git subtree split --prefix=<dir>` **保留历史**（四仓共享拆分前的提交史，便于 blame）；许可证
——**当前仓没有 LICENSE** ✗ → 需拍板（建议 MIT 或 Apache-2.0，四仓统一，并补 `NOTICE`/第三方依赖声明）。

### 3.6 文档归属

建议：**随库**——`shader_contract.md`、`env_variables.md`、`troubleshooting/gl_backend.md`（后端能力边界
属库知识）、`resources/shaders/`；**留总集**——`decisions/`、`planning/`、`verification/`、`standards/`；
`AGENTS.md` 的编码/文档规范部分可**复制**到各仓（各仓需自己的协作约定）。

---

## 4. 步骤（拍板后执行）

| # | 步骤 | 验收 |
|---|---|---|
| V5.0 | 决策落定（§3 六项）+ 四仓 README / LICENSE / 命名定稿 | 文档就位 |
| V5.1 | `pls_scenegraph` 独立（目录切分 + `subtree split` + 独立 build / install / 包导出） | 干净 clone → build → `find_package` 探针通过 |
| V5.2 | `pls_data_bridge` 独立（包导出已具备，补 `vcpkg.json` 与资产策略） | 同上 |
| V5.3 | `pls_examples` 独立（含消费方模板：`/utf-8` + DLL 策略 + `MAP_IMPORTED_CONFIG` 说明） | 探针式示例可独立构建运行 |
| V5.4 | 总集成型（FetchContent 三仓 + `tools/` + `docs/` + CI） | 一条命令拉起三仓并跑通 `ctest` |
| V5.5 | 发布验收 + 四仓 GitHub 建库/推送/tag | §5 全绿 |

---

## 5. 验收口径（拟）

1. 四仓各自 `configure && build` 通过（Windows + Linux）；
2. 总集一条命令拉起三仓，`ctest` 通过（含 `doc_changelog_length`；`gpu` 组按环境可用性跳过并**打印跳过原因**）；
3. **陌生人判据**：不看不问，仅凭 README 从零 clone 到跑起示例成功（= 把 v4 的"试抽探针"变成对外承诺）；
4. **行为不变**：四端对拍结果与 v4 一致（本地跑 `scene_diff`）；文档链接零悬空；
5. 无新增 lint / 构建无 `error`。

---

## 6. 风险与缓解

| 风险 | 缓解 |
|---|---|
| 跨仓改动摩擦（改契约动两仓） | 契约已冻结（D82）＋ 开发态 `FETCHCONTENT_SOURCE_DIR_*` |
| 托管 CI 无 GPU → GPU 门禁无自动化 | 明确"本地/自托管跑"并写入 `verification/README.md`，不假装已覆盖 |
| 历史切分**一次性不可逆** | 先在临时目录演练切分 → 核对文件树与构建 → 再推远端 |
| 资产体积（ToyCar 6.27 MB） | 大资产随 examples/tools 侧，不进库仓 |
| 拆分后文档出现悬空链接 | 每次搬迁后全量检查 docs 链接（可加断言） |

---

## 7. 引用

`decisions.md` **D80** / **D79** / **D82**；`decisions/backlog.md` 2026-09-11 条；
`planning/roadmap_v4.md`（已收官）；`CHANGELOG.md` 两条包导出节；`verification/README.md`。
