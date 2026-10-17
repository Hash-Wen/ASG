#pragma once

// ---------------------------------------------------------------------------
// CommandLine —— `argv` 解析（**消费式**，对齐 `vsg::CommandLine`；v6 `V6.16` `C3` 余项）
//
// **解决什么**：示例 / 工具里"扫一遍 argv 找某个选项"的样板此前被复制了 10+ 份
// （`parse_backend` 三份逐字相同、`parse_msaa` / `parse_threads` / `parse_model` / `find_option`
// 各若干份），且默认后端、别名集合、错误处理**三方面互不一致**。本类给出**唯一一份**扫描逻辑。
//
// **口径 = 消费式**（与 `vsg::CommandLine` 一致）：`value()` / `has()` 命中后把该 token
// （及其值）**从 argv 里就地移除**并把 `argc` 减小 ⇒ 附带两个好处：
//   · `positionals()` = 全部选项读完后**剩下**的 token = 位置参数（模型路径等），不用另写跳过程序；
//   · 无法识别的选项**自然留在其中**（不静默丢失），调用方可据此报用法错误。
//
// ⚠️ **调用顺序有语义**：`positionals()` 给的是"**此刻**未消费的 token" ⇒ 必须**先读完所有选项**
//    （含 `has()` 的 flag），**最后**才取位置参数。
//
// ⚠️ **不做"哪个选项取值"的启发式**：从"`--foo` 后面跟的 token"无法判断它是值还是位置参数
//    （模型路径也是裸 token）⇒ 带值的选项必须在**每次 `value()` 调用里显式列出**（含别名）。
//    本仓已有教训（`model_viewer` 旧 `k_value_options` 表的注释）：漏列 ⇒ 那个选项的值会被当成
//    位置参数 ⇒ 选项**静默失效**，然后报一个莫名其妙的 `failed to load '<值>'`（踩过两次）。
//
// ⚠️ **只管工具自己的参数**：`--<段名>=<JSON>` 形式归 `config::Configuration::add_from_command_line`
//    （配置输入层）。两者可并用：先让 `Configuration` 吃掉它认识的段，再用本类吃工具参数。
//
// 与 VSG 的差异（有意，取最简）：不做模板化的 `istream` 转换 —— 本仓只需要
// **字符串 / 整数 / flag** 三种；解析失败**不抛异常**（本仓禁用异常），改 `warn` + 回落默认值。
//
// ⚠️ **有意不用本类的例外**：`asg_verification` 里**直链 DG** 的对照实现（`gl_minimal` 与 `*_probe`）
//    —— 它们只链 glfw + DG（**不链 asg**），且其 `Backend` 就是 DG 的枚举 ⇒ 引本类既拿不到同名枚举、
//    又破坏"不经 asg 封装"这条独立性（那是它们存在的理由）。它们各自的 `parse_backend` 保留。
// ---------------------------------------------------------------------------

#include <asg/export.h>

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace asg
{

class ASG_API CommandLine
{
public:
    // `argc` / `argv` 必须是**可变**的（`main` 的那两个）：已消费的参数会被移除，
    // `argc` 随之减小，并保持 `argv[argc] == nullptr` 的 C 约定。
    CommandLine(int* argc, char** argv);

    // --- 读取（消费式；`matches` = 别名列表，任一命中即算）--------------------------------
    // 取 `--name value` / `-m value` 的值；未出现 ⇒ `nullopt`。
    // 同一选项出现多次 ⇒ **最后一个生效**（其余同名项也一并移除）。
    [[nodiscard]] std::optional<std::string> value(std::initializer_list<std::string_view> matches);

    // 便利重载：未出现 ⇒ `fallback`（不告警）。
    [[nodiscard]] std::string value(std::string_view fallback, std::initializer_list<std::string_view> matches);

    // 便利重载：按整数解析（`std::from_chars`，整串必须用完）；未出现 ⇒ `fallback`；
    // **出现但解析不出整数 ⇒ `warn` + `fallback`**（不抛异常）。
    [[nodiscard]] std::int64_t value(std::int64_t fallback, std::initializer_list<std::string_view> matches);

    // flag（无值）：命中即 `true`（只移除该 token 本身，**不动**紧随其后的 token）。
    [[nodiscard]] bool has(std::initializer_list<std::string_view> matches);

    // --- 剩余 -----------------------------------------------------------------------------
    // **此刻**未消费的 token（**不含** `argv[0]`；含无法识别的选项）⇒ 位置参数。
    [[nodiscard]] std::span<const char*> positionals() const noexcept;

    // 诊断：消费后剩余的 `argc` / `argv`（含 `argv[0]`）。
    [[nodiscard]] int argc() const noexcept;
    [[nodiscard]] const char* operator[](int index) const noexcept;

private:
    // 在剩余参数里找 `matches` 中任一名字；命中 ⇒ 记录**命中的那个别名**并移除它，返回 `true`。
    // `expect_value` = 这是带值选项 ⇒ 紧随其后的 token 也当值一并移除（无紧随 ⇒ `raw_value` 为
    //   `nullptr`）；= flag ⇒ **只移除名字本身**（`raw_value` 恒 `nullptr`）。
    // 多个同名项全部移除。
    bool take(std::initializer_list<std::string_view> matches, bool expect_value, std::string_view& matched_name,
              const char*& raw_value);

    // 就地移除 `[index, index + count)` 并收缩 `argc`。
    void erase(int index, int count) noexcept;

    int* argc_ = nullptr;
    char** argv_ = nullptr;
};

} // namespace asg
