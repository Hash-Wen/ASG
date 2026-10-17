#include <asg/config/command_line.h>

#include <asg/io/logger.h>

#include <charconv>

namespace asg
{

CommandLine::CommandLine(int* argc, char** argv) : argc_(argc), argv_(argv) {}

bool CommandLine::take(std::initializer_list<std::string_view> matches, bool expect_value,
                       std::string_view& matched_name, const char*& raw_value)
{
    bool found = false;
    raw_value = nullptr;

    for (int i = 1; argc_ != nullptr && i < *argc_; ++i)
    {
        for (const std::string_view name : matches)
        {
            if (name != argv_[i])
            {
                continue;
            }

            // `--name value`：值 = 紧随其后的 token（若存在）。⚠️ 若那个 token 本身是另一个选项名，
            // 也会被当成本选项的值吃掉 —— 与各示例旧实现同口径（不做启发式，见文件头）。
            // ⚠️ flag（`expect_value == false`）**只吃自己**：否则 `-q model.gltf` 会把模型路径吃掉
            // （旧实现的 `find_option(argc, argv, "-q")` 也不动下一个 token）。
            const bool has_value = expect_value && (i + 1 < *argc_);
            if (has_value)
            {
                raw_value = argv_[i + 1];
            }
            matched_name = name;
            erase(i, has_value ? 2 : 1);
            found = true;
            --i; // 移除后下标 i 落在下一个 token 上；`--i` 抵消循环自增
            break;
        }
    }
    return found;
}

void CommandLine::erase(int index, int count) noexcept
{
    if (argc_ == nullptr || count <= 0)
    {
        return;
    }

    const int remaining = *argc_ - index;
    if (count > remaining)
    {
        count = remaining; // 防御：不越界（调用方已保证 count <= remaining，这里只兜住非法组合）
    }

    for (int source = index + count, dest = index; source < *argc_; ++source, ++dest)
    {
        argv_[dest] = argv_[source];
    }

    *argc_ -= count;
    argv_[*argc_] = nullptr; // 保持 C 约定：argv[argc] == nullptr
}

std::optional<std::string> CommandLine::value(std::initializer_list<std::string_view> matches)
{
    std::string_view matched_name;
    const char* raw_value = nullptr;
    if (!take(matches, true, matched_name, raw_value) || raw_value == nullptr)
    {
        return std::nullopt;
    }
    return std::string{raw_value};
}

std::string CommandLine::value(std::string_view fallback, std::initializer_list<std::string_view> matches)
{
    const auto found = value(matches);
    return found.has_value() ? *found : std::string{fallback};
}

std::int64_t CommandLine::value(std::int64_t fallback, std::initializer_list<std::string_view> matches)
{
    std::string_view matched_name;
    const char* raw_value = nullptr;
    if (!take(matches, true, matched_name, raw_value) || raw_value == nullptr)
    {
        return fallback;
    }

    const std::string_view text{raw_value};
    std::int64_t parsed = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), parsed);
    // 整串必须用完：`"4x"` / `""` / `"4 "` 都算非法（旧实现的 `atoi` 会静默截成 4 ⇒ 判据 4 的 fail-closed）。
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size())
    {
        warn("[command_line] option '{}' expects an integer, got '{}'; using default {}", matched_name, text, fallback);
        return fallback;
    }
    return parsed;
}

bool CommandLine::has(std::initializer_list<std::string_view> matches)
{
    std::string_view matched_name;
    const char* raw_value = nullptr;
    // flag：`expect_value = false` ⇒ 只移除名字本身，**不动**紧随其后的 token。
    return take(matches, false, matched_name, raw_value);
}

std::span<const char*> CommandLine::positionals() const noexcept
{
    if (argc_ == nullptr || *argc_ <= 1)
    {
        return {};
    }
    // ⚠️ `char**` → `const char**` **没有隐式转换**（多级指针的 cv 规则），故显式 const_cast：
    // 本函数只给只读视图，元素本身仍指向原 argv 的字符（不动 `argv_` 的写能力）。
    const char** first = const_cast<const char**>(argv_ + 1);
    return std::span<const char*>{first, static_cast<std::size_t>(*argc_ - 1)};
}

int CommandLine::argc() const noexcept
{
    return argc_ != nullptr ? *argc_ : 0;
}

const char* CommandLine::operator[](int index) const noexcept
{
    if (argc_ == nullptr || index < 0 || index >= *argc_)
    {
        return nullptr;
    }
    return argv_[index];
}

} // namespace asg
