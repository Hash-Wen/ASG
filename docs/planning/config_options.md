# 配置 / Settings 机制 设计要点 —— Configuration / Settings Mechanism

> **归属**：`roadmap_v6.md` **§B.3 技术债** 的 **`V6.16`**（**v5 期间就已明确"归档 v6"** ——
> `CHANGELOG` **C38**（2026-10-08）+ `backlog.md`「2026-10-08 复访：配置 / Options 机制」）｜
> **日期**：2026-10-15（两轮对抗审查 + 拍板 + `C0` 探针同日完成）｜
> **状态**：**`X1`~`X6` + 「链在何时被读」+ 值约定 全部已拍**（= `decisions.md` **`D106`**）；
> **`C0` 的 `P1` 探针已跑完**（2026-10-15）⇒ **B2（容器落域）/ B3（块序列化形态）随之一并拍定**（§9.3-B）。
> ⇒ **设计阶段结束**；**`C1` 已落地（2026-10-15 = `CHANGELOG` `C91`）** —— 新 `config` 域 + 链 + 文本层 +
> 名字表 + 编译期把关（`asg::Settings` / `SettingBlock`；`RenderSettings` 已登记段名 `"render"`），
> 门禁 107 → **108**（新增 `asg_config` 组）。
> ✅ **`C2` 已全部落地（同日 = `CHANGELOG` `C92`）** —— io 域新写 **JSON 版 `Input`/`Output`**
> （PIMPL ⇒ **不扩 `rapidjson` 敞口**；键序**字典序**）+ **`set<T>` / `find<T>`**（`find` = **逐键合并**，§4.3）
> + **`config::Configuration`**（env / 文件 / CLI 三层收集 → `build()` 组链；输入语法见 **§3.7**）。
> ✅ **`C3` 已全部落地（`C93` + `C94`，2026-10-15/16）** —— **首个真消费者 = Trackball**：
> `TrackballSettings` 块（段名 `"trackball"`）+ `apply_options` / `capture_options`（**判据 2 在消费者侧已钉住**）；
> **`C94` = `X6` 落地**：`WindowTraits::render_settings` 改持 **`ref_ptr<Settings>`**（默认空 ⇒ 链上没有
> `"render"` 段 ⇒ 引擎回块内默认值 ⇒ **零扰动仍是构造性**）；`RenderSettings` 补 `read`/`write` + `ASG_API`
> 成为**真配置块**；`RenderEngine::initialize*` 收链并**构造期读一次**（`A2`）；示例与两个验证工具改道。
> **`C96` = `C3` 余项收口**：命令行样板收成一份 —— `config::CommandLine`（消费式 argv，**落点 = `config` 域**）
> + `asg::backend_from_name`（token → 枚举，**唯一真源，落点 = `backend` 域**）；示例三个（`viewer` /
> `checker_texture` / `model_viewer`）+ 验证工具四个（`scene_diff` / `upload_stress` / `mt_stress` /
> `material_diff`）改道；`gl_minimal` 与 `*_probe`（DG 直链的对照实现）**有意不迁**。
> **`C97` = `C4` 落地**：`io::IoOptions` 砍 4 个零消费者字段（`V6.15`）+ Trackball **缩放下限护栏**（`V6.12` ③）。
> **`C98` = `C5` 落地**：**判据固化** —— 判据 1/4/5 改为**对每个已登记块自动跑**的模板套件（判据清单与
> `k_block_names` 用 `static_assert` 锁死 ⇒ 新块漏写判据 = **编译失败**）+ 判据 4 第三支（段内未知键）
> 由 `Settings::find<T>` 自动 `warn` 收口（§9.3-C7）。
> ✅ **`C6` 已落地（`CHANGELOG` `C99`，2026-10-16）**：io 改名 `IoOptions` —— **类 + 文件（`io_options.h` / `io_options.cpp` / `io_options_test.cpp`）+ 自由函数 `prepend_path_to_io_options_if_required`** ⇒ 本页 **`C0`~`C6` 全部完成**（余步清空）。
>
> **审查与订正记录**：两轮「攻击者→（辩护者）→裁决者」独立子代理审查。
> 第 1 轮（对象 = 本页）HIGH×1 / MEDIUM×1 / LOW×4 / rejected×8；**第 2 轮（对象 = 决策轨迹）**HIGH×1 / MEDIUM×3 / LOW×6 / rejected×4。
> 已落实的订正：① **`X3` 曾从"拍板项"降为"待探针"** ⇒ 最终**取候选 a 且保留"可后切"**；② **判据 1 补 must-differ 反向断言**（`Object::compare` 对非 Asset 类恒真，`src/core/object.cpp:112`）；
> ③ **`X6` 的判定理由**改用"双真源随 `apply_options` 出现"（与存储形态无关）。
> **三处本页回源推翻旧结论**：`extras.h` 并非通用 JSON 桥（§3.4）；io 改名**不破坏已落盘产物**（§3.1）；**`P1` 推翻"落点决定依赖敞口"的原设定**（§9.3-B2）。
> 报告落点：`.ai_scratch/adversarial_review/20261015_1455_config_options_D106.md` · `20261015_1611_决策轨迹_D106_round2.md`。
>
> **上游依据**：`backlog.md` **2026-10-08 复访** · **2026-09-08 B 条** · **2026-10-13「`RenderSettings` 的命名与归属」** ·
> `roadmap_v6.md` **§B.3 `V6.16`** · `decisions.md` **P5** / **`D106`** · `reference/env_variables.md` 第 4~5 行。
>
> **一句话**：机制**形态早就定了**（三层 + 各功能自带配置块 + 链式继承 + 对象侧统一入口）；
> 真正的价值不是"多一个配置文件"，是**把散在三处的配置来源收成一条链** —— 值类型 `RenderSettings` / 散落的 `getenv` / **每个示例各抄一份的 CLI 解析**。

---

## 0. 结论摘要（先看这个）

1. **形态无需重新设计**：`backlog.md` 2026-10-08 复访已把三层结构、链式继承、对象侧三入口、块自带稳定名写定，
   且**用户明确否掉了"胖基类"**（本机制**不引入任何基类** —— §2 末）。本页只做**核查 + 补齐 + 摆拍板点**。
2. **本次核查的新发现（与账本不符，已回写）**：`io::IoOptions` 的空转字段是 **4 个**，不是账本记的 **3 个** ——
   除 `file_cache` / 两个坐标系字段外，**`map_rgb_to_rgba_hint` 也是孤儿**（注释写"bridge 消费"，而**桥已整体摘除** = `C64`）。
3. **拍板已完成（2026-10-15 ⇒ `D106`）**：`X1`~`X6` + 「链在何时被读」+ 值约定 —— 逐条见 **§3**，值约定见 **§4**。
4. **`C0` 探针已跑完**（`P1` / `P3`；`P2` 因取候选 a 不再需要）⇒ **B2 / B3 一并拍定**（§9.3-B），**设计阶段结束**。
5. **零扰动是硬约束且可做成构造性**：不带配置文件 / 不设环境变量 ⇒ **既有全部 108 条门禁逐位不变**（同 MSAA 的 `sample_count=1` / 分帧额度的 `0` ⇒ 不靠测）。
6. **范围已闸住**：**只做最小面**（§9.1），**回来条件**见 §9.2，**`D106` 已登记**（§10.1）。

