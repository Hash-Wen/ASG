# PLS 路线图 v5：四库拆分与开源发布 / Four-Repository Split & Open-Source Release

> **状态（2026-09-12）：方案已梳理，未动工。** 决策状态见 §3（MD1~MD6）：**MD3 / MD5(许可) 已拍板，
> MD2 / MD4 / MD6 按建议采纳，MD1 搁置**。**尚未发生任何目录搬迁或仓库拆分**。
> 实施由下一次会话承接 —— 开工前请先读 **§8 交接说明**。
>
> **先验决策与事实引用（不再重复论证）**：
> - `decisions.md` **D80**：四库 + FetchContent 总集（**取代**早期"examples 单独迁出"设想）；
> - `decisions.md` **D79**：验证/工具独立为 `tools/`，门禁资产不随示例出走；
> - `decisions.md` **D82**：T1 ABI core 冻结 → 迁出摩擦不会被高频契约改动放大；
> - `decisions.md` **D85**（本次新登记）：许可证 = **MIT**，四仓统一；
> - `decisions/backlog.md` 2026-09-11「`examples/` 独立成工程（前置清单，已"试抽"探明）」；
> - v4 交付的库发布能力 → `CHANGELOG.md`「pls 包导出」「data_bridge 包导出」两节。

---

## 0. 背景与范围

**背景**：v4 做完后端分叉后，瓶颈从"渲染架构"转到**库的对外形态**：当前单仓承载库 + 数据桥 + 示例 +
工具 + 文档，既无法独立发布，也无从回答"陌生人能否消费"。D80 已定目标形态：

```
pls（总集，最外层）
 ├── FetchContent ──> pls_scenegraph   （库本体：场景图 / 渲染后端 / app）
 ├── FetchContent ──> pls_examples     （示例）
 └── FetchContent ──> pls_data_bridge  （数据桥）
```

**要解决的**：四仓可独立 clone / configure / build / tag；总集一条命令拉起全部；四仓在 GitHub 开源。

**范围边界（明确不做）**：

- ❌ 不重写提交历史（不做 `filter-branch` 级改写；用 `subtree split` 或新仓首提交，见 MD5）；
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
| 契约已冻结 → 不会天天"改库→装库→编示例" | **D82** |

---

## 2. 剩余前置（来自 backlog，动工前补齐）

| # | 前置项 | 状态 |
|---|---|---|
| 1 | 消费方 CMake 模板必须带 `/utf-8`（否则 pls 头文件里的 UTF-8 CJK 注释可能被解出行连接、吞代码） | ⬜ 写进模板 + README（**V5.0**） |
| 2 | DLL 拷贝策略：`$<TARGET_RUNTIME_DLLS:>` **不递归** → 整目录拷 `pls_RUNTIME_DIR` 或自带 vcpkg（否则加载期 `0xC0000135`，无可读报错） | ⬜ 写进模板（**V5.0**） |
| 3 | 多配置生成器的未安装配置 → 生成期 `IMPORTED_IMPLIB not set` | ✅ 已在包配置修（`MAP_IMPORTED_CONFIG_<配置>` 目标属性）／⬜ 模板内说明（**V5.0**） |
| 4 | 各仓自己的 `vcpkg.json`（glfw3 / catch2 / assimp / stb） | ⬜ V5.1~V5.3 |
| 5 | `tools/gl_minimal` 直链 DG 四后端 → 需自带 `DILIGENT_INSTALL_DIR` 一类配置 | ⬜ 随 MD1 定论 |
| 6 | 搬迁本身（`git subtree split` 或 `git mv`） | ⬜ V5.1~V5.4 |

---

## 3. 里程碑内决策（MD1~MD6；状态截至 2026-09-12）

> 编号为**里程碑内局部编号**（`MD`），与 `decisions.md` 的项目级编号（D1~D85）独立，引用时须注明来源
> （与 `roadmap_v4.md` §3 同规矩）。**拍板前不动工**——当前 MD1 已按"搁置"处理，其余已可执行。

| # | 决策 | 结论 | 状态 |
|---|---|---|---|
| MD1 | **`tools/` 归属** | — | ⏸ **搁置**（2026-09-12 决议："暂不考虑"）。**不阻塞 V5.0~V5.2**；仅影响 V5.3/V5.4 的放置与 `gl_minimal` 的 DG 路径配置（§2 前置 5） |
| MD2 | **总集与三仓的连接方式** | 发布态：`FetchContent` + `GIT_TAG <tag>`（不用分支）；开发态：保留 `FETCHCONTENT_SOURCE_DIR_<NAME>` 指向本地源码树 —— 免"改库→装库→编示例"摩擦，须写进总集 CMake 与 README | ✅ 按建议采纳 |
| MD3 | **CI 范围** | Windows + Linux 托管 runner：配置 + 构建 + **单元测试** + **文档断言**（`doc_changelog_length`）；**GPU 门禁（`gpu` 组 / 四端对拍）不上托管 CI**（无 GPU）→ 本地 / 自托管跑，并把"谁在什么环境跑"写进 `docs/verification/README.md` | ✅ **已拍板（2026-09-12）** |
| MD4 | **版本策略** | 三仓各自 semver（`0.1.0` 起）；总集以 **tag pin**；契约变更须同步 bump 库 minor + 更新总集 pin | ✅ 按建议采纳 |
| MD5 | **历史与许可证** | 许可：**MIT，四仓统一**（→ `decisions.md` **D85**）。历史：`git subtree split --prefix=<dir>` **保留提交史**（便于 blame） | 许可 ✅ **已拍板**；切分方式 ⬜ 待确认（建议保史） |
| MD6 | **文档归属** | 随库：`shader_contract.md`、`env_variables.md`、`troubleshooting/gl_backend.md`（后端能力边界属库知识）、`resources/shaders/`；留总集：`decisions/`、`planning/`、`verification/`、`standards/`；`AGENTS.md` 的编码/文档规范部分**复制**到各仓 | ✅ 按建议采纳 |

