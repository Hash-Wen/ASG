#include <catch2/catch_test_macros.hpp>

#include <asg/io/json_input.h>
#include <asg/io/json_output.h>
#include <asg/io/path.h>
#include <asg/maths/vec3.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// 被测头文件：include/asg/io/json_output.h + include/asg/io/json_input.h
// 本文件覆盖：
//   1. 块 → JSON 文本：键按**字典序**、紧凑、`vec3` = number 数组、`Path` = UTF-8 字符串
//   2. 往返：块 → 文本 → 块 → 文本 **逐字节相等**（判据 1）
//   3. **must-differ 反向断言**（判据 1 的牙齿）：改任一成员 ⇒ 文本必须不同
//      （`Object::compare` 对非 Asset 类恒真 ⇒ 只靠"相等"会假通过）
//   4. fail-closed：字段缺失 / 显式 null / 类型不符 / 解析失败 ⇒ 保持块内默认值
//   5. 多层叠加：近层覆盖远层 + **逐键继承**（未提及的键去远层取，不是回落默认）
//   6. `unconsumed_keys`：段内未认领键（判据 4「键未知」的依据）

namespace
{

// 测试块：形状覆盖各值约定分支（整型 / 浮点 / 字符串 / Path / vec3）。
// ⚠️ 段名借用已登记的 `"render"`（`config/block_names.h`）；本文件的块不进
//    `Settings`（这里只测 JSON 通道本身），故不会与 `RenderSettings` 冲突。
struct Block
{
    static constexpr const char* k_options_name = "render";

    int32_t count = 1;
    float scale = 1.0f;
    double ratio = 0.5;
    std::string label = "default";
    asg::Path path;
    asg::vec3 offset{0.0f, 0.0f, 0.0f};

    void read(asg::Input& input)
    {
        input.read("count", count);
        input.read("scale", scale);
        input.read("ratio", ratio);
        input.read("label", label);
        input.read("path", path);
        input.read("offset", offset);
    }

    void write(asg::Output& output) const
    {
        output.write("count", count);
        output.write("scale", scale);
        output.write("ratio", ratio);
        output.write("label", label);
        output.write("path", path);
        output.write("offset", offset);
    }
};

Block make_block()
{
    Block block;
    block.count = 4;
    block.scale = 0.25f;
    block.ratio = 2.5;
    block.label = "hello";
    block.path = std::string{"assets/box.gltf"};
    block.offset = asg::vec3{1.0f, 2.0f, 3.0f};
    return block;
}

} // namespace

TEST_CASE("io/json_output.h 块 → JSON 文本（紧凑 + 字典序键）", "[io][json_output][write]")
{
    const Block block = make_block();

    asg::JsonOutput output;
    block.write(output);

    REQUIRE(output.member_count() == 6);
    REQUIRE(output.text() ==
            R"({"count":4,"label":"hello","offset":[1.0,2.0,3.0],"path":"assets/box.gltf","ratio":2.5,"scale":0.25})");
}

TEST_CASE("io/json_output.h 空块 ⇒ 空对象文本", "[io][json_output][write]")
{
    asg::JsonOutput output;
    REQUIRE(output.text() == "{}");
    REQUIRE(output.member_count() == 0);
}

TEST_CASE("io/json_output.h must-differ：改任一成员 ⇒ 文本必须不同", "[io][json_output][compare]")
{
    const Block base = make_block();

    auto text_of = [](const Block& block)
    {
        asg::JsonOutput output;
        block.write(output);
        return output.text();
    };

    const std::string base_text = text_of(base);

    SECTION("整型成员变化")
    {
        Block other = base;
        other.count = 5;
        REQUIRE(text_of(other) != base_text);
    }
    SECTION("浮点成员变化")
    {
        Block other = base;
        other.scale = 0.5f;
        REQUIRE(text_of(other) != base_text);
    }
    SECTION("字符串成员变化")
    {
        Block other = base;
        other.label = "world";
        REQUIRE(text_of(other) != base_text);
    }
    SECTION("Path 成员变化")
    {
        Block other = base;
        other.path = std::string{"assets/other.gltf"};
        REQUIRE(text_of(other) != base_text);
    }
    SECTION("vec3 成员变化")
    {
        Block other = base;
        other.offset = asg::vec3{1.0f, 2.0f, 4.0f};
        REQUIRE(text_of(other) != base_text);
    }
}