---

## 1. 现状与缺口（每条带证据）

**盘面**：现在有**三套**东西，**没有一套**是"应用级配置体系"。

| # | 现在是什么 | 证据 | 为什么不是它 |
|---|---|---|---|
| 1 | **`io::IoOptions` = IO 上下文**（不是应用配置） | `include/asg/io/io_options.h:55`（`Inherit<Object, IoOptions>`）；**活字段** = `paths` · `find_file_callback` · `check_filename_hint` · `extension_hint`（`:141`）· `reader_writers` | 它服务 `read/write` / `ReaderWriter` 分派 ⇒ **没有"层"的概念**（无 `set` / `find` / `derive`），单层单实例 |
| 2 | ~~⚠️ **4 个字段空转**（**账本记 3 个，本次实测修正**）~~ ✅ **已删（`C97`）** | 原病灶：`file_cache`（`io_options.h:99`）· `scene_coordinate_convention`（`:105`）· `format_coordinate_conventions`（`:107`）· **`map_rgb_to_rgba_hint`（`:103`）** —— 只在构造 / 拷贝构造 / `compare` 里自引用，**全仓零功能消费者**。**现状**：4 个全删（两个坐标字段**成对**），`io::IoOptions` 活字段 = `paths` · `find_file_callback` · `check_filename_hint` · `extension_hint` · `reader_writers` | 这是 `V6.15` 要收拾的东西，**也是"照 VSG 抄字段清单"的教训现场**（宿主数据桥 `C64` 已摘除，字段却留了下来） |
| 3 | **环境变量**是散落的 `getenv` | `ASG_BENCH`（`modern_path.cpp:53` / `gl_compat_path.cpp:51`）· `ASG_DG_INFO`（`render_engine.cpp:73`）· `ASG_SHADER_PATH`（`shader_loader.cpp`）；已登记 `reference/env_variables.md` | 读取**原语现成**（`asg::env` / `env_paths`），但**优先级 / 合成 / 回读全无** |
| 4 | ~~**CLI 解析每个示例各抄一份**~~ ✅ **已收口（`C96`）** | 原病灶：`parse_backend` **三份**（`viewer/main.cpp:36` / `model_viewer/main.cpp:148` / `checker_texture/main.cpp:80`）；`model_viewer` 另有 `parse_model:174` · `parse_quad:203` · `parse_threads:216` · `parse_msaa:232` · `find_option:246`。**现状**：唯一一份 = `config::CommandLine`（`asg/config/command_line.h`）+ `asg::backend_from_name`（`backend/render_engine.h`）；示例 / 工具的调用点各剩"`main` 开头读完选项" | 同样 ~20 行抄 3 遍 ⇒ **"加一个开关" = 改 N 个文件**（已消） |
| 5 | `RenderSettings` = **第一个真实配置块**，但形态是**值类型纯 struct**：无稳定名 / 无链 / 无 `apply_options` | `include/asg/state/render_settings.h`（3 字段：`sample_count` / `prep_workers` / `upload_budget_per_frame`）；载体 = `WindowTraits::render_settings`（`app/window_traits.h:47`，**内嵌副本**）→ `Viewer::traits_`（`app/viewer.h:62`） | `capture_options` 这条**输出端已有一半** —— `RenderEngine::sample_count()` ⇒ 机制是**接上**不是从零起 |
| 6 | **没有 `asg::Application`** | 全库 **0 命中** | §2 形态里的"抽象 `Application` 收口…"**尚无落点** ⇒ **明确不入本项范围**（§9.1），属独立立项 |
| 7 | **`rapidjson` 的可见面很窄** | `src/CMakeLists.txt` 里是 **PUBLIC**；但**只经 `include/asg/io/extras.h:63` 可见**（该头自陈"它**只**经本头可见 —— core / maths / nodes / state / ui 仍**零三方依赖**"） | ⇒ **真正的判据是"公共头是否暴露 `rapidjson::*`"，不是"落哪个域"**（§9.3-B2 实测） |

---

## 2. 机制形态（**已定**，此处只复述 + 落地要点）

**用户原话（`backlog:879-882`）**：

> 「我想要的是一套 **Options 机制**：各功能需要配置的，就**声明自己的配置**；如果存在**继承关系**，就**继续继承之前的配置**。」—— 并**明确否掉"胖基类"**。

**三层 + 链（`backlog:890-898`）**：

| 层 | 职责 | 形态 |
|---|---|---|
| **`Configuration`** | **输入**（未经解释的原始来源：CLI 参数字串 / JSON 文本 / 环境变量） | 只负责"把来源读成键值对"，**不认识业务块** |
| **`Settings`**（机制本体，**零业务字段**） | **可派生上下文** | `set<T>(block)` 只写本层；`find<T>()` 查本层 → 父层 → …（**这就是"继承"**）；`derive()` 派生一层（`parent = this`，**覆盖而不污染父层**） |
| **对象** | 被配置者 | 统一三入口：`apply_options(*settings)` · `update_options(block)` · `capture_options(*settings)`（**回读生效值** = 输出端） |

**优先级链 = 链的深度**：`默认 → env → 文件 → CLI` **各挂一层**，`find()` 由近及远 ⇒ 2026-09-08 B 条定的「配置文件 > 环境变量 > 默认值」**一行判定代码都不需要**。

**配置块命名**（由 `X1` 派生，`backlog:1075-1076`）：机制叫 `Settings` ⇒ **块族 = `*Settings`** —— `RenderSettings`（= **现状名，不改**）/ `TrackballSettings` / `WindowSettings` /（将来）`IoSettings`。
⚠️ 若将来 io 也要配置块，它是 **`IoSettings`（块）**，与 **`io::IoOptions`（IO 上下文类，§3.1）**是两族名字，**不冲突**。

⚠️ **本机制不引入任何基类**（`X3` = 候选 a）：块是**纯值类型 struct** + 稳定名 + **成员 `read(Input&)` / `write(Output&)`**
⇒ 与「胖基类」顾虑**无关**（那个是"所有功能的字段堆一个类"）；**且 `io` 域的 `HasReadWrite` duck-typing 会自动认这两个成员**
（`io/input.h:45-55` + 通用模板通道 `:98-109`）⇒ **不需要任何新抽象、不需要继承**（§9.3-B3 实测）。

**顺带收益（已有落点）**：`prepend_path_to_io_options_if_required`（`io/io_options.h:127`，语义 = "复制并插一条路径" = **派生一层**）⇒ 正好承载 glTF 多文件 / 嵌套引用 / `Packaged` 的 `files` 虚拟文件系统的**路径派生**。

---

## 3. 拍板结果（**全部已拍**，登记为 `decisions.md` `D106`）

