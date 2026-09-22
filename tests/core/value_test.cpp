// ---------------------------------------------------------------------------
// 测 include/pls/core/value.h（`Value<T>` 单值数据家族 + 类型标签 + 类型化元数据）。
//
// ⚠️ D93（2026-09-18）：`Object::set_value` / `get_value` **已撤出** —— 元数据操作一律
// 显式经容器（`Metadata::add_entry` / `set_entry` / `get_entry<T>` / `kind` / `has_key`）。
// 本文件因此改为「值标签 + 容器上的类型化往返」。
// ---------------------------------------------------------------------------

#include <pls/core/array.h> // Vec3Array：值域边界样本（Data 但非 Value）
#include <pls/core/metadata.h>
#include <pls/core/value.h>

#include <pls/maths/vec3.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

TEST_CASE("core/value.h Value<T> 值接口与类型标签（EXT_structural_metadata 风格）", "[core][value][metadata]")
{
    // 值访问 / 修改（`value()` 与隐式转换）。
    auto v = pls::IntValue::create(5);
    REQUIRE(v->value() == 5);
    v->set(6);
    REQUIRE(static_cast<int>(*v) == 6);

    // 类型标签：显式且稳定（不依赖 C++ 类型名），供 extras 落盘端映射。
    REQUIRE(std::string(pls::IntValue::create(1)->value_kind()) == "SCALAR/INT32");
    REQUIRE(std::string(pls::FloatValue::create(1.0f)->value_kind()) == "SCALAR/FLOAT32");
    REQUIRE(std::string(pls::BoolValue::create(true)->value_kind()) == "BOOLEAN");
    REQUIRE(std::string(pls::StringValue::create("s")->value_kind()) == "STRING");
    REQUIRE(std::string(pls::Vec3Value::create(pls::vec3())->value_kind()) == "VEC3/FLOAT32");
    REQUIRE(std::string(pls::Mat4Value::create(pls::mat4())->value_kind()) == "MAT4/FLOAT32");

    // `Array` 家族是 `Data` 但不是值 ⇒ 无标签（值域收窄的另一半边界）。
    REQUIRE(pls::Vec3Array::create()->value_kind() == nullptr);
}

TEST_CASE("core/value.h 类型化元数据往返（经容器，Object 上已无 set_value/get_value）", "[core][value][metadata]")
{
    pls::Metadata md;

    // 写入：模板裸值重载 + `const char*` 便捷重载（按 Value<std::string> 存）。
    REQUIRE(md.add_entry("pos", pls::vec3(1.0f, 2.0f, 3.0f)));
    REQUIRE(md.add_entry("count", 42));
    REQUIRE(md.add_entry("label", "text"));

    // 读回：类型化（不靠形状推断）。
    pls::vec3 pos{};
    REQUIRE(md.get_entry("pos", pos));
    REQUIRE(pos == pls::vec3(1.0f, 2.0f, 3.0f));
    int count = 0;
    REQUIRE(md.get_entry("count", count));
    REQUIRE(count == 42);
    std::string label;
    REQUIRE(md.get_entry("label", label));
    REQUIRE(label == "text");

    // 键缺 / 类型不符 ⇒ false 且**不改动**输出值（用 `has_key` + `kind` 区分两种情况）。
    pls::vec3 missing(9.0f, 9.0f, 9.0f);
    REQUIRE_FALSE(md.get_entry("absent", missing));
    REQUIRE(missing == pls::vec3(9.0f, 9.0f, 9.0f));
    int wrong = 7;
    REQUIRE_FALSE(md.get_entry("pos", wrong));
    REQUIRE(wrong == 7);
    REQUIRE_FALSE(md.has_key("absent"));
    REQUIRE(md.has_key("pos"));
    REQUIRE(std::string(md.kind("pos")) == "VEC3/FLOAT32");
    REQUIRE(std::string(md.kind("count")) == "SCALAR/INT32");
    REQUIRE(std::string(md.kind("label")) == "STRING");
}