TEST_CASE("io/json 往返：块 → 文本 → 块 → 文本 逐字节相等", "[io][json_input][round_trip]")
{
    const Block source = make_block();

    asg::JsonOutput first;
    source.write(first);
    const std::string text = first.text();

    asg::JsonInput input{text};
    REQUIRE(input.valid());

    Block loaded;
    loaded.read(input);

    REQUIRE(loaded.count == source.count);
    REQUIRE(loaded.scale == source.scale);
    REQUIRE(loaded.ratio == source.ratio);
    REQUIRE(loaded.label == source.label);
    REQUIRE(loaded.path.string() == source.path.string());
    REQUIRE(loaded.offset.x == source.offset.x);
    REQUIRE(loaded.offset.y == source.offset.y);
    REQUIRE(loaded.offset.z == source.offset.z);

    asg::JsonOutput second;
    loaded.write(second);
    REQUIRE(second.text() == text);
}

TEST_CASE("io/json_input.h fail-closed：缺失 / null / 类型不符 / 解析失败 ⇒ 保持默认",
          "[io][json_input][fail_closed]")
{
    SECTION("字段缺失 ⇒ 未提及的成员保持块内默认值")
    {
        asg::JsonInput input{std::string_view{R"({"count":9})"}};
        REQUIRE(input.valid());

        Block block;
        block.read(input);

        REQUIRE(block.count == 9);
        REQUIRE(block.scale == 1.0f);
        REQUIRE(block.label == std::string{"default"});
        REQUIRE(block.offset.x == 0.0f);
    }

    SECTION("显式 null ⇒ 视为缺失")
    {
        asg::JsonInput input{std::string_view{R"({"count":null})"}};
        Block block;
        block.read(input);
        REQUIRE(block.count == 1);
    }

    SECTION("类型不符 ⇒ 保持默认（不静默通过）")
    {
        asg::JsonInput input{std::string_view{R"({"count":"oops"})"}};
        Block block;
        block.read(input);
        REQUIRE(block.count == 1);
    }

    SECTION("vec3 形状不符 ⇒ 保持默认")
    {
        asg::JsonInput input{std::string_view{R"({"offset":[1.0,2.0]})"}};
        Block block;
        block.read(input);
        REQUIRE(block.offset.x == 0.0f);
        REQUIRE(block.offset.y == 0.0f);
    }

    SECTION("解析失败 ⇒ valid() 为 false，且整块保持默认")
    {
        asg::JsonInput input{std::string_view{"not json at all"}};
        REQUIRE_FALSE(input.valid());

        Block block;
        block.read(input);
        REQUIRE(block.count == 1);
        REQUIRE(block.label == std::string{"default"});
    }
}

TEST_CASE("io/json_input.h 多层叠加：近层覆盖远层 + 逐键继承", "[io][json_input][inherit]")
{
    // 顺序 = 链的**根 → 本层**；本层只设 count ⇒ label 必须来自根层（而不是块默认值）。
    const std::vector<std::string> documents{R"({"count":1,"label":"root"})", R"({"count":2})"};

    asg::JsonInput input{documents};
    REQUIRE(input.valid());

    Block block; // 默认 label = "default"
    block.read(input);

    REQUIRE(block.count == 2);
    REQUIRE(block.label == std::string{"root"});
}

TEST_CASE("io/json_input.h unconsumed_keys：段内未认领键（判据 4 依据）", "[io][json_input][fail_closed]")
{
    asg::JsonInput input{std::string_view{R"({"count":3,"bogus":1,"also_bogus":2})"}};

    Block block;
    block.read(input);

    REQUIRE(input.matched_count() == 1);
    REQUIRE(input.unconsumed_keys() == std::vector<std::string>{"also_bogus", "bogus"});
}
