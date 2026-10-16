#pragma once

// ---------------------------------------------------------------------------
// Configuration —— 原始输入收集器（三层结构的**第一层**；`decisions.md` D106，设计页 §2）
//
// 职责（**只做一件事**）：把"未经解释的原始来源"（JSON 文件 / 环境变量 / 命令行）
// 读成"**段名 → 段 JSON 文本**"，按来源优先级归到三层，最后 `build()` 出一条链：
//
//     默认层（空） → env 层 → 文件层 → CLI 层        ← 返回**链顶**（CLI 层）
//
// **优先级 = 链的深度**：`find<T>()` 由近及远 ⇒「配置文件 > 环境变量 > 默认值」
// **一行判定代码都不需要**（设计页 §2）。
//
// ⚠️ **本类不认识业务块**：它只认"段名 = `config/block_names.h` 里的已登记短名"，
//    段的**内容**（有哪些键、什么类型）一概不知 —— 那是块自己的 `read` 的事。
//
// ⚠️ **零扰动（构造性）**：`build()` 在**无任何输入**时给出的链全是空层 ⇒ `find<T>()`
//    返回 `std::nullopt` ⇒ 消费者回落到**块内成员默认值** ⇒ 与不接本机制时**逐位相同**。
//
// **输入语法（最简口径，`C2` 定）**：
//   - **文件**：顶层对象 = 段名 → 段对象，如 `{"render":{"sample_count":4}}`；
//   - **env**：`ASG_SETTINGS_<段名大写>` = 该段的 JSON 文本；
//   - **CLI**：`--<段名>=<段 JSON 文本>`（`=` 形式，避免与位置参数混淆）。
//
// ⚠️ **为什么 env 是"逐段查"而不是"枚举全部环境变量"**：段名集合由名字表**已知且有限**
//    ⇒ 逐个 `asg::env("ASG_SETTINGS_" + 段名大写)` 即可。好处：**跨平台无 `environ` hack**，
//    且**天然 fail-closed**（名字表外的段名**不可能**从 env 进来）。
//
// ⚠️ **CLI 的未知段名"一律不碰、不 warn"**：命令行是**共享命名空间**（示例自己的
//    `-m` / 模型路径 / `--msaa` 都要从这里过）⇒ 本类只识别 `--<已登记段名>=…`，
//    其余**原样留给调用方**。而**文件 / env** 里的未知段名 = "明确的配置输入写错了"
//    ⇒ `warn` + 不生效（判据 4）。
// ---------------------------------------------------------------------------

#include <asg/config/settings.h>
#include <asg/core/object.h>
#include <asg/core/ref_ptr.h>
#include <asg/io/path.h>

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>

namespace asg
{

// 原始输入来源；**枚举顺序 = 优先级从低到高** = 挂在链上的顺序。
enum class SettingsSource
{
    Environment,
    File,
    CommandLine,
};

// 段名 → 段 JSON 文本（透明比较器 ⇒ 可用 `string_view` 直接查）。
using SectionMap = std::map<std::string, std::string, std::less<>>;

class ASG_API Configuration : public Object
{
public:
    // env 变量前缀（变量名 = 前缀 + **段名大写**）。
    static constexpr std::string_view k_default_env_prefix = "ASG_SETTINGS_";

    static ref_ptr<Configuration> create();

    const char* class_name() const noexcept override;
    const std::type_info& type_info() const noexcept override { return typeid(Configuration); }
    bool is_compatible(const std::type_info& type) const noexcept override { return typeid(Configuration) == type; }
    std::size_t sizeof_object() const noexcept override { return sizeof(Configuration); }

    // --- 原始输入（同层多次加入 ⇒ **后加入者覆盖同名段**）-----------------------
    // 加入一段"顶层对象 = 段名 → 段对象"的 JSON 文本；段名不在名字表 ⇒ `warn` + 不生效。
    void add_from_text(SettingsSource source, std::string_view json_text);

    // 读环境变量（逐段查，见文件头）。
    void add_from_environment(std::string_view prefix = k_default_env_prefix);

    // 读 JSON 文件（顶层 = 段名 → 段对象）；打不开 ⇒ `warn` + 空输入。
    void add_from_file(const Path& path);

    // 读命令行：只识别 `--<已登记段名>=<段 JSON 文本>`，其余**原样不碰**。
    void add_from_command_line(int argc, const char* const* argv);

    // --- 组装 ---------------------------------------------------------------
    // 默认层（**空**：默认值由块的成员默认值承担）→ env → 文件 → CLI；返回**链顶**。
    // 幂等：每次调用都新建一条独立的链（不共享可变状态）。
    [[nodiscard]] ref_ptr<Settings> build() const;

    // --- 诊断 ---------------------------------------------------------------
    [[nodiscard]] std::size_t section_count(SettingsSource source) const noexcept;
    [[nodiscard]] const SectionMap& sections(SettingsSource source) const noexcept;

private:
    [[nodiscard]] SectionMap& writable_sections(SettingsSource source) noexcept;

    SectionMap environment_sections_;
    SectionMap file_sections_;
    SectionMap command_line_sections_;

protected:
    ~Configuration() override;
};

} // namespace asg