**各仓边界（MD1 定论前，以下为拟定基线）**：

- `pls_scenegraph`：现 `include/` + `src/` + `resources/shaders` + `cmake/` 包模板 + `tests/`；
- `pls_data_bridge`：现 `pls_data_bridge/`（大资产如 ToyCar **不带**）；
- `pls_examples`：现 `examples/`；
- `pls`（总集）：组装用 CMake + `docs/` +（`tools/` **待 MD1**）。
- 命名沿用 D80（`pls_scenegraph` 虽含渲染后端不止场景图，改名会牵动 D80 / 文档 / 仓库 URL → 不改）。

---

## 4. 步骤（拍板后执行）

| # | 步骤 | 验收 |
|---|---|---|
| V5.0 | 消费方模板与文档：CMake 模板（`/utf-8` + DLL 策略 + `MAP_IMPORTED_CONFIG` 说明）+ `LICENSE`(MIT) + 四仓 README 骨架 | 模板可被探针工程直接套用；LICENSE 就位 |
| V5.1 | `pls_scenegraph` 独立（目录切分 + `subtree split` + 独立 build / install / 包导出） | 干净 clone → build → `find_package` 探针通过 |
| V5.2 | `pls_data_bridge` 独立（包导出已具备，补 `vcpkg.json` 与资产策略） | 同上 |
| V5.3 | `pls_examples` 独立（含 V5.0 模板落地） | 示例可独立构建运行 |
| V5.4 | 总集成型（FetchContent 三仓 + `docs/` + 门禁 + CI） | 一条命令拉起三仓并跑通 `ctest` |
| V5.5 | 发布验收 + 四仓 GitHub 建库 / 推送 / tag | §5 全绿 |

> **顺序建议**：V5.0 不依赖任何未决项（MD1 搁置也不影响）→ **首个动作从 V5.0 开始**，风险最低。
> **不可逆动作**（`subtree split` / 仓库搬迁）集中在 V5.1 之后：必须**先在临时目录演练**并核对文件树与
> 构建结果，再触碰正式仓。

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
| 跨仓改动摩擦（改契约动两仓） | 契约已冻结（D82）＋ MD2 的开发态 `FETCHCONTENT_SOURCE_DIR_*` |
| 托管 CI 无 GPU → GPU 门禁无自动化 | MD3 已明确"本地 / 自托管跑"，并写入 `verification/README.md`（**不假装已覆盖**） |
| 历史切分**一次性不可逆** | 先在临时目录演练切分 → 核对文件树与构建 → 再推远端（§4 注） |
| 资产体积（ToyCar 6.27 MB） | 大资产随 examples / 侧仓，不进库仓 |
| 拆分后文档出现悬空链接 | 每次搬迁后全量检查 docs 链接（**可加断言**，同 `doc_changelog_length` 的做法） |

---

## 7. 引用

`decisions.md` **D79** / **D80** / **D82** / **D85**；`decisions/backlog.md` 2026-09-11 条；
`planning/roadmap_v4.md`（已收官）；`CHANGELOG.md` 两条包导出节；`verification/README.md`。

---

## 8. 交接说明（供下一次会话直接开工）

**开工前必读**：本文件 §1~§5 ｜ `decisions/backlog.md` 2026-09-11「试抽探明」条（6 条剩余前置的
由来与三条实测坑）｜ `decisions.md` **D79 / D80 / D82 / D85** ｜ `docs/verification/README.md` §4
（对拍怎么跑）。

**当前仓库状态（2026-09-12）**：仍是**单仓，未做任何搬迁**；v4 已收官；`CHANGELOG.md` 已按 D84 精简
（每步 ≤30 行，**`doc_changelog_length` 断言已入库**，改动 CHANGELOG 时每次 `ctest` 会拦）；
`tools/` 与 `examples/` 已分家（D79）。

**决策状态一眼清单**

- ✅ 已定：MD3（CI 范围）、MD5 的许可（**MIT**，D85）、MD2 / MD4 / MD6（按建议采纳）；
- ⏸ 搁置：MD1（`tools/` 归属）——不影响开工，V5.0~V5.2 均可推进；
- ⬜ 待确认：MD5 的切分方式（建议 `subtree split` 保史）、**首个动作**（建议 **V5.0**）。

**首个动作（建议）**：V5.0 —— 产出消费方 CMake 模板 + `LICENSE`(MIT) + 四仓 README 骨架；**不动目录**，
风险最低，且能把 §2 的三条实测坑一次固化（`/utf-8`、DLL 不递归、`MAP_IMPORTED_CONFIG`）。

**纪律提醒（沿用 v4 教训）**：数据与判据写入 `docs/`（`CHANGELOG` 每步 ≤30 行）；结论尽量固化为
**会主动报警的断言**（样板：`doc_changelog_length`、`gpu_dgarrays_*`）；不可逆动作先演练再执行。
