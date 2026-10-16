#include <catch2/catch_test_macros.hpp>

#include <asg/config/configuration.h>
#include <asg/io/json_input.h>
#include <asg/state/render_settings.h>

#include <cstdint>
#include <iterator>
#include <optional>
#include <string>

// 被测头文件：include/asg/config/configuration.h（+ io/json_input.h 的拆段函数）
// 本文件覆盖：
//   1. **判据 2（优先级 = 链的深度）**：四层各给同一键不同值 ⇒ 逐层压过（env < 文件 < CLI）
//   2. **判据 2 反向**：抽掉上层 ⇒ 回落到**下层值**（不是块默认值）；都不给 ⇒ 块成员默认值
//   3. **判据 4（fail-closed）**：未知段名 ⇒ warn + 不生效
//   4. **零扰动（构造性）**：无任何输入 ⇒ 链全空 ⇒ `find<T>` 返回 nullopt
//   5. CLI 只吃 `--<已登记段名>=…`，其余参数原样不碰（共享命名空间）
//   6. `split_json_sections` 的拆分与 fail-closed

namespace
{

// 测试块：段名借用已登记的 `"render"`；两个成员（一个整型、一个字符串）足以区分四层。
struct TypedBlock
{
    static constexpr const char* k_options_name = "render";

    int32_t count = 1;
    std::string label = "default";

    void read(asg::Input& input)
    {
        input.read("count", count);
        input.read("label", label);
    }

    void write(asg::Output& output) const
    {
        output.write("count", count);
        output.write("label", label);
    }
};

} // namespace

TEST_CASE("config/configuration.h 判据 2：四层逐层压过（默认 < env < 文件 < CLI）",
          "[config][configuration][priority]")
{
    auto configuration = asg::Configuration::create();
    configuration->add_from_text(asg::SettingsSource::Environment, R"({"render":{"count":2,"label":"env"}})");
    configuration->add_from_text(asg::SettingsSource::File, R"({"render":{"count":3,"label":"file"}})");
    configuration->add_from_text(asg::SettingsSource::CommandLine, R"({"render":{"count":4}})");

    REQUIRE(configuration->section_count(asg::SettingsSource::Environment) == 1);
    REQUIRE(configuration->section_count(asg::SettingsSource::File) == 1);
    REQUIRE(configuration->section_count(asg::SettingsSource::CommandLine) == 1);

    const auto block = configuration->build()->find<TypedBlock>();

    REQUIRE(block.has_value());
    REQUIRE(block->count == 4);                   // CLI 最优先
    REQUIRE(block->label == std::string{"file"}); // CLI 没给 label ⇒ 落到文件层（逐键）
}

TEST_CASE("config/configuration.h 判据 2 反向：抽掉上层 ⇒ 回落到下层值", "[config][configuration][priority]")
{
    SECTION("只有 env 层")
    {
        auto configuration = asg::Configuration::create();
        configuration->add_from_text(asg::SettingsSource::Environment, R"({"render":{"count":2,"label":"env"}})");

        const auto block = configuration->build()->find<TypedBlock>();
        REQUIRE(block.has_value());
        REQUIRE(block->count == 2);
        REQUIRE(block->label == std::string{"env"});
    }

    SECTION("env + 文件（无 CLI）⇒ 文件层胜出")
    {
        auto configuration = asg::Configuration::create();
        configuration->add_from_text(asg::SettingsSource::Environment, R"({"render":{"count":2}})");
        configuration->add_from_text(asg::SettingsSource::File, R"({"render":{"count":3}})");

        const auto block = configuration->build()->find<TypedBlock>();
        REQUIRE(block.has_value());
        REQUIRE(block->count == 3);
    }

    SECTION("只给 label ⇒ count 回落到**块内成员默认值**")
    {
        auto configuration = asg::Configuration::create();
        configuration->add_from_text(asg::SettingsSource::Environment, R"({"render":{"label":"env"}})");

        const auto block = configuration->build()->find<TypedBlock>();
        REQUIRE(block.has_value());
        REQUIRE(block->count == 1); // TypedBlock 的成员默认值
        REQUIRE(block->label == std::string{"env"});
    }
}

TEST_CASE("config/configuration.h 零扰动：无任何输入 ⇒ 链全空", "[config][configuration][zero]")
{
    auto configuration = asg::Configuration::create();
    const auto settings = configuration->build();

    // 链顶层就是"没人设过" ⇒ 不静默回默认值（判据 3 的元断言）。
    REQUIRE_FALSE(settings->find<TypedBlock>().has_value());
    REQUIRE(settings->find_block_text("render") == std::nullopt);
    REQUIRE(settings->block_count() == 0);
}

TEST_CASE("config/configuration.h 判据 4：未知段名 warn + 不生效", "[config][configuration][fail_closed]")
{
    auto configuration = asg::Configuration::create();
    // `render` 已登记；`bogus` 不在名字表里 ⇒ 必须被挡下。
    configuration->add_from_text(asg::SettingsSource::File, R"({"render":{"count":5},"bogus":{"x":1}})");

    REQUIRE(configuration->section_count(asg::SettingsSource::File) == 1);
    REQUIRE(configuration->sections(asg::SettingsSource::File).count("bogus") == 0);

    const auto block = configuration->build()->find<TypedBlock>();
    REQUIRE(block.has_value());
    REQUIRE(block->count == 5);
}

TEST_CASE("config/configuration.h CLI：只吃 --<段名>=…，其余原样不碰", "[config][configuration][cli]")
{
    const char* argv[] = {"app", "-m", "d3d12", "--msaa=4", "--render={\"count\":7}", "model.gltf"};
    const int argc = static_cast<int>(std::size(argv));

    auto configuration = asg::Configuration::create();
    configuration->add_from_command_line(argc, argv);

    // 只有 `--render=…` 是配置参数；`--msaa=4` 虽含 `=` 但段名未登记 ⇒ 不碰。
    REQUIRE(configuration->section_count(asg::SettingsSource::CommandLine) == 1);

    const auto block = configuration->build()->find<TypedBlock>();
    REQUIRE(block.has_value());
    REQUIRE(block->count == 7);
}

TEST_CASE("io/json_input.h split_json_sections：顶层对象 → 段名到段文本", "[io][json_input][split]")
{
    const auto sections = asg::split_json_sections(R"({"render":{"count":4},"other":{}})");

    REQUIRE(sections.size() == 2);
    REQUIRE(sections.at("render") == std::string{R"({"count":4})"});
    REQUIRE(sections.at("other") == std::string{"{}"});

    SECTION("顶层不是对象 ⇒ 空表（fail-closed）")
    {
        REQUIRE(asg::split_json_sections("[1,2,3]").empty());
    }

    SECTION("段值不是对象 ⇒ 跳过该段（fail-closed）")
    {
        const auto partial = asg::split_json_sections(R"({"render":5,"other":{"ok":1}})");
        REQUIRE(partial.size() == 1);
        REQUIRE(partial.count("render") == 0);
        REQUIRE(partial.count("other") == 1);
    }

    SECTION("解析失败 ⇒ 空表（fail-closed）")
    {
        REQUIRE(asg::split_json_sections("not json at all").empty());
    }
}
