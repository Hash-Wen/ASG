# glTF 导出模式设计（现行 · 待拍板）

> **状态**：**现行（2026-09-22 建立；命名、UUID 口径与首期已定 → 总账 `decisions.md` **D95**）**。
> 两条轴**不命名组合、自由组合**（用户拍板）；§7.1 UUID 口径已定；**首期 `{Compat, External}` +
> `{Compat, Binary}` 均已落地，且两档产物都过官方校验器**（见 §8 / `CHANGELOG.md`）。
> §7 仍待拍板：`External` 机制（**TF13**，挡 `{Native, Packaged}`）。
>
> **上游依据**：`decisions.md` **D90**（目标格式 = glTF 2.1：「2.1 优先的内部模型 + **双档输出**」）、
> **D94**（JSON 层 = rapidjson）；`planning/target_format_mapping.md` §11（2.1 特性清单）/ §16（三提案与双档）；
> `io/extras.h`（元数据 → `extras`，已落地）与 `decisions.md` **D93**（元数据侧表口径）。
>
> **规范核对（2026-09-22，已核原文）**：容器三态（**external resources** / **Data URI** / **GLB binary**）·
> 「`MAY have any number of buffers`」且**同一 asset 可混用外链与内嵌** · 「**`buffers[0]` 无 `uri` ⇒ GLB
> MUST 含一个 BIN chunk**」（且 BIN chunk 长度 **≥** buffer `byteLength`，不要求相等）· image 三种存放
> （外部 URI / data URI / **`bufferView`（`mimeType` MUST）**）· ⭐ **GLB header 的版本号只表示容器版本、
> 与 glTF JSON 版本无关**（⇒「GLB v2 容器 + glTF 2.1 JSON」合法）。
> ✅ **GLB 布局已核（2026-09-22，实现侧双侧交叉验证）**：`magic = 0x46546C67`（"glTF"）· `version = 2` ·
> header **12 B**（magic@0 / version@4 / **totalLength@8**，**小端**）· chunk 前缀 **8 B**（`chunkLength`@0 /
> `chunkType`@4）· `chunkType` = **JSON `0x4E4F534A`** / **BIN `0x004E4942`** · 数据 **4 字节对齐**，且
> **padding 计入 `chunkLength`**（JSON 侧以空格补齐）。来源 = `three.js-r185` 的 `GLTFExporter.js`（写侧）
> 与 `GLTFLoader.js`（读侧）**两侧数值一致**。⚠️ **规范 GLB 章原文仍未抓到**（抓取时该章被截断）
> ⇒ 最终以规范为准，若与上表有差异**须回写本行**。

## 1. 模式 = 两条轴的组合（不硬给六个组合起名）

| 轴 | 取值 | 依据 / 含义 |
|---|---|---|
| **语义档** `GltfProfile` | `Compat` / `Native` | D90 双档：档 B（2.0 降级）/ 档 A（2.1 完整） |
| **容器** `GltfContainer` | `External` / `Embedded` / `Binary` / `Packaged` | 规范用词：external resources / Data URI / GLB binary / 2.1 Packaging External Assets |

⇒ 六个组合（§3）**读作一句话**（「原生档 + 二进制容器」），因此无需为组合造名。

**档位语义（D90 §16.4 的降级映射）**：`Compat` 相对 `Native` 做的降级 = 多场景→单场景 ·
External Assets→内联或复制 · `boundingVolume`→`extras` · **UID→`name`** · Shapes→展开为 mesh · GLB v2。

## 2. 命名：为什么档位名不带 2.0 / 2.1

- **版本号写在它该在的地方**：`asset.version` 字段（`Compat → "2.0"`、`Native → "2.1"`）+
  `GlbVersion{Auto,V2,V3}`（**那才是真容器版本**，数字后缀在此正当）。
- **档位表达的是决策意图，不是版本**：调用者真正要回答的是"这文件**给谁读**"—— 工具链（降级）还是自己
  （原生往返）⇒ `Compat` / `Native` 命中决策点。
