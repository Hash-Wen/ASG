#pragma once

// ===========================================================================
// Extras —— `Metadata` ↔ glTF `extras` 的 JSON 桥（D94，2026-09-22）
//
// **定位**：元数据**侧表**（D93：宿主独占、`Object` 上只有只读 `metadata()`）↔ glTF
// `extras` 对象的双向转换层。它**不改 `Metadata`**（容器不认识 JSON）、也**不碰
// `Object::read/write`**（侧表口径），只在 io 域把「`kind` 标签驱动的类型映射」做实。
//
// **依赖（D94，用户拍板）**：JSON 层用 **rapidjson**（header-only / MIT / 已在 vcpkg）。
// 原口径「库内 + 自研零依赖」（`planning/target_format_mapping.md` TF1）已作废。
// ⚠️ 因此 `src/CMakeLists.txt` 里 RapidJSON 是 **PUBLIC** 链接（本头暴露 `rapidjson::Value`）；
// 它**只**经本头可见 —— core / maths / nodes / state / ui 仍零三方依赖。
//
// **三条硬约束**（对应用户 2026-09-18 的提案 1）：
//   ① **`kind` 驱动、不做形状推断**：`int` vs `float`、`vec3` vs "3 个数的数组" 的歧义
//      在标签层已消解（`ValueKindTraits`，M4）；
//   ② **无损**：`BOOLEAN`→bool；`SCALAR/*`→JSON number（**整型走整型节点**，避免 double 的
//      53 位截断）；`STRING`→string；`VEC2/3/4`·`QUAT`·`MAT4`→**number 数组**（`mat4` 列主序
//      16 个数，与 glTF 一致）；`BLOB/64|128`→**base64 字符串**（`value.h` 的 BLOB 注释已定此口径）；
//   ③ **确定性**：**元数据键**按 `Metadata::snapshot()` 的字典序发射（保留键 `kExtrasKindsKey`
//      固定追加在**最后**，不算入该序）；数值由 rapidjson 的 dtoa 输出
//      （最短且往返无损）⇒ 输出可直接进对拍/字节级断言。
//
// **格式契约：保留键 `kExtrasKindsKey`（= `"_pls_kinds"`）—— 读侧类型保真的载体**
//   `extras` 是纯 JSON 对象、规范里**没有** `kind` 字段，而我们的保真依赖它 ⇒ 用户拍板
//   「**(a) 写 + (b) 作回退**」：
//     (a) **写侧**在同一 extras 对象里附一张保留表 `<元数据键 → kind>`（本常量）；
//         读侧**优先**按它还原 ⇒ **自身往返类型完全保真**（`float32` 绝不会读成 `int32`，
//         `compare() == 0` 可断言）；
//     (b) **回退**：读到**没有**该保留键的 extras（= 别的工具写的）时，按**形状推断**
//         （number→`SCALAR/INT32|UINT32|INT64|UINT64|FLOAT64`、string→`STRING`、
//         array 2/3/4/16→`VEC2/3/4|MAT4`、bool→`BOOLEAN`；其余形状**跳过 + warn**）。
//         ⚠️ 回退是 **canonical 而非保真**：`float32(1.0)` 会读成 `int32(1)`、`BLOB` 与
//         `STRING` 不可辨、`QUAT` 会成 `VEC4`。
//   ⚠️ **保留键不是元数据条目**：读侧跳过、不入表；写侧若用户的元数据键**恰叫**该名字，
//      该条**跳过 + warn**（避免与保留表撞语义）。⇒ 该键名在 extras 里**保留给本桥**。
//
// **线程安全（2026-09-22 实测核查，非凭印象）**：
//   - 本桥**不引入任何跨线程共享**：每次调用只构造**局部** `Document` / `Writer` /
//     `StringBuffer`（`Document` 自带 `MemoryPoolAllocator`，与其一同是局部的）；
//   - 唯一共享的是 `Metadata` 本身，而它在 `snapshot()` 里**一次性持锁**取全表（D93 锁纪律）
//     ⇒ 与并发的 `set_entry` / `remove` 互不撕裂（`tests/io/extras_test.cpp` 有并发用例）；
//   - ⚠️ **rapidjson 自身没有进程级可变状态**：38 个包头里唯一的非 const 静态量是
//     `document.h` 里解析用的 **`thread_local` / `__declspec(thread)` 缓冲**，其注释原文即
//     "Use thread-local storage to prevent races between threads"（旧版无 thread_local 的
//     工具链会退化成**共享 static** —— 这大概是"进程级"印象的来源；MSVC/C++20 走的是
//     per-thread 分支）。但库的契约仍是 **一个 `Value`/`Document`/`Allocator` 同一时刻只能
//     一个线程访问**（内部无锁）⇒ **将来写 glTF 时不要把同一个 `Document`（含其 allocator）
//     跨线程共享**：每线程一个 Document，或外层加锁。
//
// ⚠️ **其它未做（"无消费者不补"）**：`kind == "JSON"`（自定义 T 扩展槽）**跳过 + warn**；
//   `Array*` 家族**不进 extras**（值域只 `Value` 家族）；缩进/美化输出（当前只出紧凑文本）。
//
// **与 `Metadata::write/read` 的分工**：后者是**仓库自有**的 ascii/binary 通道（服务 Object
// 持久化与测试，`{key, kind, value}` 三元组、**kind 显式写入**），本文件是**对外格式**通道。
// 两条通道并存、互不替代。
// ===========================================================================

