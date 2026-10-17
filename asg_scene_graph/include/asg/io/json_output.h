#pragma once

// ---------------------------------------------------------------------------
// JSON 格式写端（`Output` 的第三种格式后端，与 ascii / binary 并列）
//
// **用途（`decisions.md` D106 的 `B3` 裁定）**：配置块（`config` 域的值类型 struct）
// 的序列化载体 —— 块只需成员 `read(Input&)` / `write(Output&)`，由 `HasReadWrite`
// 自动分发（`io/input.h:45-55` + `:98-109`）⇒ **零新抽象、零继承**。
//
// **rapidjson 敞口（`X4` 硬约束）**：本头**不暴露任何 `rapidjson::*`** —— 实现走
// PIMPL（`Impl` 在 .cpp 里定义）⇒ 公共头依赖面**不扩**（RapidJSON 仍只经
// `asg/io/extras.h` 一个头可见）。
//
// **与 ascii/binary 的形态差异（本后端特有）**：
//   - ascii/binary 是**流式**的（按写入顺序即可读回）；JSON 是**结构化**的 ⇒
//     本后端把「属性名 + 值」收集成**对象成员**，`text()` 一次产出完整文本；
//   - **键序 = 字典序**（`std::map` 天然有序）⇒ 与 `extras.h` 的"确定性"口径一致，
//     同一块无论如何书写其成员，产出文本逐字节相同 ⇒ 判据 1 可做**字节级断言**；
//   - **对象图不支持**：`write(const Object*)` ⇒ `warn` + 跳过（配置块没有对象引用）。
//
// **值约定**（设计页 §4，对齐 `extras.h:17-23`）：整型走 **JSON integer**（不走
// double，避免 53 位截断）；浮点走 `dtoa` 最短往返表示；`vec3` = number 数组；
// `std::string` / `Path` = JSON string（`Path` 走 UTF-8）；`NaN` / `Inf` ⇒ `null`
// （rapidjson 默认行为）⇒ 读侧视为缺失。
//
// ⚠️ **`bool` 说明**：`Output` 基类**没有 bool 通道**（内联重载转 `int8_t`，
//    VSG 同款设计）⇒ 配置块里的布尔量在 JSON 里表现为**整数 `0` / `1`**。
//    需要 `true` / `false` 的场合请用显式枚举（值约定 §4.2 第 1 条：枚举一律字符串）。
// ---------------------------------------------------------------------------

#include <asg/io/output.h>

#include <cstddef>
#include <memory>
#include <string>

namespace asg
{

// JSON 文本格式写端：把「属性名 + 值」序列累积成 **一个 JSON 对象**，`text()`
// 产出紧凑文本（无缩进 / 无空格，键按字典序）。
class ASG_API JsonOutput : public Output
{
public:
    JsonOutput();
    explicit JsonOutput(ref_ptr<const IoOptions> options);
    JsonOutput(const JsonOutput&) = delete;
    JsonOutput& operator=(const JsonOutput&) = delete;
    // 公共析构：与 AsciiOutput 同（格式类非 ref_ptr 侵入式管理对象，允许栈上使用）。
    ~JsonOutput() override;

    // --- 纯虚通道实现 -------------------------------------------------------
    void write_property_name(const char* property_name) override;
    void write_end_of_line() override;
    void write(size_t num, const int8_t*) override;
    void write(size_t num, const uint8_t*) override;
    void write(size_t num, const int16_t*) override;
    void write(size_t num, const uint16_t*) override;
    void write(size_t num, const int32_t*) override;
    void write(size_t num, const uint32_t*) override;
    void write(size_t num, const int64_t*) override;
    void write(size_t num, const uint64_t*) override;
    void write(size_t num, const float*) override;
    void write(size_t num, const double*) override;
    void write(size_t num, const vec3*) override;
    void write(size_t num, const std::string*) override;
    void write(size_t num, const Path*) override;
    // 对象图引用：配置块**没有**对象 ⇒ `warn` + 跳过（已知裁剪，见文件头）。
    void write(const Object* object) override;

    // --- 产出 ---------------------------------------------------------------
    // 紧凑 JSON 文本（`{"a":1,"b":2}`；键按**字典序** ⇒ 确定性）。无成员 ⇒ `{}`。
    [[nodiscard]] std::string text() const;

    // 已累积的成员数。
    [[nodiscard]] std::size_t member_count() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace asg