| 编号 | 决定 | 依据 / 理由 |
|---|---|---|
| **`X1`** | 机制名 = **`Settings`**；**io 域那块改名为 `IoOptions`** | 用户原话「**咱们的实现已经跟 VSG 不一样了哈**」⇒ 名字以**准确**为准。影响面见 §3.1 |
| **`X2`** | 键 = **字符串短名 `k_options_name`** + **集中名字表** + **编译期双向把关** | `consteval` 查重（`static_assert`）+ concept 卡"漏登记"；段名与**类名解耦**。见 §3.2 |
| **`X3`** | 块 = **纯值类型 struct**（无基类）+ 稳定名 + **成员 `read`/`write`**；**容器只存"每段的 JSON 文本"** | **零类型擦除、零 RTTI、块保值类型**；⚠️ **接口不变 ⇒ 仍可后切**（§9.3-B1） |
| **`X4`** | **复用 io 域既有通道**（`rapidjson` 的公共头可见面**不扩**） | 用户指示「**AGENTS.md 要跟随实际情况来**」。⚠️ `extras.h` **不是**通用 JSON 桥（§3.4）；⚠️ **"落点决定敞口"的原设定已被 `P1` 推翻**（§9.3-B2） |
| **`X5`** | **Trackball + `V6.15`（4 个孤儿字段）+ `V6.12` ③（缩放下限）同批** | `roadmap_v6.md:63` 明写「`V6.15` 与 `V6.16` 是**同一处机制** ⇒ 二者同期做」 |
| **`X6`** | ✅ **已落地（`C94`）** —— **同批改**：`WindowTraits::render_settings`（内嵌副本）→ 改持 **`ref_ptr<Settings>`**；「代码提供的默认值」由**链的默认层**承担 = **默认块**语义 | `backlog:1053`；理由 = **「第二处真源」随 `apply_options` 出现**，与存储形态无关 |
| **`A2`** | **「链在何时被读」= 构造快照**；**改配置 = 重建对象，或显式再调一次 `apply_options`** | 与现状同向：`RenderEngine::Impl::sample_count_` = 构造期定的单一真源；`ASG_BENCH` 也是构造期 `getenv` 一次并缓存（`modern_path.cpp:53`） |
| **值约定** | 见 **§4** | 基本映射**沿用 D94**（`extras.h:17-23`），另补 5 条 |
| **`B2`/`B3`** | 见 **§9.3-B**（`C0`/`P1` 后裁定） | 容器落 **新 `config` 域**；块序列化 = **JSON 版 `Input`/`Output`**（属 io 域） |

### 3.1 `X1` 影响面（**回源实测**，非估算）

| # | 要改 | 实测规模 |
|---|---|---|
| 1 | `class Options` → `class IoOptions` ✅ | `include/asg/io/io_options.h`（30 处） |
| 2 | `class_name()` 返回 `"asg::Options"` → `"asg::IoOptions"` ✅ | `src/io/io_options.cpp:41` |
| 3 | `ObjectFactory` 注册 key（= `type_name<IoOptions>()`）+ 剥前缀兜底逻辑 | `src/io/object_factory.cpp`（✅ **无需改注册代码** —— key 由 `type_name<T>()` 生成、随类名自动跟随；`IoOptions` 本就**不由库默认注册**，消费方按需 `add<T>()`）|
| 4 | 散在 io 域的其它文件 | 共 **61 个文件**含 `\bOptions\b`（代码 ≈ 15 头 + 15 源 + 6 测试/示例）；✅ **本次实改 = 代码 43 个 + 文档 12 个** |
| 5 | `prepend_path_to_io_options_if_required` 等带 `options` 字样的 API | `io/io_options.h:127`（**已定**：一并改名 ✅，见 §9.3-C5）|
| 6 | 文档回写：`08_io_mapping.md`（26 处）· `backlog.md`（24）· `roadmap_v6.md`（6）· `decisions.md`（5）· `auxiliary_split.md`（7）· `gltf_export_modes.md`（5）· `docs/README.md`（2）等 | — |

✅ **关键实测结论**：`asg::Options`（改名后 `asg::IoOptions`）这个**类名只出现在代码与文档里**，**仓内没有含该类名的序列化资产** ⇒ **不破坏任何已落盘数据**（`P3` 破坏面 = **0**）⇒ 真实代价 = **机械改名**（**半天~1 天**）。
⚠️ 残余事实：`IoOptions` **只序列化 `extension_hint`**（`io_options.cpp:62-66`），4 个孤儿字段**不落盘** ⇒ `X1` 与 `X5` **互相独立**。

### 3.2 `X2` 键方案（含**编译期**防重名机制）

**决定**：块自带**短名** `k_options_name`（同时是 **JSON 段名**），并集中登记于**一张名字表**。

⚠️ 前提事实：**C++20 没有"跨 TU 的编译期全局注册表"** ⇒ 编译期查重的**唯一可行前提**是"名字在某处集中出现一次"。三条路取 **路①**：
① 短名 + **集中名字表** + `consteval` 查重 + concept 卡漏登记（**采用**）｜② `type_name<T>()` 当键（重名天然不可能，但段名**绑死类名**、改类名破配置**编译期拦不住**）✗｜③ 只在运行期查 ✗。

```cpp
inline constexpr std::array k_block_names{ std::string_view{"render"},
                                           std::string_view{"trackball"},
                                           std::string_view{"window"} };
consteval bool block_names_unique() {                 // C++20：std::sort 是 constexpr
    auto copy = k_block_names;
    std::sort(copy.begin(), copy.end());
    for (std::size_t i = 1; i < copy.size(); ++i)
        if (copy[i] == copy[i - 1]) return false;
    return true;
}
static_assert(block_names_unique(), "配置块名重复");

template<typename T>
consteval bool block_registered() {                   // 漏登记 ⇒ 编译错误
    for (auto n : k_block_names)
        if (n == std::string_view{T::k_options_name}) return true;
    return false;
}
template<typename T> concept SettingBlock = requires {
    { T::k_options_name } -> std::convertible_to<const char*>;
    requires block_registered<T>();
};
```

| 情况 | 结果 |
|---|---|
| 两个块同名 | `static_assert` **编译失败** |
| 新块忘了进表 | `Settings::set<NewBlock>` 处 **编译失败**（concept） |
| 表里留了**过期名字** | 编译期查不出 ⇒ 单测兜 |
| 改块**类名** | **段名不动** ⇒ 老配置文件照样能读 ✅ |

**顺带收益**：这张表**同时是判据 4 的"合法段名集合"** —— JSON 导入时"未知段名" = 不在表里 ⇒ fail-closed 依据免费拿到。

### 3.3 `X3` 存储（取候选 a；**"可后切"性质保留**）

| 候选 | 内容 | 判定 |
|---|---|---|
| **a（采用）** | 块 = 纯值类型 struct + 稳定名 + **成员 `read(Input&)` / `write(Output&)`**；容器只存"每段的 JSON 文本" | ✅ 零类型擦除 / 零 RTTI / 块保值类型；**且 `HasReadWrite` 自动认这两个成员 ⇒ 无新抽象**（§9.3-B3） |
| b | 容器存 `std::any` | 备选（需 `P2` 探针） |
| c | 容器存自研槽（`void*` + 函数指针） | 备选 |
| d | 块继承 `Setting : Object`，容器存 `ref_ptr<Setting>` + `cast<T>()` | ✗ 块**失去值类型身份** ⇒ `initialize*` / `WindowTraits` / `Viewer` 全要改（`backlog:1063-1065` 已预记代价） |