- **2.1 尚未发布**（`draft-2.1`，语法可能变，见 `target_format_mapping.md` §16 风险 1）：把 `21` 写进
  API 标识符等于把"版本号不变"也押上；`Native` 只是"我们的原生档"，2.1→2.2 时改的是**定义**而非名字。
- **备选（数字直白版）**：`GltfProfile{Compat20, Native21}` —— 两个信息都有，代价是值名更长。
  ⚠️ 切换只涉及**枚举值名**，其余设计不变。

## 3. 六个组合与"今天可做性"

| 组合 | 产出 | Today | 用途 |
|---|---|---|---|
| `{Compat, External}` | `.gltf` + `.bin` | ✅ | **调试默认**：JSON 可肉眼核对，可直接比对 `extras` 桥输出 |
| `{Compat, Embedded}` | `.gltf` 自包含（Data URI） | ✅ | 单文件但纯文本（**+33%**）⇒ 低优先（被 `Binary` 覆盖） |
| `{Compat, Binary}` | `.glb` **v2** | ✅ **已落地（2026-09-22）** | **分发默认**（今天工具链唯一能读的单文件）；已并入外部校验门禁 |
| `{Native, External}` | `.gltf` + `.bin`（2.1 语义） | ✅ **写侧 + 读侧均落地（2026-09-23）** | **自身往返调试**（UID ✅ / `shapes`+`boundingVolume` ✅ / `read_gltf` 往返 ✅ / Packaging 待做） |
| `{Native, Binary}` | `.glb` **v2**（容器）+ 2.1 JSON | ✅ **已落地（2026-09-28）**：容器版本与 JSON 版本**无关**（文首 ⭐）⇒ 直接复用 v2 码路；`V3`（64 位）仍拒 | 自身往返 / 单文件分发（2.1 语义） |
| `{Native, Packaged}` | `.gltf` + `files` 虚拟文件系统 | ⛔ 阻塞（§7 #2） | 有"真正共享的整棵子树"时的单文件分发 |

## 4. 正交开关（**不**单列模式）

| 开关 | 取值 | 说明 |
|---|---|---|
| `pretty_json` | `false` / `true` | 缩进美化（对拍与肉眼核对用；默认紧凑） |
| `images` | `External` / `BufferView` / `DataUri` | 规范三种均合法；`BufferView` 时 `mimeType` **必填** |
| `shared` | `Inline` / `SplitFiles` | 提案 2 分层：默认共享 mesh 映射（零成本）；`SplitFiles` **只在 `Native + Packaged` 生效**（否则无落点） |
| `extensions_required` | `true` / `false` | 用了 `KHR_*` 是否声明 `required`（strict ⇒ 老工具**拒绝整文件**） |
| `glb_version` | `Auto` / `V2` / `V3` | `Auto` = 按内容大小自动（>4 GiB 才 v3）；**v2 保底**（§11.8：导入器须双支持） |

## 5. API 草案

```cpp
// include/asg/io/gltf.h
enum class GltfProfile        { Compat, Native };
enum class GltfContainer      { External, Embedded, Binary, Packaged };
enum class GlbVersion         { Auto, V2, V3 };
enum class GltfImageStorage   { External, DataUri, BufferView };
enum class GltfSharedSubtrees { Inline, SplitFiles };

struct GltfWriteOptions
{
    GltfProfile profile   = GltfProfile::Compat;    // 默认：今天有人能读
    GltfContainer container = GltfContainer::Binary; // 默认：.glb 单文件
    GlbVersion  glb_version = GlbVersion::Auto;
    bool        pretty_json = false;
    GltfImageStorage   images = GltfImageStorage::BufferView;
    GltfSharedSubtrees shared = GltfSharedSubtrees::Inline;
    bool        extensions_required = true;
};

bool write_gltf(const ref_ptr<Object>& root, const Path& filename, const GltfWriteOptions& options = {});
```

