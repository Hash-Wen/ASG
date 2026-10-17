# AGENTS.md —— `asg_scene_graph`（库本体）协作入口 / Library Repo Agent Guide

> **定位**：本文件是**库仓自带**的协作约定（`roadmap_v5` **V5.1.2** 要求随仓：`AGENTS.md` 编码约定节），
> 使本仓**独立成仓后**仍有完整的规则来源。
> **在总集内**：规范真源 = 总集根 `AGENTS.md`（本文件与之保持一致；两者冲突时以总集根为准）。
> **拆仓后**：本文件即本仓真源。
>
> **拆仓状态**：**暂缓**（`decisions.md` **D98**：单仓管理）—— 本仓当前以**目录**形态与
> `asg_data_bridge/` / `asg_examples/` / `asg_verification/` 共存于同一仓。
> ⚠️ 其中 **`asg_data_bridge/` 已是占位仓**（v6 `C64`「桥出局」，2026-10-12：实现整体摘除，
> 只剩 `README.md` + 不产出 target 的 `CMakeLists.txt`）⇒ 本仓**不再与任何桥目标发生链接关系**；
> 模型加载走库内原生 `GltfReaderWriter`，HDR 读入 / PNG 落盘走 `asg::read_hdr` / `asg::write_png`。

---

## 1. 本仓是什么

`asg` 的**库本体**：场景图（scene graph）+ 多后端渲染（Diligent Engine）+ app 层。C++20，命名空间
`asg::`，**单库 `asg`（SHARED）**，导出宏 `ASG_API`；安装后被消费的 CMake 目标为 **`asg::scenegraph`**。

九个功能域：`core` / `maths` / `nodes` / `state` / `io` / **`config`** / `ui` / `app` / `backend`。
其中 **`backend` 是唯一 include Diligent 的域**（PRIVATE，不泄漏给使用方）。

## 2. 构建 / 测试 / 门禁

**两处机器相关路径走环境变量**（不入库）：

- `VCPKG_ROOT`：vcpkg 根
- `DILIGENT_INSTALL_DIR`：Diligent install 产物目录（**必填**；未设置会以明确信息 FATAL —— 本仓**不猜**相对布局）

```bash
cmake --preset default                     # 配置（本仓自带 presets；产物 → .build/）
cmake --build --preset default --config Debug
ctest --preset default -C Debug -LE gpu    # 单元 + 官校 + 文档/审计门禁（≈秒级）
ctest --preset default -C Debug -L gpu     # GPU 集成组（需本机 GPU；≈4 分钟）
```

**门禁构成（本机实测 2026-10-09）**：单元 **5** 组（`asg_all` / `asg_core` / `asg_io` / `asg_nodes` / `asg_app`）
+ 官校 **8** 条 + 文档 **2** 条 + 审计 **2** 条 = **非 GPU 17 条**；`gpu` 组 **31** 条（**全量 48**）。

- **官校需要 `gltf_validator.exe`**，且**缺失时不注册、不报警**（`CHANGELOG` C26/C27/C28）⇒
  工具位置 = 本仓 `.tools/gltf_validator/`（见该目录 `README.md`）；关键环境用
  `-DASG_GLTF_VALIDATOR=<绝对路径>` + `-DASG_REQUIRE_GLTF_VALIDATOR=ON`，把"缺失"变成 configure **报错**。
- **对照基准**：非 GPU 组 **23** 条（本仓注册 **19** 条 = 单元 6 + external 13 + 总集独有的 4 条文档/审计）；出现 **10** 即"校验器丢了"（= 23 − 13 条官校）。
- ⚠️ **改门禁数必须同步**总集的 `docs/verification/README.md` §6（那里是"谁在什么环境跑"的对外口径）。
- GPU 组**不上托管 CI**（无 GPU）⇒ **CI 绿 ≠ 渲染没坏**，渲染回归只能本机跑。

## 3. 开发准则（8 条，优先于一切）

1. **不保留向后兼容**：全新个人项目，无历史包袱、无外部用户；过时接口直接删。（若将来有真实用户/上生产，本条改为"保持兼容"。）
2. **用满足当前需求的最简实现**：不做预防性抽象，不加多此一举的配置层。
3. **先跑通最小端到端，再往上加**：绝不为尚未完成的复杂度拆掉当前能跑的东西。
4. **模块化、关注点分离**：各组件职责单一、边界清晰（对应八个功能域）。
5. **优先成熟的、有人维护的库**（已用 Diligent Engine 即遵循此条）。
6. **先查已有依赖能做什么**，再考虑加新包。
7. **架构决策往长远做**：面向现在做简单实现，面向未来做**不堵死演进**的设计。
8. **借鉴成熟产品的已验证模式**：本项目以 **VulkanSceneGraph** 为架构参照，不从零发明。

## 4. 编码规范（强制执行）

**规范全文 = 总集 `docs/standards/cpp_project_standard.md` + 根 `.clang-format`。** 关键要点：