⚠️ **本项不是结构性拍板**：`set<T>` / `find<T>` 的**模板接口不暴露存储形态** ⇒ **接口不变、随时可后切**（`backlog:903` 同）。
⚠️ 块的 `read`/`write` 需完整 `Input`/`Output` 类型 ⇒ **声明在块头（仅前向声明 io 类型）、定义在块自己的 `.cpp`**
—— 与 `Object::read/write`（`core/object.h:140-145`）及 `state/image.cpp`·`sampler.cpp`·`material.cpp` 的既有手法**同款**。
⚠️ **块必须带 `ASG_API`**（`C93` 实测）：既然 `read`/`write` 是 out-of-line 符号就得**导出** —— 否则使用方
（示例 / 测试）在 `Settings::set<T>` / `find<T>` 处**链接不到**（实测 `LNK2019`）。导出宏**不改变**
"纯值类型 struct、无基类"的形态（只管 DLL 符号）。
⚠️ **块头若间接拉进 `observer_ptr<Window>`**（如经 `ui/pointer_event.h` → `ui/window_event.h`），
块的 `.cpp` 须显式 `#include <asg/app/window.h>`（同 `src/ui/keyboard.cpp:13`）—— 与"值类型"无关的编译期陷阱。

### 3.4 `X4` JSON 落点（**回源实测的订正**）

| ✅ 复用什么 | ❌ 不复用什么 |
|---|---|
| 「JSON 工作**落在 io 域**」 | **没有**现成的"块 → JSON"可用 ⇒ **要到 io 域新写** |
| `rapidjson` 依赖与"**确定性**"口径（字典序 + `dtoa` 最短数值表示，`extras.h:21-23`） | `extras.h` 的 `Metadata`/`kind` 模型与配置块不同构（`write_extras`/`read_extras` 签名**绑死 `Metadata`**，`extras.h:80-89`） |
| `extras_to_string` / `extras_from_string` 的"紧凑文本"先例（`extras.h:93-95`） | 缩进/美化输出（现无，`extras.h:53`） |

※ "落点"的**真实约束**已由 `P1` 澄清为"公共头不暴露 `rapidjson::*`"，与落哪个域无关 —— 见 §9.3-B2。

✅ **已落地（`C92`）**：`io/json_input.h` + `io/json_output.h`（实现走 **PIMPL**，公共头**零** `rapidjson::*`）⇒ RapidJSON 仍只经 `asg/io/extras.h` 一个头可见，**敞口未扩**。

### 3.7 输入语法（`C2` 定的**最简口径**）

`Configuration` 只认"**段名 → 段 JSON 文本**"这一种形态（**零自研解析器** —— 复用 `JsonOutput` / `JsonInput`），
三种来源只在"**怎么拿到这段文本**"上不同：

| 来源 | 形态 | 例 |
|---|---|---|
| **文件** | 顶层对象 = **段名 → 段对象** | `{"render":{"sample_count":4}}` |
| **env** | `ASG_SETTINGS_<段名大写>` = 该段的 JSON 文本 | `ASG_SETTINGS_RENDER={"sample_count":4}` |
| **CLI** | `--<段名>=<段 JSON 文本>`（`=` 形式） | `--render={"sample_count":4}` |

⚠️ **env 走"逐段查"而非"枚举全部环境变量"**：段名集合由名字表**已知且有限** ⇒ 逐个
`asg::env("ASG_SETTINGS_" + 段名大写)`。好处：跨平台**无 `environ` hack**，且**天然 fail-closed**
（名字表外的段名**不可能**从 env 进来）。

⚠️ **CLI 的未知段名"一律不碰、不 warn"**：命令行是**共享命名空间**（`-m` / 模型路径 / `--msaa`
都要从这里过）⇒ 只识别 `--<已登记段名>=…`，其余**原样留给调用方**。而**文件 / env** 里的未知段名
= 明确的配置输入写错了 ⇒ `warn` + 不生效（判据 4）。这处"来源不同、严格度不同"是刻意的。

⚠️ **为什么不做逐键 `--set render.sample_count=4`**：那需要"标量文本 → JSON 值"的**推断规则**
（`4` 是整数还是字符串？）—— 与 §4 的值约定**重复一套判定**。整段 JSON 形态**零推断**，
且三条来源**共享同一条解析路径**。

---

## 4. 值约定（JSON ↔ C++）

### 4.1 基本映射 —— **直接沿用 D94 的 `kind ↔ JSON` 表**（`io/extras.h:17-23`），**不另立一套**

| C++ 值 | JSON 表示 | 依据 |
|---|---|---|
| `bool` | JSON bool | `extras.h:18`。⚠️ **通道层例外（`C2` 实测）**：`Output`/`Input` **没有 bool 通道**（内联重载转 `int8_t`，VSG 同款设计）⇒ 配置块的布尔量在 JSON 里是**整数 `0`/`1`**；需要 `true`/`false` 的场合请用**枚举**（§4.2 第 1 条，一并拿到可读文本） |
| **整型** | **JSON integer 节点**（**不走 double** —— 避免 53 位截断） | `extras.h:18-19` |
| 浮点 | JSON number（`dtoa` 最短且**往返无损**） | `extras.h:22-23` |
| 字符串 | JSON string | 同上 |
| `VEC2/3/4` · `QUAT` · `MAT4` | **number 数组**（`mat4` **列主序 16 个**，与 glTF 一致） | `extras.h:19-20` |
| `BLOB64/128` | **base64 字符串** | `extras.h:20` |

### 4.2 本机制新增的五条（2026-10-15 拍板）

| # | 约定 | 内容 |
|---|---|---|
| 1 | **枚举** | 一律**字符串**；`to_string(E)` / `from_string` 由**枚举所在的主类域出自由函数**（几行 `switch`，**零新依赖**）。⚠️ 现有 `CoordinateConvention`（`maths/transform.h:236-242`）与 `FindFileHint`（`io/io_options.h:59-64`）**尚无** `to_string` ⇒ **若它们进配置块，须补** |
| 2 | **`Path`** | **UTF-8 字符串**（对齐 `Path::string()` 的既有口径） |
| 3 | **缺失 / `null`** | 字段**缺失** = 保持块内默认值（**不算错**）；显式 `null` ⇒ `warn` + **视为缺失** |
| 4 | ⚠️ **容器字段** | **块内不允许容器字段**（只放标量 + 定长向量/矩阵）⇒ **`io::IoOptions::format_coordinate_conventions`（`map`）天然进不了配置块** ⇒ 与 `V6.15` 处置**联动**（§9.3-C2）。**收敛（`C97`）**：该字段已按此**删除**（连同 `scene_coordinate_convention` 成对走） |
| 5 | **保留键前缀** | `_asg_`（对齐 `extras.h:72` 的 `kExtrasKindsKey = "_asg_kinds"`）；**不写 `__type`** —— `X2` 的编译期名字表已保证"段名 ↔ 类型"在本构建内唯一 |

**确定性**：键序**字典序** + `dtoa` 最短表示（`extras.h:21-23`）⇒ 判据 1 的"JSON 文本相等"**可直接做字节级断言**。
✅ **已落地（`C92`）**：`JsonOutput` 用 `std::map` 收集成员 ⇒ 字典序是**实现自带**的，**不依赖块的书写顺序**（同一块无论成员怎么排，产出文本逐字节相同）。

### 4.3 `find<T>` 的合并粒度（`C2` 细化：**逐键合并**）