#include <pls/core/metadata.h>
#include <pls/export.h>

#include <rapidjson/document.h> // rapidjson::Value / Document::AllocatorType（见上"依赖"）

#include <string>

namespace pls
{

// glTF `extras` 里的**保留键**：写侧在此键下附 `<元数据键 → kind>` 表，读侧据此保真还原。
// ⚠️ 该键名**保留给本桥**（不是元数据条目；同名元数据键在写侧被跳过 + warn）。
inline constexpr char kExtrasKindsKey[] = "_pls_kinds";

// --- 写侧：元数据表 → JSON -------------------------------------------------
// 把元数据表发射成 JSON **对象**写进 `out`（glTF `extras` 的值）：
// - 键序**确定**（字典序）；空表（或只有无法映射的条目）⇒ 只留空对象；
// - 值按 `value_kind()` 查表映射；**不在表内**的 kind（如扩展槽 `"JSON"`）跳过 + warn；
// - **有值发射时**追加保留键 `kExtrasKindsKey`（键 → kind 表）⇒ 供读侧保真还原。
// - `allocator` 用于建 string/array 节点（通常是目标 `rapidjson::Document` 的分配器）。
PLS_API void write_extras(const Metadata& metadata,
                          rapidjson::Value& out,
                          rapidjson::Document::AllocatorType& allocator);

// --- 读侧：JSON → 元数据表（**整表替换**语义：extras 即该对象的元数据全集）---
// - 优先按保留键 `kExtrasKindsKey` 的 kind 还原（**保真**）；
//   该键缺失/非对象 ⇒ 对每条走**形状推断**（canonical，见文件头 (b)）；
// - 未知 kind、值形状与 kind 不符、无法推断的形状 ⇒ 跳过该条 + warn（fail-closed）；
// - 入参不是 JSON 对象 ⇒ warn 后**不改动**表。保留键自身不会成为元数据条目。
PLS_API void read_extras(Metadata& metadata, const rapidjson::Value& in);

// --- 便捷（测试 / 调试 / 内联落盘）-----------------------------------------
// 整表 → **紧凑 JSON 文本**（同上"确定性"口径）。
PLS_API std::string extras_to_string(const Metadata& metadata);
// JSON 文本 → 整表（解析失败 ⇒ false + warn，表不改动）。
PLS_API bool extras_from_string(Metadata& metadata, const std::string& json);

} // namespace pls