- **命名**：文件/目录、函数、变量/参数、常量 → `snake_case`；成员变量 → `snake_case_`（后缀 `_`）；
  类/结构体/枚举与枚举值、模板参数 → `PascalCase`；宏 → `UPPER_CASE`；
  ⚠️ **特殊个例**：`ref_ptr`（侵入式智能指针）沿用 VSG / 市场惯例小写，**例外于"类型用 PascalCase"**；
  Getter **不加** `get_` 前缀，bool 函数加 `is_` / `has_` / `can_` 前缀。
- **格式**：Google 风格 + 4 空格缩进 + `int* ptr`（指针左对齐）+ 120 列 + 大括号 Attach。
- **头文件**：`#pragma once`；include 顺序（自身 → 项目 → 第三方 → 标准库 → 系统）；禁止头文件 `using namespace`。
- **现代 C++**：RAII、`constexpr`、`noexcept`、`enum class`、`std::optional`、`std::span`、`[[nodiscard]]`、
  `override` / `final`、`= default` / `= delete`。
- **注释**：**倾向中文**，说明"**为什么**"而非"是什么"。
- ⚠️ 库内仍有历史遗留旧命名（`_camelCase` 成员等）在逐步整改 ⇒ **新代码一律遵循上述规范，不得再引入旧风格**。

### 4.1 本仓特殊约定（高于通用规范）

1. **侵入式引用计数是允许的例外**：`Object` + `ref_ptr<T>`；裸 `new` 仅允许出现在 `ref_ptr` 的受控构造点
   或工厂函数；**禁止业务逻辑散落 `new`/`delete`**；禁止在侵入式体系外混用 `std::shared_ptr` 管同一对象。
2. **错误处理策略（禁用异常）**：内部不变量/前置条件 → `assert`；可预见的运行时错误 → `Status` / `Result<T>`
   （`core/status.h`、`core/result.h`）；**必须检查所有返回值**。
3. **`noexcept` 分层使用**：`core` / `maths` / `nodes` 的纯数据、数学、引用计数代码 → 激进使用；
   `backend`（Diligent 调用、资源 I/O）→ 谨慎使用，避免误导。
4. **图形资源所有权**：Diligent 资源（`IBuffer` / `ITexture` / `IPipelineState`…）用其自带 `RefCntAutoPtr`
   管理，**仅封装在 `backend` 域内部**，不泄漏到纯数据域。
5. **数学/矩阵约定**：**列主序**（与 Diligent / Vulkan / OpenGL 一致）；`maths` 不依赖 Diligent 类型，
   需要互转时在 `backend` 显式转换。
6. **跨平台与动态库导出**：统一 `ASG_API`（`include/asg/export.h`），Windows 用 `__declspec(dllexport/dllimport)`、
   Linux/macOS 用 `__attribute__((visibility("default")))`；构建 DLL 定义 `ASG_BUILD_DLL`、使用方 `ASG_USE_DLL`、
   静态库不定义（空宏）；**模板类 / header-only 类型不加导出宏**；平台代码用 `#if defined(_WIN32)` 隔离。
7. **枚举类型选择**：纯分类标记 → `enum class`；需算术偏移（`KEY_F1 + 偏移`）、位运算（掩码）、
   字符码互转、区间比较 → 无作用域 `enum`（对齐 VSG，如 `KeySymbol` / `KeyModifier` / `ButtonMask`）。

## 5. 工作约定要点（提交与判据）

- **提交信息**：**双语**（中文 + `/ English` 摘要），前缀 `[FEAT]` / `[FIX]` / `[DOC]` / `[TEST]` / `[BUILD]`；
  中文提交信息写入临时文件后 `git commit -F <file>`（避免命令行编码问题）。
- **每步回写**：`CHANGELOG.md` 每步一条（**≤30 行** —— `doc_changelog_length` 会拦）；把结论固化成
  **会主动报警的断言**（样板：`doc_changelog_length`、`asset_tracking_audit`）。
- **判据必须能反证**：新增断言前先证明它**能失败**（历史教训：C15 / C20 / C35 都抓到过"空转断言"）。
- **临时产物**：一律写 `.ai_scratch/`（已忽略），不散落仓根。
- **不可逆动作先演练**（如 `subtree split`）；数据与判据写进文档，不留在对话里。

## 6. 文档指针（本仓自带 vs 总集）

| 内容 | 位置 |
|---|---|
| **本仓自带** | `README.md`（本仓概览 / 消费方式 / 三条"只有独立构建才暴露的坑"）、`tests/README.md`（用例命名与 tag 规范）、`cmake/`（包配置模板）、`.tools/gltf_validator/README.md` |
| **总集侧参考文档**（**独立成仓后不带**） | `docs/reference/shader_contract.md`（外部 shader 契约）、`docs/reference/env_variables.md`、`docs/troubleshooting/gl_backend.md`（后端能力边界与踩坑）、`docs/planning/*`（计划与决策）、`docs/verification/*`（验证数据表） |

> 上表总集路径按**反引号**书写而非 markdown 链接 —— 独立成仓后它们不存在，避免留悬空链接。
> （总集侧 `doc_links` 只扫根 `README.md` / `AGENTS.md` / `docs/**`，不含本文件；本文件的链接纪律靠自觉。）