**落地口径**：`find<T>()` 把链上各层的段**浅合并**（根 → 本层依次覆盖**同名键**）后反序列化，而**不是**"取最近的那一层"。

| 为什么必须逐键 | 后果 |
|---|---|
| `set<T>` 写**整段**；而**原始输入层**（文件 / env / CLI）通常只含**用户显式写的那几个键** | "文件层设 A、CLI 层设 B" 在"整段取最近层"下会**互相丢掉对方未提及的键** |
| 与用户原话"**继续继承之前的配置**"、与"**优先级 = 链的深度**"（§2）语义自洽 | 每个键**独立**由**最近**的层决定 |
| 实现落点 = `JsonInput` 的**多层叠加构造**（`match_property_name` 从**本层往前**找第一个含该键的层） | 判据 3 的牙齿（`tests/config/settings_test.cpp`）：远层值须**≠ 块成员默认值**，否则断言无判别力 |

---

## 5. 落地范围（**必须有一个真消费者**）

| 项 | 内容 | 为什么选它 |
|---|---|---|
| **主消费者 = Trackball** | ✅ **已接 6 项（`C93` + `C97`）**：3 个按钮掩码 + `zoom_scale` + `supports_throw` + **`zoom_min_distance_ratio`**（`TrackballSettings`，段名 `"trackball"`）；⬜ **12 个键位**（`KeySymbol`）待**枚举字符串化**（需 `to_string(KeySymbol)` 全套 ⇒ 独立小任务，见 §4.2 第 1 条） | 最典型的"消费者偏好" —— `backlog:314` 原话"手感常量**应外露**" |
| **第二消费者 = `RenderEngine`（`C94`）** | ✅ **已接（`X6`）**：`WindowTraits::render_settings` 持 `ref_ptr<Settings>`，`RenderEngine::initialize*` **构造期**读 `"render"` 段（3 个键）；**空链 ⇒ 块内成员默认值**（1× / 自动 worker / 不限额度）⇒ 零扰动构造性 | `X6` 的落地物 —— 消掉"第二处真源"（"代码提供的默认值"只剩块内那一份）；⚠️ 只做**构造快照**，`apply_options` / `capture_options` 无消费者**暂不做** |
| **顺带 `V6.12` ③** | ✅ **已落地（`C97`）**：**缩放下限护栏**（`zoom_min_distance_ratio`，默认 1% 参考距离；`0` = 关 = 严格 VSG 行为）—— 加即 **asg 扩展**（VSG 亦无） | 与 Trackball 同批 ⇒ **不额外开工**；④（指针捕获）跨平台未验证，**不并** |
| **顺带 `V6.15`** | ✅ **已落地（`C97`）**：4 个孤儿字段**全删**（给不出消费者） | 纪律：**字段 = 有消费者才进**；⚠️ 两个坐标字段**成对**（`NoPreference` 语义 = **不施加变换**，非"未知"，`maths/transform.h:245-246`）；`maths::CoordinateConvention` / `transform()` **留着不动**（属 maths 域自用，不在本项范围） |
| **⚙️ `X1` io 改名 `IoOptions`** | ✅ **已落地（`C99`，2026-10-16）** —— 机械改名（§3.1）：代码 43 个文件 + 文档 12 个 | 与机制本体解耦 |
| **不入链的参数（`WindowTraits` 其余字段）** | ✅ **判据已定、暂时不搬（2026-10-16）**：`native_window_handle` **机制上排除**（运行时指针，不可序列化）；`width` / `height` = 本次**实参**（多窗口 / 多离屏靶各异 ⇒ 进链即第二处真源）⇒ **不进**；`vsync` / `num_worker_threads` / `backend` = **候选**（当前各只有一处真源、无消费者；且键名进链即成对外契约）⇒ 回来条件见 `decisions/backlog.md`「2026-10-16」 | 入链判据 = 跨运行稳定 + 三层可供给 + **与实例无关** + 可 JSON 表达；⚠️ 键名即**对外契约**（§3.2 `X2` 风险）⇒ 无消费者不提前搬 |
| **明确不做** | ❌ 胖基类 · ❌ 为每个功能建配置块类并注册进 `ObjectFactory` · ❌ 配置热重载（`D83` 同款） · ❌ "键不存在也静默通过"（§7 判据 4） · ❌ **`Application` 抽象**与**跨 DSO 配置分发**（§9.1） | — |

---

## 6. 风险与已核坑点

| # | 风险 | 依据 / 处置 |
|---|---|---|
| 1 | **存储形态** | 取候选 a（§3.3）；**接口不变 ⇒ 可后切**，不阻塞 |
| 2 | ⚠️ **要新写一套 JSON 格式后端** | 属 io 域（§9.3-B3）；`extras.h` **不可直接复用**；实测同量级参照 = `ascii_in/out` **191+147** 行 / `binary_in/out` **103+81** 行 / `extras.cpp` **386** 行。✅ **已落地（`C92`）**：`io/json_output.{h,cpp}` + `io/json_input.{h,cpp}`，与 ascii/binary **并列**；对象图按 `warn + 不支持` 兜住（已知裁剪） |
| 3 | **`WindowTraits` 内嵌副本 = 第二处真源** | ✅ **已消除（`C94` = `X6`）**：改持 `ref_ptr<Settings>`，`RenderSettings` 成为链上的 `"render"` 段 ⇒ "代码提供的默认值"只剩块内那一份 |
| 4 | **开关语义** | 已拍**构造快照**（§3 `A2`）；**改配置 = 重建或显式 re-apply** |
| 5 | **零扰动是硬约束** | 不带配置文件 / 不设环境变量 ⇒ **既有 108 条门禁逐位不变**（构造性） |
| 6 | ⚠️ **真正的不可逆项 = 段名（`X2`）** | 段名 = **对外契约**；`X1` 的改名**不破坏任何已落盘产物**（§3.1）⇒ **谨慎应放在 `X2` 上** |
| 7 | **`derive()` 的引用方向** | 链是 `parent = this` 单向 ⇒ **子层持父层引用，父层绝不反持子层** |
| 8 | **上游文档口径漂移** | `AGENTS.md:284` 的「17 + 31 = 48」已随 `C90` 订正为「21 + 86 = **107**」，**`C91`（新增 `asg_config` 组）再 → 「22 + 86 = 108」**（§10.2） |
| 9 | ⚠️ **块内不得放容器字段** | §4.2 第 4 条 ⇒ 未来若要 `map`/`vector`，**必须先补一条值约定**（本机制**唯一**的表达能力边界，且已显式化） |
| 10 | **范围仍是三件打包** | ① 机制 ② io 改名 ③ JSON 格式后端 —— 已在 §8 拆成独立步 |

---

## 7. 判据设计（**先定判据，再动手**）

`V6.16` 行给的口径是「**JSON 往返 + 优先级**」⇒ 本页把它拆成 5 条（含**构造性**与**元断言**）：

