#include <asg/config/configuration.h>

#include <asg/config/block_names.h>
#include <asg/io/file_system.h>
#include <asg/io/json_input.h>
#include <asg/io/logger.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <string>
#include <utility>

namespace asg
{

namespace
{

// 段名 → env 变量名里的形态（大写）。
std::string to_upper(std::string_view text)
{
    std::string out{text};
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

// 整个文件读入。用 `asg::fopen` 以支持非 ASCII 路径（Windows 走宽字符版）。
bool read_text_file(const Path& path, std::string& out)
{
    FILE* file = fopen(path, "rb");
    if (file == nullptr)
    {
        return false;
    }

    char buffer[4096];
    std::size_t count = 0;
    while ((count = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
    {
        out.append(buffer, count);
    }
    std::fclose(file);
    return true;
}

} // namespace

ref_ptr<Configuration> Configuration::create()
{
    return ref_ptr<Configuration>(new Configuration());
}

Configuration::~Configuration() = default;

const char* Configuration::class_name() const noexcept
{
    return "asg::Configuration";
}

SectionMap& Configuration::writable_sections(SettingsSource source) noexcept
{
    switch (source)
    {
    case SettingsSource::Environment: return environment_sections_;
    case SettingsSource::File: return file_sections_;
    case SettingsSource::CommandLine: return command_line_sections_;
    }
    return environment_sections_; // 不可达（枚举已穷尽）；仅为满足返回值
}

const SectionMap& Configuration::sections(SettingsSource source) const noexcept
{
    // 刻意与 `writable_sections` 分开写（避免 `const_cast` 这种坏味道）：两处各三行 switch。
    switch (source)
    {
    case SettingsSource::Environment: return environment_sections_;
    case SettingsSource::File: return file_sections_;
    case SettingsSource::CommandLine: return command_line_sections_;
    }
    return environment_sections_; // 不可达（枚举已穷尽）；仅为满足返回值
}

std::size_t Configuration::section_count(SettingsSource source) const noexcept
{
    return sections(source).size();
}

void Configuration::add_from_text(SettingsSource source, std::string_view json_text)
{
    for (auto& [name, text] : split_json_sections(json_text))
    {
        if (!Settings::is_block_name_known(name))
        {
            // 判据 4（fail-closed）：未知段名 ⇒ warn + **不生效**（不静默忽略）。
            warn("Configuration: 段名 [{}] 不在配置块名字表里 ⇒ 忽略（不生效）", name);
            continue;
        }
        writable_sections(source)[name] = std::move(text);
    }
}

void Configuration::add_from_environment(std::string_view prefix)
{
    // 段名有限且已知 ⇒ **逐段查**（跨平台无 `environ` hack；名字表外的段名不可能进来）。
    for (auto section : k_block_names)
    {
        std::string variable_name{prefix};
        variable_name += to_upper(section);

        const std::string value = env(variable_name.c_str());
        if (value.empty())
        {
            continue;
        }
        environment_sections_[std::string{section}] = value;
    }
}

void Configuration::add_from_file(const Path& path)
{
    std::string text;
    if (!read_text_file(path, text))
    {
        warn("Configuration: 打不开配置文件 [{}] ⇒ 忽略", path.string());
        return;
    }
    add_from_text(SettingsSource::File, text);
}

void Configuration::add_from_command_line(int argc, const char* const* argv)
{
    if (argv == nullptr)
    {
        return;
    }

    for (int i = 1; i < argc; ++i) // 0 = 程序名，跳过
    {
        const char* raw = argv[i];
        if (raw == nullptr)
        {
            continue;
        }

        std::string_view arg{raw};
        if (!arg.starts_with("--"))
        {
            continue;
        }
        arg.remove_prefix(2);

        const auto separator = arg.find('=');
        if (separator == std::string_view::npos)
        {
            continue;
        }

        const std::string_view name = arg.substr(0, separator);
        const std::string_view value = arg.substr(separator + 1);

        if (!Settings::is_block_name_known(name))
        {
            // 命令行是**共享命名空间**：不是配置参数 ⇒ 一律不碰，也**不** warn。
            continue;
        }
        command_line_sections_[std::string{name}] = std::string{value};
    }
}

ref_ptr<Settings> Configuration::build() const
{
    // 默认层**空**：默认值由块的**成员默认值**承担（`X6` / 细则 C8）。
    auto previous = Settings::create();

    for (auto source : {SettingsSource::Environment, SettingsSource::File, SettingsSource::CommandLine})
    {
        auto layer = previous->derive();
        for (const auto& [name, text] : sections(source))
        {
            layer->set_block_text(name, text);
        }
        previous = layer;
    }

    return previous; // 链顶 = CLI 层
}

} // namespace asg
