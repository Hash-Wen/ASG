#pragma once

// ---------------------------------------------------------------------------
// JSON 格式读端（`Input` 的第三种格式后端，与 ascii / binary 并列）
//
// **用途（`decisions.md` D106 的 `B3` 裁定）**：配置块的反序列化载体 —— 块只需成员
// `read(Input&)` / `write(Output&)`，由 `HasReadWrite` 自动分发（`io/input.h:45-55`）。
//
// **rapidjson 敞口（`X4` 硬约束）**：本头**不暴露任何 `rapidjson::*`** —— 实现走
// PIMPL（`Impl` 在 .cpp 里定义）⇒ 公共头依赖面**不扩**。
//
// **键匹配语义（与 ascii 的关键差异）**：ascii 是**顺序**匹配（`name value` 流），
// JSON 是**按键查**⇒ 块的成员顺序无关、且**字段缺失天然表现为 `match` 返回 false**
// （= 保持块内默认值，值约定 §4.2 第 3 条）。显式 `null` ⇒ `warn` + **视为缺失**。
//
// **多层叠加（链式继承的落地）**：构造可接收**多个** JSON 文档（顺序 = 链的
// **根 → 本层**）；`match_property_name` 从**本层往前**找第一个含该键的层
// ⇒ **逐键继承**（近层覆盖远层的同名键），而非"整段级"取值 —— 否则"文件层设 A、
// CLI 层设 B"会互相覆盖掉对方未提及的键。
//
// **fail-closed（判据 4）**：解析失败 / 类型不符 / 值形状不匹配 ⇒ `warn` +
// **不改动目标**（不静默通过）。`unconsumed_keys()` 给出"段内未被认领的键"
// ⇒ 未知键检测（细则 §9.3-C7）的现成依据。
//
// ⚠️ **对象图不支持**：`read()`（按类名建对象）⇒ `warn` + 返回空（配置块没有对象引用）。
// ---------------------------------------------------------------------------

#include <asg/io/input.h>

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace asg
{

// JSON 文本格式读端。
class ASG_API JsonInput : public Input
{
public:
    // 单文档构造。
    explicit JsonInput(std::string_view json_text,
                       ref_ptr<ObjectFactory> object_factory = {},
                       ref_ptr<const IoOptions> options = {});

    // **多层叠加**构造：`json_documents` 顺序 = 链的**根 → 本层**（查键时从本层往前）。
    explicit JsonInput(std::vector<std::string> json_documents,
                       ref_ptr<ObjectFactory> object_factory = {},
                       ref_ptr<const IoOptions> options = {});

    JsonInput(const JsonInput&) = delete;
    JsonInput& operator=(const JsonInput&) = delete;
    ~JsonInput() override;

    // --- 纯虚通道实现 -------------------------------------------------------
    // 按**当前对象**的键匹配（多层叠加时由本层往前找）；命中则记住该值供
    // 后续 `read(..)` 取值。未命中（含 null）⇒ false。
    bool match_property_name(const char* property_name) override;
    void read(size_t num, int8_t*) override;
    void read(size_t num, uint8_t*) override;
    void read(size_t num, int16_t*) override;
    void read(size_t num, uint16_t*) override;
    void read(size_t num, int32_t*) override;
    void read(size_t num, uint32_t*) override;
    void read(size_t num, int64_t*) override;
    void read(size_t num, uint64_t*) override;
    void read(size_t num, float*) override;
    void read(size_t num, double*) override;
    void read(size_t num, vec3*) override;
    void read(size_t num, std::string*) override;
    void read(size_t num, Path*) override;
    // 对象图引用：配置块**没有**对象 ⇒ `warn` + 返回空（已知裁剪，见文件头）。
    ref_ptr<Object> read() override;

    // --- 状态 ---------------------------------------------------------------
    // 所有传入文档都解析成功（有任一解析失败 ⇒ false；此时该层被忽略，块保持默认值）。
    [[nodiscard]] bool valid() const noexcept;

    // 已成功匹配的键数。
    [[nodiscard]] std::size_t matched_count() const noexcept;

    // **未被认领**的键（本层 → 根去重后按字典序返回）—— 判据 4「段内键未知」的依据。
    [[nodiscard]] std::vector<std::string> unconsumed_keys() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// ---------------------------------------------------------------------------
// **原始输入拆段**（服务 `config::Configuration` 的 env / 文件 / CLI 三层）：
// 把"顶层对象 = **段名 → 段对象**"的 JSON 文本拆成 `段名 → 该段的 JSON 文本`。
//
// - **不暴露 `rapidjson`**（实现细节封在 .cpp）；
// - 解析失败 / 顶层不是对象 / 段的值不是对象 ⇒ `warn` + **跳过该项**（fail-closed）；
// - **段名是否合法由调用方判**（`Settings::is_block_name_known`）—— 本函数只负责拆分，
//   不认识"配置块名字表"（判据 4 的分工）。
// ---------------------------------------------------------------------------
[[nodiscard]] ASG_API std::map<std::string, std::string, std::less<>> split_json_sections(std::string_view json_text);

} // namespace asg