| # | 判据 | 形态 | 牙齿 |
|---|---|---|---|
| 1 | **JSON 往返** | 块 → JSON 文本 → 读回 ⇒ 与原文**字节级相等**；键序确定 | ⚠️ **必须补 must-differ 反向断言**：**两个不同块 / 删掉一个键 ⇒ 输出的 JSON 文本必须不同**。理由：`Object::compare` 对非 Asset 类**恒真**（`src/core/object.cpp:112`），单靠"相等"会**假通过** |
| 2 | **优先级（链的深度）** | 四层各给**同一键的不同值** ⇒ 生效值必须**逐层压过**（`默认 < env < 文件 < CLI`）；再删掉上层 ⇒ 必须**回落到下层值**（不是回落默认） | 只有"一层时能读"的实现会**静默取默认值** ⇒ 判失败 |
| 3 | **元断言（反证）** | 链只有一层且**不设任何值** ⇒ `find<T>()` 必须失败 / 回默认；**且**把"覆盖"写成"写入父层"时，父层值必须**不变**（`derive` 不污染） | 防判据 2 退化成恒真 |
| 4 | **fail-closed** | **段名未知**（不在 `k_block_names`，§3.2）/ **段内键未知** / **类型不符** / **已知键写 `null`** ⇒ 必须 `warn` + **不生效**（**不静默**）；反向断言：故意拼错键 ⇒ 生效值**等于**不写该键 | 段名未知 = 名字表（`Configuration::add_from_text`）；段内未知键 = ✅ **`Settings::find<T>` 消费 `unconsumed_keys()`**（`C98`，§9.3-C7 收口）；`null` = `JsonInput`（**且不得**被误报为未知键，`C98` 修） |
| 5 | **零扰动（构造性）** | 不带配置文件、不设环境变量 ⇒ 既有**全部 108 条**门禁逐位不变 | 默认档 = 哨兵 ⇒ 同 MSAA / 分帧额度 |

**判据固化（`C98`）**：上表 1/4/5 原先是"**每个块各写一遍**断言"（`render` 在 `tests/config/settings_test.cpp`、`trackball` 在 `tests/app/trackball_settings_test.cpp`）⇒ **新增块漏写判据看不出来**（测试照样全绿）。现改为：

| 机制 | 落点 |
|---|---|
| **判据体 = 按块跑的模板套件**（块只提供"样本"：非默认组 / 只改**一个**键的另一组 / 两类坏输入 / 段名错拼） | `tests/config/block_judgement_test.cpp` |
| **判据清单 ↔ `k_block_names` 用 `static_assert` 锁死** ⇒ 新增配置块必须同时进两份清单，否则**编译失败** | 同上（`k_judged_names`） |
| **"warn 到底有没有发生"可断言**（判据 4 的要害是"不静默"，光断言"不生效"不够） | 同上（自带最小 `CaptureLogger` + RAII `LoggerGuard`，库不带） |
| 字段级逐键断言仍留在各块专属测试（那里知道字段名，断言更具体） | `settings_test.cpp` / `trackball_settings_test.cpp` |

---

## 8. 拆步（工时按本机口径估）

| 步 | 内容 | 前置 / 判据 | 估时 |
|---|---|---|---|
| **C0** | **探针** ✅ **已完成（2026-10-15）**：`P1`（落域 × 敞口）· `P3`（io 改名影响面）；`P2` **不再需要** | 结论见 §9.3-B / §3.1 | — |
| **C1** | ✅ **已落地（2026-10-15，`C91`）**：新 `config` 域 + `Settings`（`derive` / 链 / 文本层）+ 名字表 + 编译期把关（§3.2）；✅ `set<T>` / `find<T>` 的**类型化**接口已随 `C92` 落地（见下行） | 判据 3（不污染父层）✅ `asg_config` 组全绿 | 0.5~1 天 |
| **C2** | ✅ **已落地（2026-10-15，`C92`）**：① **JSON 版 `Input`/`Output`**（`io/json_{input,output}.{h,cpp}`，与 ascii/binary 并列；PIMPL ⇒ **敞口未扩**；键序**字典序**）· ② **`set<T>` / `find<T>`**（`find` = **逐键合并**，§4.3）· ③ **`config::Configuration`**（env / 文件 / CLI 三层收集 → `build()` 组链；**输入语法见 §3.7**）· ④ `io::split_json_sections` 拆段（顶层段名 → 段文本） | 判据 1（含 must-differ）✅ · 判据 2 ✅ · 判据 3 ✅ · 判据 4 ✅（名字表 + `unconsumed_keys`） | **2~2.5 天**（实际 ≈1.5 天） |
| **C3** | ✅ **已落地（`C93` + `C94`）**：① `TrackballSettings` 块（段名 `"trackball"`）+ `Trackball::apply_options` / `capture_options`（**判据 2 在消费者侧已钉住**，含两条实现口径 = §3.3）；② **`X6`**（`C94`）：`RenderSettings` 补 `read`/`write` + `ASG_API`（**真配置块**）+ `WindowTraits::render_settings` 改持 `ref_ptr<Settings>` + `RenderEngine::initialize*` 收链并**构造期读一次**（空链 ⇒ 块内默认值 ⇒ 零扰动**构造性**）+ `scene_diff` / `upload_stress` / 三个示例改道。③ **`C3` 余项收口（`C96`）**：命令行样板收成一份 —— `config::CommandLine` + `asg::backend_from_name`（落点见 §12 `C4`）；示例三个 + 验证工具四个改道 | 判据 2（消费者侧）✅ · 非 GPU 22/22 + **GPU 86/86** ✅（`C96` 实跑） | 1~1.5 天（已用 ≈1 天） |
| **C4** | ✅ **已落地（`C97`）**：① `V6.15` **4 个孤儿字段全删**（`file_cache` / `map_rgb_to_rgba_hint` / 两个坐标字段**成对**）+ 构造函数的坐标系默认表一并删 + `io_options.h` 去掉 `<map>` / `maths/transform.h` 依赖；② `V6.12` ③ **缩放下限护栏**（`zoom_min_distance_ratio` 默认 1% 参考距离、`0` = 关；参考距离在构造 / `set_camera` / `set_viewpoint` 刷新）+ `TrackballSettings` 第 6 键 | 门禁不变（**108**）+ 一条断言：`[zoom]` 4 段（钳住 / 方向不翻 / 设 0 即关 / 参考距离刷新）✅ · 非 GPU 22/22 + **GPU 86/86**（347.8 s）✅ | 0.5~1 天（实际 ≈0.5 天） |
| **C5** | ✅ **已落地（`C98`）**：① **判据 4 第三支收口**（`Settings::find<T>` 消费 `JsonInput::unconsumed_keys()` ⇒ 段内未知键 `warn`；§9.3-C7 的"尚未自动 warn"到此处结）② **顺带修一处真误报**（`null` 的已知键不得被报成"未识别的键"）③ **判据固化**（`tests/config/block_judgement_test.cpp`：判据 1/4/5 的**按块模板套件** + 判据清单与 `k_block_names` 用 `static_assert` 锁死 + 自带 `CaptureLogger` 断言"warn 真的发生"）④ **反证**（注掉告警 / 注掉 `null` 记账 ⇒ 4b / 4d 各自变红，已实测） | 整组门禁全绿（非 GPU 22/22 + **GPU 86/86** = 判据 5 现场证据）✅ + 新单测进非 `gpu` 组（`asg_config`）✅ | 0.5 天（实际 ≈0.5 天） |
| **C6** | ✅ **已落地（`C99`，2026-10-16）**：**io 改名 `IoOptions`**（§3.1）—— 类 + 文件（`io_options.h`/`io_options.cpp`/`io_options_test.cpp`，tag 第 2 层随之改 `[io_options]`）+ 自由函数 `prepend_path_to_io_options_if_required` + `class_name()` = `"asg::IoOptions"`；代码 **43** 个文件、文档 **12** 个 | 全仓改名后示例/工具行为不变 + 门禁全绿（非 GPU **22/22** ✅） | 0.5~1 天 |