- **与既有入口的关系**：`Object::read/write`（ascii/binary 通道）**不动**；`asg::write(object, filename,
  options)`（`io/write.h`，迁移自 VSG）是**插件派发**入口 —— glTF 写出器将来应作为 `ReaderWriter` 插件
  注册（`options->reader_writers`，阶段 7 落地，见 `08_io_mapping.md`）。
- ⚠️ **插件化后的模式传参待定**：**不能**再靠 `options->set_object("gltf_mode", …)` —— **D93 已把元数据面
  从 `IoOptions` 撤出**（`IoOptions` 现在没有 `metadata()`）⇒ 届时需定"具名选项对象"或 `IoOptions` 子类。

## 6. 明确排除

- **单出 `.bin`**：**不是** glTF 姿态 —— buffer 是裸字节，没有 JSON 无法被解释；规范里只有
  「`buffers[0]` 无 `uri`」才对应 GLB 的 BIN chunk，而「**非首元素**且无 `uri`」是 **undefined 行为**。
  若需要"只写 buffer 字节"当中间产物，那是**工具函数**，不是模式。
- **多场景**（2.1 正式弃用）· **"全内嵌"独立模式**（= `Embedded` + `images=DataUri`，开关已覆盖）。
- **运行时语义任何模式都不出**：`View` / `Viewer` / `Window` / 光栅状态（明文不进 glTF）；
  `kind="JSON"` 的元数据同理跳过 + warn（`io/extras.h` 已如此）。

## 7. 待定 / 阻塞

| # | 事项 | 阻塞什么 | 备选 |
|---|---|---|---|
| 1 | **UUID 载体** ✅ **已定（2026-09-22）**：**`Asset` 成员**（16 B，复用现成 `block128`），落盘走 `extras` | `Native` 的稳定身份与去重；`Compat` **不需要**（2.0 无 `uid`） | 见 **§7.1**（含"导出绝不自动生成""拷贝保留 UUID ⇒ 可去重"等口径）。⚠️ 原「glTF `uid` 派生 (a)/(b)/(c)」**整节作废** —— 2.1 draft 无 `uid`（七处零命中）。**实现时机**：与 `{Native, *}` 一起落（先不造无消费者的 API） |
| 2 | **`External` 机制**（TF13：是否采用 External Assets 取代自研外链；仓内已记"很可能重写"，且 `External` **零消费者**）<br>⚠️ **本轮新事实（2026-09-22 核对）**：`External` 唯一记载的用法是 VSG 注释里的 `scene->set_object("external", external)` —— **D93 撤掉 `Object::set_object` 后该用法不可编译，且值域只收 `Value` 家族 ⇒ 本类当前"连挂都挂不上"**（`external.h` 头注释已就地标注） | `{Native, Packaged}`（并间接影响"切文件"） | 采纳 / 不采纳（后者则 `Packaged` 组合消失；`External` 的去留单独拍）<br>2.1 侧形态（本轮 schema 原文已核）：顶层 `files`（"a pointer to an external file"）+ 顶层 `externalAssets`（"**references a file in the `files` array and may be instantiated by any node**"）+ node.`externalAsset`（索引，"Cannot be used together with `mesh`"） |
| 3 | ~~GLB header / chunk 布局未核~~ → ✅ **已实现侧核实**（见文首；**规范原文待补**） | ~~`Binary` 全部~~ ⇒ **已解阻（实现侧）** | 补核规范 GLB 章原文（差异则回写文首） |

### 7.1 UUID 口径（2026-09-22 定）

