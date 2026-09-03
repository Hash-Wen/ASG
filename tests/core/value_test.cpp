// ---------------------------------------------------------------------------
// 测 include/pls/core/value.h（Value<T> 单值数据家族 + Object 类型化元数据）。
// 当前覆盖：set_value/get_value 往返、键缺/类型错返回 false 且不动输出值、
// const char* → Value<std::string>、底层经 object(key) 可取回 Value<T>。
// 深化方向：序列化 round-trip（ObjectFactory + Input/Output）。
// ---------------------------------------------------------------------------

#include <pls/core/value.h>

#include <pls/maths/vec3.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

TEST_CASE("core/value.h Value 元数据 set_value/get_value 往返", "[core][value][metadata]")
{
    auto obj = pls::Object::create();

    // 键缺：返回 false 且不改动输出值。
    pls::vec3 missing{9.0f, 9.0f, 9.0f};
    REQUIRE_FALSE(obj->get_value("absent", missing));
    REQUIRE(missing == pls::vec3(9.0f, 9.0f, 9.0f));

    // vec3 往返（Value<vec3> Data 承载）。
    obj->set_value("pos", pls::vec3(1.0f, 2.0f, 3.0f));
    pls::vec3 pos{};
    REQUIRE(obj->get_value("pos", pos));
    REQUIRE(pos == pls::vec3(1.0f, 2.0f, 3.0f));

    // int 往返 + const char* 便捷重载（按 Value<std::string> 存入）。
    obj->set_value("count", 42);
    int count = 0;
    REQUIRE(obj->get_value("count", count));
    REQUIRE(count == 42);
    obj->set_value("label", "text");
    std::string label;
    REQUIRE(obj->get_value("label", label));
    REQUIRE(label == "text");

    // 类型错：同 key 以 vec3 存、以 int 读 → 返回 false 且不动输出值。
    int wrong = 7;
    REQUIRE_FALSE(obj->get_value("pos", wrong));
    REQUIRE(wrong == 7);

    // 底层确实以 Value<T> Data 挂载，可经 object(key) 安全转型取回。
    REQUIRE(pls::cast<pls::Value<pls::vec3>>(obj->object("pos")) != nullptr);
    REQUIRE(pls::cast<pls::Value<int>>(obj->object("count")) != nullptr);
}