⇒ **最小可用面 ≈ 5~7 天**。

---

## 9. 范围闸门 / 回来条件 / 待定项

### 9.1 范围闸门（**防超前**）

本项**只做最小面**（§8 `C0`~`C6`）。**明确不在本项范围**：
❌ **`asg::Application` 抽象**（§1 第 6 行：全库 **0 命中**，属**独立立项**）· ❌ **跨 DSO / 多进程的配置分发** · ❌ **无消费者的预留扩展点**（对齐 `AGENTS.md` §1.2）。

### 9.2 回来条件（**满足任一才开工**；未触发前本项**排期降序** —— 同 `D83` / `D105` 处置）

1. 出现 **`Trackball` 之外的第二个真实消费者**（现在的唯一消费者是"偏好级"）；
2. 出现 **跨 DSO / 多进程传配置**的真需求；
3. ~~**示例样板重复数再增**（现 3 份 `parse_backend`）~~ ⇒ **已收口（`C96`）**：唯一一份 = `config::CommandLine` + `asg::backend_from_name`，重复数**归零**（DG 直链的 `gl_minimal` / `*_probe` 有意保留自解析，见 `command_line.h` 文件头）。

> ℹ️ **事实记录**：三条**目前均未满足**；`D106` 记录的是**用户已拍板的形态与口径**，`C0` 探针是**设计收口**。
> 二者与"何时动手"不矛盾 —— **拍板 ≠ 排期**。

### 9.3 待定项

#### A. ✅ **已全部拍板**（§3；登记 `D106`）

#### B. ✅ **已随 `C0`/`P1` 裁定（2026-10-15）** —— 原为"待探针"

**`P1` 的核心产出：推翻了原问题设定。** 实测（`src/CMakeLists.txt:192-203` · `cmake/asg-config.cmake.in:14-20`）：

| 事实 | 依据 |
|---|---|
| `rapidjson` 之所以是 **PUBLIC**，判据是「**公共头是否暴露 `rapidjson::*`**」（`extras.h` 的签名带 `rapidjson::Value`）—— **不是"落在哪个域"** | `src/CMakeLists.txt:197-199` |
| **导出包层面与落域无关**：`find_dependency(RapidJSON CONFIG)` **已在包里**（且有"否则消费方 `LNK1104: 无法打开 RapidJSON.lib`"的实证注释） | `cmake/asg-config.cmake.in:14-20` |
| 新增域的**实际成本** ≈ 源文件登记 + `include/asg/<域>/` + `src/<域>/`；`install(DIRECTORY include/ ...)` 与 `install(EXPORT)` **自动覆盖** | `src/CMakeLists.txt:369-395` |
| `Input`/`Output` 的 **`HasReadWrite` 已支持"任意值类型 struct 的逐成员序列化"** ⇒ 块只需**成员** `read`/`write`，**不需要基类、不需要新抽象** | `io/input.h:45-55` + `:98-109` |

⇒ **裁定**：

| 编号 | 裁定 | 依据 |
|---|---|---|
| **B2 容器落哪个域** | **新开 `config` 域**（第 9 个域） | ① 依赖敞口与导出包**三者等价**（实测）⇒ 支配因素是**语义与分层**；② 分层**必须单向**：`config → io`（用其 `Input`/`Output`），而 `io` **不得**认识 `Settings`（否则成环）⇒ **`config` 持机制、`io` 只做通道**是唯一无环切法（落 `io` 域会让 `Settings` 与 `IoOptions` 同域、语义混杂；落 `core` 则受 `core` 零依赖定位约束）；③ 用户已指示「`AGENTS.md` 要跟随实际情况」⇒ 域表随实际改 |
| **B3 块序列化形态** | **JSON 版 `Input`/`Output`**（属 io 域，与 ascii / binary **并列**） | ① 复用既有抽象 ⇒ **零新类型**（`AGENTS.md` §1.6）；② `io` 域**完全不需要认识 `Settings`** ⇒ 保 B2 的单向依赖；③ 块只需成员 `read`/`write`，由 `HasReadWrite` 自动分发；④ 顺带产出"JSON = 第三种格式"的可复用能力。✅ **已落地（`C92`）**：`io/json_input.h` + `io/json_output.h`，PIMPL 隐藏 `rapidjson` ⇒ 公共头敞口**未扩**；31 个纯虚通道全部实现（数值通道模板化归并 ⇒ 实际代码量远低于 31 份手写） |

⚠️ **如实记两笔 B3 的代价**：
- 要**实现全部 31 个纯虚通道**（`Output` 16 / `Input` 15，`io/output.h:44-61` · `io/input.h:71-89`），其中**数值通道可模板化归并**；
- 还要处理**对象引用 / 对象 ID / `ObjectFactory`** 语义（`write(const Object*)` / `read()`）—— **配置块根本没有对象图** ⇒ 这几条按 `warn + 不支持` 兜住（记为已知裁剪，并入 §9.3-C6 的范围）。
- 工作量参照（**实测行数**）：`ascii_input.cpp` **191** + `ascii_output.cpp` **147**（一套 ≈ 338 行）；`binary_input.cpp` **103** + `binary_output.cpp` **81**（≈ 184 行）；`extras.cpp`（Metadata↔JSON 桥）**386** 行 ⇒ 估 **≈250~400 行**，⇒ `C2` 由 1.5 天订正为 **2~2.5 天**。

#### C. 细则（落地时定；以下为倾向）