| 项 | 决定 / 口径 | 依据 |
|---|---|---|
| **版本** | ✅ **UUIDv7**（48-bit Unix ms + 随机） | 用户拍板。字典序 = 时间序 ⇒ **可排序 / diff / 合并友好**；代价 = 泄漏生成时间（内部资产无妨） |
| **载体** | ✅ **`Asset` 成员**（16 B，类型复用现成的 `block128`） | 用户拍板「反正是需要导出的资产，**硬一点不要紧**」⇒ `sizeof(Asset)` **32 → 48 B**（只有资产付；`Value<T>`/`Array`/`Data` 零成本）⚠️ `tests/core/footprint_test.cpp` 的 `sizeof(Asset)` 断言须同步改 |
| **落盘** | **`extras`**（经既有 `io/extras.h` 通道） | ⚠️ **`uid` 字段不存在**（见下行）⇒ 没有规范字段可写；extras 是现成通道、自身往返保真（D94） |
| **文本形态（extras 内）** | **base64url 无补齐 = 22 字符**（无损，−39% vs 36） | 本体是 128 bit，**文本只是表示法**；hex 32 字符用于调试/日志（工具函数）；36 字符仅用于**对外互操作** |
| **导出时是否自动生成** | ⛔ **绝不**（生成必须显式） | 导出自动生成 ⇒ 每次产物不同 ⇒ **破坏逐字节对拍**（本仓门禁文化） |
| **拷贝语义** | 拷贝**保留** UUID | ⇒ **导出时可据此去重**：同一资产的多份拷贝映射到**同一个** glTF `mesh`/`material`（= 提案 2「共享 mesh 映射」零成本层） |
| **生成实现** | `Asset::generate_uuid()`（v7） | `<chrono>` + `<random>`；生成器用 **`thread_local`**（避免静态生成器数据竞争） |
| ⚠️ **`uid` 核查结论（2026-09-22）** | **draft-2.1 里没有 `uid`** —— 已核七处：`node` / `glTFChildOfRootProperty` / `glTFProperty` / 根 `glTF` / `externalAsset` / `file` 六个 schema + **`ObjectModel.adoc` 全文**，**零命中**；其对象模型明说指针是"**数组下标式索引**……**不具备 UID 的唯一性/稳定性含义**" | ⇒ 原 §7 #1 的「`uid` 派生 (a)/(b)/(c)」**整节作废**（没有字段可派生）；`target_format_mapping.md` §11.4 的 UID 条已按仓规追加更正（原文留痕）。**未核**：`asset.schema.json` / `shape.schema.json` / `Specification.adoc` 正文 |
| ⚠️ **实现时机** | **与 `{Native, *}` 一起落** | `Compat`（2.0）用不到 UUID ⇒ 现在加就是"没有消费者的 API"（本仓口径）；若为编辑器/跨会话身份急需，可提前 |

## 8. 首期子集与验收口径（建议）

**首期 = `{Compat, External}` + `{Compat, Binary}`**：零 2.1 依赖、今天可被工具链读、**共用同一份 JSON
发射逻辑**（`.glb` 只是"12B 头 + 两 chunk"）。

| # | 验收项 | 判据 |
|---|---|---|
| 1 | **extras 往返** | `Metadata` → 各实体 `extras` → 读回，`Metadata::compare == 0`（底座已在 `io/extras.h`） |
| 2 | **可被第三方读**（唯一真判据） | ✅ **已落成 CTest 门禁（2026-09-22）**：产物交**官方 Khronos glTF-Validator** 判卷 —— `{Compat, External}` 实测 **`numErrors=0 / numWarnings=0 / numInfos=1`**（唯一 Info = `UNUSED_OBJECT` @ `/meshes/0/primitives/0/attributes/TEXCOORD_0`）。原始形态仍保留：由 Blender / three.js loader 打开 |
| 3 | **二进制布局** | GLB 头 / 两 chunk / 4 字节对齐 **逐字节断言**；`asset.version` 与 `extensionsUsed` 字段断言 |

> **验收项 2 的执行方式（2026-09-22 落地，已扩到两档）**：`ctest -L external` **三条**用例 ——
> ① `gltf_external_validate`（`.gltf` / `{Compat, External}`）与 ② `…_glb`（`.glb` / `{Compat, Binary}`）：
> 清工作目录 → 跑 `[io][gltf]` 产样本（`ASG_TEST_OUTPUT_DIR` 令测试**保留**产物 ⇒ 不另造"样本导出 API"）→
> **解析报告断言 `numErrors == 0`**（不只信退出码）。**两档产物均 0 error**（`numInfos=1` = 无贴图仍导 UV）。
> ③ `gltf_external_validate_negative`（**元用例**）：把 `.gltf` 产物 `POSITION` 索引改越界 ⇒ **必须报错**，
> 反证"判据非空转"（对齐 `gpu_t1_params_identity` 做法；GLB 内改文本会破坏 chunk 长度 ⇒ 变异只在纯文本形态做）。
> 实现 = `cmake/validate_gltf.cmake`（fail-closed）；开关 = `ASG_GLTF_VALIDATOR` + `ASG_REQUIRE_GLTF_VALIDATOR`；
> **未装工具的机器不注册该用例**（照常 `ctest` 全绿）。
> **工具**：官方预编译 `gltf_validator-2.0.0-dev.3.10-win64.zip`（Apache-2.0，Dart AOT ⇒ 零运行时依赖）；
> ⚠️ 它**只校 glTF 2.0 + GLBv2** —— 这恰好是 Compat 两档的形态。
> **2.1（`Native` 档）的判据 —— 用户拍板（2026-09-22）**：**不引入任何第三方校验**（原话「2.1 别人也读不了」）
> ⇒ 自研轻量校验即可、**甚至可以不校验**；2.1 侧判据 = 自身 round-trip（`Metadata`/几何 `compare() == 0`）
> + 需要时自研检查。⇒ 原"2.1 校验选型核实"（`sourcemeta/jsonschema` / `microsoft/glTF-SDK` / `cgltf_validate`）**全部作废**。
>
> **2.1 写侧首步（2026-09-23 落地）**：`{Native, External}` = `asset.version = "2.1"` + 身份落
> `extras._asg_uuid`（保留键，base64url 22 字符；`Asset` 新增 16 B `block128` 载体 —— **绝不自动生成**、
> **拷贝保留** ⇒ 导出可据此把多份拷贝映射到同一实体）。`{Native, Binary}`（需 GLB v3）与
> `{Native, Packaged}`（需 `files` + External Assets）仍**显式拒绝**。
> ✅ **`boundingVolume` 已落（2026-09-23）**，且**原文实核**推翻了"内联盒"的预期：2.1 的
> `node.boundingVolume` = `{shape:<索引>, rotation?, scale?, translation?}`（TRS 在**节点本地空间**、
> 默认恒等、仅 `shape` 必填），几何在**顶层 `shapes[]`**（`{type:"box", box:{size:[3]}}`：轴对齐、
> **居中原点**、各轴尺寸 `> 0`）⇒ 与 `Shapes` **耦合**；`Compat`（2.0）档两者都不出。
> 已落地范围 = **每个节点**（几何叶子取顶点 AABB；**组节点取各子节点子树盒的并集** ⇒ "父包住后代"
> 由构造保证；平面子树某轴尺寸 0 ⇒ fail-closed 跳过；子树内无几何 ⇒ 静默省略）。
> ⚠️ shape 只做 `box`（`sphere` / `capsule` / `cylinder` / `plane` 未做 —— box 已够表达 AABB）。
> ✅ **`read_gltf` 已落地（2026-09-23）⇒ "2.1 判据 = 自身往返"兑现**：写出 → 读回（`.gltf` / `.glb` 两容器）
> → 结构 / `extras` 元数据 /（Native 档）身份一致 → **同路径重写逐字节一致**；派生字段
> （`shapes` / `boundingVolume`）**不读回**、由重算覆盖。

> 与 §7 #3 联动：验收项 3 依赖"GLB 章已核"，故**先做 `{Compat, External}`**（纯 JSON + `.bin`，无容器布局），
> 再补 `{Compat, Binary}`。