| 编号 | 问题 | 倾向 |
|---|---|---|
| C1 | `Settings` 与 `WindowTraits` 的构造顺序 / 空链兜底 | 空链 ⇒ 用块内成员默认值 |
| C2 | `V6.15` 4 个孤儿字段逐项处置 | ✅ **已定（`C97`）**：**4 个全删**（用户拍板）—— `map_rgb_to_rgba_hint` 宿主已随桥消失、`file_cache` 无调用方、两个坐标字段**成对**走（`format_coordinate_conventions` 因 §4.2-4 本就进不了配置块）；将来多格式桥复活时按 `D102` 判据重新引入 |
| C3 | `V6.12` ③ 缩放下限的字段名 / 语义 | ✅ **已定（`C97`）**：字段 `zoom_min_distance_ratio`（`Trackball` + `TrackballSettings` 第 6 键，默认 `0.01`）；语义 = **新距离 ≥ 比例 × 参考距离**（不是焦距、不是绝对距离），参考距离在构造 / `set_camera` / `set_viewpoint` 刷新；`0` = 关 |
| C4 | 示例主循环样板落在哪个头 / 函数 | ✅ **已定（`C96`）**：**argv 解析** = `config::CommandLine`（`asg/config/command_line.h`，落 `config` 域 —— 不认识业务字段）；**token → 枚举** = `asg::backend_from_name`（`backend/render_engine.h`，与它服务的 `RenderEngine::Backend` **同域**）；**不做** `Application`（§9.1 排除） |
| C5 | io 改名的边界：文件名是否改 `io_options.h`；带 `options` 字样的 API 是否改名 | ✅ **已定（用户拍板 = `C99`）**：**文件名一并改** —— `include/asg/io/io_options.h` + `src/io/io_options.cpp` + `tests/io/io_options_test.cpp`（tag 第 2 层 = 文件面，随之改 `[io_options]`），依据 = 合仓惯例「**文件随主类型名**」（`gltf_reader_writer.h` / `render_settings.h` / `trackball_settings.h`）；**API 名跟着改** = `prepend_path_to_options_if_required` → **`prepend_path_to_io_options_if_required`**，代价 = 与 VSG `prependPathToOptionsIfRequired` 的**逐字名对照断开**（已在 `08_io_mapping.md`「Options → `IoOptions`（阶段 5）」补一条「asg 改名」）|
| C6 | 段名字符串形态 / JSON 后端的裁剪范围 | ✅ **已定（`C92`）**：段名 = **短名**（`"render"`，名字表真源）；后端**不实现对象图**（`write(const Object*)` / `read()` ⇒ warn + 跳过）；键序**字典序**（`std::map` 自带）；输入语法见 §3.7 |
| C7 | 判据 4「段内未知键」检测方式 | ✅ **已定（`C92`）**：reader 记录已读键 ⇒ `JsonInput::unconsumed_keys()`（本层 → 根去重、字典序）。✅ **收口（`C98`）**：`Settings::find<T>` 读完后**自动 warn**（消费方 = 唯一持有"文本 + 类型"两端的那个点）⇒ "尚未自动 warn" 结；同轮修掉 `null` 已知键被误报成未知键的路径 |
| C8 | 默认层怎么建 | ✅ **已定（`C92`）**：默认层**留空**（`Settings::create()` 无 parent）⇒ `find<T>` 返 `nullopt` ⇒ 消费者回**块内成员默认值**（**不**额外 `set()` 一次 ⇒ 也就没有"第二处真源"） |

---

## 10. 结论与"开工前"

**结论：`X1`~`X6` + 「链在何时被读」+ 值约定 + `B2`/`B3`** 全部拍定并登记为 **`D106`**；
**设计阶段结束** ⇒ 机制形态可直接按 §8 开工（`C0` 已完成）。

### 10.1 `D106` 记录了什么

`decisions.md` 的**收录口径** = 「仅收录用户本人明确做出 / 拍板的决策」⇒ `D106` 登记的是
**本轮 `X1`~`X6` + 「链在何时被读」+ 值约定的拍板口径本身**；`decisions.md:7` 的编号上界随之由 `D1~D100` 更正为现行；与 `roadmap_v6.md` §B.3 `V6.16` 行**双向互链**。
（`B2`/`B3` 是 `C0`/`P1` 的产出，记在本页 §9.3-B；如需进总账，另开一条。）

### 10.2 本轮同步完成的回写

`decisions.md`（`D106` —— **③ 已订正**：`to_json`/`from_json` → 成员 `read(Input&)`/`write(Output&)`；+ `:7` 编号上界）·
`backlog.md:885` **与 `:906`**（3 → 4 孤儿字段）· `AGENTS.md:284`（门禁口径 48 → **108**）/`:312`（编号上界）·
`roadmap_v6.md` §B.3 `V6.16` 行（**含工时 4.5~6.5 → 5~7 天**）/ §C.1 批次 5 · `CHANGELOG` C90 第 8、9 条 ·
`docs/README.md`（目录树「待拍板」→「已拍板」+ 状态列标题/工时/难点/探针节号）。

**`C2`（`C92`）追加回写**：`decisions.md` `D106` ③ 补"**`find` 逐键合并**"口径 · 本页 §4.1（`bool` 通道失真）/
§4.3（逐键合并）/ §3.7（输入语法）/ §3.4·§6 风险 2·§9.3-B3（JSON 后端已落地）/ §9.3-C6~C8（结清）·
`AGENTS.md`（io 域行 + 目录树加 JSON 格式；config 域行加 `Configuration`）· `CHANGELOG` `C92` ·
`roadmap_v6.md` `V6.16` 行 · `docs/README.md` 状态列。

**`C3`（`C93` + `C94`）追加回写**：`decisions.md` `D106` 落地进展 · 本页 §0 状态块 / §5 第二消费者行 /
§6 风险 3（顺带修掉悬空的 §3.6 引用）/ §8 `C3` 行 / §10.2 · `CHANGELOG` `C93` · `C94` ·
`roadmap_v6.md` `V6.16` 行 · `docs/README.md`（决策上界 `D105` → `D106` 订正 + 状态列）·
`planning/msaa.md`（`M3` 行修订 + §11 入口表）· `verification/msaa.md` §5.2。

**`C3`（`C93`）追加回写**：`decisions.md` `D106` 落地进展 + 余步 · 本页 §0 状态 / **§3.3（块须 `ASG_API` + `Window` 完整类型两条实现口径）** /
§5（Trackball 已接 6 项、12 键位待接）/ §7（**判据固化**小节）/ §8 拆步 `C3` · `C4` · `C5` · `CHANGELOG` `C93` / `C97` / `C98` · `roadmap_v6.md` / `docs/README.md`。

**`C5`（`C98`）追加回写**：§0 状态（余步 = `C6`）· §7 判据表（判据 4 第四支 + **固化小节**）· §8 `C5` 行 · §9.3-C7（"尚未自动 warn" → **自动 warn** 收口）· `CHANGELOG` `C98` · `roadmap_v6.md` 批次 5 · `docs/README.md` · `docs/verification/README.md`（`asg_config` 组新增判据固化套件）。

---

## 11. 附录：探针（`C0`）

| # | 待测 | 状态 | 结论 |
|---|---|---|---|
| **P1** | **机制落域 × `rapidjson` 敞口** | **✅ 已做（2026-10-15）** | **原设定被推翻**：敞口由"公共头是否暴露 `rapidjson::*`"决定，**与落域无关**（`src/CMakeLists.txt:192-203`；`asg-config.cmake.in:14-20` 的 `find_dependency(RapidJSON)` 已存在）⇒ `B2` 改按**语义/分层**定；另确认 `HasReadWrite` 已支持"任意值类型 struct 逐成员序列化" ⇒ `B3` = JSON 版 `Input`/`Output`。详见 §9.3-B |
| **P2** | `std::any` 跨 SHARED 库边界 | **不再需要** | `X3` 取候选 a（容器只存 JSON 文本，**零类型擦除**）；若将来后切到候选 b 再启用 |
| **P3** | io 改名影响面（`ObjectFactory` 注册 key / `class_name()` / 已落盘产物） | **✅ 已做（2026-10-15）** | `\bOptions\b` 命中 **61 个文件**（代码 ≈ 15 头 + 15 源 + 6 测试/示例）；`class_name()` = `"asg::Options"`（`src/io/io_options.cpp:41`；改名后 = `"asg::IoOptions"`）；**仓内无含该类名的序列化资产** ⇒ **破坏面 = 0**（`C99` 已兑现）。详见 §3.1 |
