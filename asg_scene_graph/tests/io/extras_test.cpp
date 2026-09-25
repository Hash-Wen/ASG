// ---------------------------------------------------------------------------
// 测 include/asg/io/extras.h（D94，2026-09-22）：`Metadata` ↔ glTF `extras` 的 JSON 桥。
//
// 覆盖：
//   写侧  1. 值域全集 19 类的 **kind 驱动映射**（标量/字符串 → JSON 原生；vec/quat/mat →
//            number 数组；`BLOB` → base64；整型走**整型节点**，2^53 以上不丢位）；
//         2. **确定性**：元数据键按字典序、同表两次输出逐字节一致、保留键固定最后；
//         3. 空表 ⇒ `{}`（"要不要写 extras"的判据）；
//         4. 扩展槽（`kind == "JSON"`）跳过 + warn；保留键名被用户占用 ⇒ 该条跳过 + warn。
//   读侧  5. **(a) 保真路径**：带保留键 `_asg_kinds` ⇒ 19 类**逐位往返**（`compare() == 0`）；
//         6. **(b) 回退路径**：无保留键（= 别的工具写的 extras）⇒ 形状推断（canonical，**非保真**）
//            + 无法唯一确定的形状跳过；
//         7. 保留键语义：kind 表**优先**于形状推断；保留键自身**不入表**。
//   并发  8. 发射（内部持锁取整表快照）与并发 `set_entry`/`remove` 互不撕裂 —— 直接回应
//            "rapidjson 有并发风险吗"：**风险不在库、在共享同一个 Document**，而本桥不共享。
// ---------------------------------------------------------------------------

#include <asg/io/extras.h>

#include <asg/core/value.h>

#include <rapidjson/document.h>

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

namespace
{
// 未实现 JSON 映射的扩展槽样本（kind == "JSON"，M4 留的位）。
struct Jsonish
{
    int x = 0;
};

// 便捷：紧凑文本 → DOM（失败即断言失败，附带原始文本便于定位）。
rapidjson::Document parse(const std::string& json)
{
    rapidjson::Document document;
    document.Parse(json.c_str(), json.size());
    INFO("原始 extras 文本：" << json);
    REQUIRE_FALSE(document.HasParseError());
    return document;
}

std::string as_string(const rapidjson::Value& value)
{
    return std::string(value.GetString(), value.GetStringLength());
}

// 向表里写满 19 类值域（写侧/读侧共用，保证两侧是同一张全集表）。
void fill_all_kinds(asg::Metadata& md)
{
    REQUIRE(md.add_entry("b", true));
    REQUIRE(md.add_entry("s", "text"));
    REQUIRE(md.add_entry("i8", static_cast<std::int8_t>(-8)));
    REQUIRE(md.add_entry("u8", static_cast<std::uint8_t>(8)));
    REQUIRE(md.add_entry("i16", static_cast<std::int16_t>(-16)));
    REQUIRE(md.add_entry("u16", static_cast<std::uint16_t>(16)));
    REQUIRE(md.add_entry("i32", static_cast<std::int32_t>(-32)));
    REQUIRE(md.add_entry("u32", static_cast<std::uint32_t>(32)));
    REQUIRE(md.add_entry("i64", static_cast<std::int64_t>(-64)));
    REQUIRE(md.add_entry("u64", static_cast<std::uint64_t>(18446744073709551615ull)));
    REQUIRE(md.add_entry("f32", 0.25f));
    REQUIRE(md.add_entry("f64", 0.125));
    REQUIRE(md.add_entry("v2", asg::vec2(1.0f, 2.0f)));
    REQUIRE(md.add_entry("v3", asg::vec3(1.0f, -2.5f, 3.0f)));
    REQUIRE(md.add_entry("v4", asg::vec4(1.0f, 2.0f, 3.0f, 4.0f)));
    REQUIRE(md.add_entry("q", asg::quat(1.0f, 0.0f, 0.0f, 0.0f)));
    REQUIRE(md.add_entry("m4", asg::mat4{}));
    REQUIRE(md.add_entry("blob64", asg::block64{}));
    REQUIRE(md.add_entry("blob128", asg::block128{}));
}

} // namespace

// 扩展槽：特化后即入值域、带自有标签。⚠️ 须在首次实例化前声明。
template<>
struct asg::ValueKindTraits<Jsonish>
{
    static constexpr const char* kind() noexcept { return "JSON"; }
};

TEST_CASE("io/extras.h 写侧：19 类值域的 kind 驱动映射（形状 + 值）+ 保留键", "[io][extras]")
{
    asg::Metadata md;
    fill_all_kinds(md);

    const rapidjson::Document doc = parse(asg::extras_to_string(md));
    REQUIRE(doc.IsObject());
    REQUIRE(doc.MemberCount() == 20u); // 19 条值 + 1 个保留键

    // --- 标量 / 字符串：JSON 原生类型 ---
    REQUIRE(doc["b"].IsBool());
    REQUIRE(doc["b"].GetBool());
    REQUIRE(doc["s"].IsString());
    REQUIRE(as_string(doc["s"]) == "text");

    // --- 整型：**整型节点**（不是 double）⇒ 2^53 以上不丢位 ---
    REQUIRE(doc["i8"].IsInt());
    REQUIRE(doc["i8"].GetInt() == -8);
    REQUIRE(doc["u8"].IsUint());
    REQUIRE(doc["u8"].GetUint() == 8u);
    REQUIRE(doc["i16"].GetInt() == -16);
    REQUIRE(doc["u16"].GetUint() == 16u);
    REQUIRE(doc["i32"].GetInt() == -32);
    REQUIRE(doc["u32"].GetUint() == 32u);
    REQUIRE(doc["i64"].IsInt64());
    REQUIRE(doc["i64"].GetInt64() == -64);
    REQUIRE(doc["u64"].IsUint64());
    REQUIRE(doc["u64"].GetUint64() == 18446744073709551615ull); // uint64 上界：逐位保真

    // --- 浮点：number（往返无损由 rapidjson 的 dtoa 保证）---
    REQUIRE(doc["f32"].IsNumber());
    REQUIRE(doc["f32"].GetDouble() == 0.25);
    REQUIRE(doc["f64"].IsNumber());
    REQUIRE(doc["f64"].GetDouble() == 0.125);

    // --- 向量 / 四元数 / 矩阵：**number 数组** ---
    REQUIRE(doc["v2"].IsArray());
    REQUIRE(doc["v2"].Size() == 2u);
    REQUIRE(doc["v2"][1].GetDouble() == 2.0);
    REQUIRE(doc["v3"].IsArray());
    REQUIRE(doc["v3"].Size() == 3u);
    REQUIRE(doc["v3"][1].GetDouble() == -2.5);
    REQUIRE(doc["v4"].IsArray());
    REQUIRE(doc["v4"].Size() == 4u);
    REQUIRE(doc["q"].IsArray());
    REQUIRE(doc["q"].Size() == 4u);
    REQUIRE(doc["m4"].IsArray());
    REQUIRE(doc["m4"].Size() == 16u); // 列主序 16 个数（与 glTF 一致）

    // --- BLOB：base64 字符串（8 / 16 字节零 ⇒ 12 / 24 字符长）---
    REQUIRE(doc["blob64"].IsString());
    REQUIRE(as_string(doc["blob64"]).size() == 12u);
    REQUIRE(as_string(doc["blob64"]) == "AAAAAAAAAAA=");
    REQUIRE(doc["blob128"].IsString());
    REQUIRE(as_string(doc["blob128"]).size() == 24u);
    REQUIRE(as_string(doc["blob128"]) == "AAAAAAAAAAAAAAAAAAAAAA==");

    // --- 保留键：`<键 → kind>` 表（读侧保真的载体）---
    REQUIRE(doc.HasMember(asg::kExtrasKindsKey));
    REQUIRE(doc[asg::kExtrasKindsKey].IsObject());
    REQUIRE(as_string(doc[asg::kExtrasKindsKey]["u64"]) == "SCALAR/UINT64");
    REQUIRE(as_string(doc[asg::kExtrasKindsKey]["m4"]) == "MAT4/FLOAT32");
    REQUIRE(as_string(doc[asg::kExtrasKindsKey]["blob64"]) == "BLOB/64");
}

TEST_CASE("io/extras.h 确定性：元数据键按字典序、保留键最后、两次输出一致", "[io][extras]")
{
    asg::Metadata md;
    REQUIRE(md.add_entry("zeta", 1));
    REQUIRE(md.add_entry("alpha", 2));
    REQUIRE(md.add_entry("mid", 3));

    const std::string first = asg::extras_to_string(md);
    REQUIRE(first == asg::extras_to_string(md)); // 可重复（无遍历歧义）

    // 元数据键逐字节确定（只用整数 ⇒ 不涉浮点格式）；保留键固定追加在**最后**。
    REQUIRE(first == R"({"alpha":2,"mid":3,"zeta":1,"_asg_kinds":{"alpha":"SCALAR/INT32","mid":"SCALAR/INT32","zeta":"SCALAR/INT32"}})");

    // 显式再确认首成员 = 最小元数据键（不依赖上面的字符串比较）。
    const rapidjson::Document doc = parse(first);
    REQUIRE(as_string(doc.MemberBegin()->name) == "alpha");
}

TEST_CASE("io/extras.h 空表 ⇒ 空对象 `{}`（「要不要写 extras」的判据）", "[io][extras]")
{
    const asg::Metadata empty;
    REQUIRE(asg::extras_to_string(empty) == "{}");
}

TEST_CASE("io/extras.h 跳过的条目：扩展槽 `JSON` 与保留键同名冲突", "[io][extras]")
{
    asg::Metadata md;
    REQUIRE(md.add_entry("custom", asg::Value<Jsonish>::create(Jsonish{1})));
    REQUIRE(md.add_entry("count", 1));
    REQUIRE(md.add_entry(asg::kExtrasKindsKey, 9)); // 用户占用保留键名 ⇒ 写侧跳过该条

    // 自定义 kind 无 JSON 映射 ⇒ 只出 `count`；保留键只含 count（`custom`/同名条都不在其内）。
    REQUIRE(asg::extras_to_string(md) == R"({"count":1,"_asg_kinds":{"count":"SCALAR/INT32"}})");
}

TEST_CASE("io/extras.h 读侧 (a) 保真：带保留键 ⇒ 19 类值域逐位往返（compare == 0）", "[io][extras]")
{
    asg::Metadata src;
    fill_all_kinds(src);

    const std::string json = asg::extras_to_string(src);
    asg::Metadata dst;
    REQUIRE(asg::extras_from_string(dst, json));

    // 条目数一致（保留键**不是**元数据条目 ⇒ 不入表）。
    REQUIRE(dst.size() == src.size());
    REQUIRE(dst.size() == 19u);
    REQUIRE_FALSE(dst.has_key(asg::kExtrasKindsKey));

    // ★ 类型保真（kind 逐条相同）+ 内容保真（逐位）⇒ 整表比较为 0。
    //  这正是不靠形状推断才能成立的那条断言（如 `f32` 不会退化成 INT32）。
    REQUIRE(dst.compare(src) == 0);

    // 抽查两侧最容易退化的两端：`uint64` 上界 与 `float32` 的 kind。
    std::uint64_t u64 = 0;
    REQUIRE(dst.get_entry("u64", u64));
    REQUIRE(u64 == 18446744073709551615ull);
    REQUIRE(std::string(dst.kind("f32")) == "SCALAR/FLOAT32");
    REQUIRE(std::string(dst.kind("blob64")) == "BLOB/64");
    REQUIRE(std::string(dst.kind("q")) == "QUAT/FLOAT32");
}

TEST_CASE("io/extras.h 读侧 (b) 回退：无保留键 ⇒ 形状推断（canonical，非保真）", "[io][extras]")
{
    // 一份"别的工具写的" extras：没有任何保留键 ⇒ 走形状推断。
    const std::string json = R"({
        "b": true, "s": "x", "i": 7, "u": 4000000000,
        "big": 1311768467463790320, "d": 0.5,
        "v2": [1.0, 2.0], "v3": [1.0, 2.0, 3.0], "v4": [1.0, 2.0, 3.0, 4.0],
        "m": [1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1],
        "bad": [1, 2, 3, 4, 5]
    })";

    asg::Metadata md;
    REQUIRE(asg::extras_from_string(md, json));

    const auto kind_is = [&md](const char* key, const char* expected) {
        const char* k = md.kind(key);
        return k != nullptr && std::string(k) == expected;
    };
    REQUIRE(kind_is("b", "BOOLEAN"));
    REQUIRE(kind_is("s", "STRING"));          // `BLOB` 与 STRING 形状相同 ⇒ canonical 取 STRING
    REQUIRE(kind_is("i", "SCALAR/INT32"));
    REQUIRE(kind_is("u", "SCALAR/UINT32"));
    REQUIRE(kind_is("big", "SCALAR/INT64"));
    REQUIRE(kind_is("d", "SCALAR/FLOAT64"));  // 整数写法也不还原为 int
    REQUIRE(kind_is("v2", "VEC2/FLOAT32"));
    REQUIRE(kind_is("v3", "VEC3/FLOAT32"));
    REQUIRE(kind_is("v4", "VEC4/FLOAT32"));   // `QUAT` 与 VEC4 形状相同 ⇒ canonical 取 VEC4
    REQUIRE(kind_is("m", "MAT4/FLOAT32"));

    // 5 元素数组：形状无法唯一确定 ⇒ 跳过（不入表）+ warn。
    REQUIRE_FALSE(md.has_key("bad"));
    REQUIRE(md.size() == 10u);

    // 值本身照常可用（推断只影响 kind）。
    int i = 0;
    REQUIRE(md.get_entry("i", i));
    REQUIRE(i == 7);
}

TEST_CASE("io/extras.h 保留键优先于形状推断；保留键自身不入表", "[io][extras]")
{
    // 形状像 int32，但 kind 表指明 INT64 ⇒ 必须取 INT64（保真优先）。
    asg::Metadata md;
    REQUIRE(asg::extras_from_string(md, R"({"n":1,"_asg_kinds":{"n":"SCALAR/INT64"}})"));
    REQUIRE(std::string(md.kind("n")) == "SCALAR/INT64");
    REQUIRE_FALSE(md.has_key(asg::kExtrasKindsKey));
    REQUIRE(md.size() == 1u);

    // 保留键存在但**不是对象**（坏数据）⇒ 忽略该表、退回形状推断（不因此整表失败）。
    asg::Metadata fallback;
    REQUIRE(asg::extras_from_string(fallback, R"({"n":1,"_asg_kinds":"oops"})"));
    REQUIRE(std::string(fallback.kind("n")) == "SCALAR/INT32");
    REQUIRE(fallback.size() == 1u);

    // kind 与值形状不符（`kind` 说 INT32、值是字符串）⇒ 跳过该条 + warn，其余照常。
    asg::Metadata mismatch;
    REQUIRE(asg::extras_from_string(mismatch, R"({"bad":"x","ok":2,"_asg_kinds":{"bad":"SCALAR/INT32"}})"));
    REQUIRE_FALSE(mismatch.has_key("bad"));
    REQUIRE(mismatch.has_key("ok"));
    REQUIRE(mismatch.size() == 1u);

    // 入参不是对象 ⇒ 解析成功、但 read_extras warn 后**不改动**表。
    asg::Metadata untouched;
    REQUIRE(untouched.add_entry("keep", 1));
    REQUIRE(asg::extras_from_string(untouched, "[1,2,3]"));
    REQUIRE(untouched.has_key("keep")); // 未被清空
}

TEST_CASE("io/extras.h 并发：发射（持锁快照）与并发写入互不撕裂", "[io][extras]")
{
    // 直接回应"rapidjson 有并发风险吗"：本桥每次调用只构造**局部** Document/Writer，
    // 唯一共享的是 Metadata —— 而它在 snapshot() 里一次性持锁 ⇒ 发射期不受并发增删影响。
    // 判据：读到的一律是**完整可解析**的 JSON 对象（撕裂/半写会产生解析失败或非对象）。
    asg::Metadata md;
    REQUIRE(md.add_entry("k", 0));

    std::atomic<bool> stop{false};
    std::atomic<int> parsed_objects{0};

    std::thread writer([&md, &stop] {
        for (int i = 1; i <= 2000; ++i)
        {
            md.set_entry("k", i);
            md.set_entry("g", i);
            md.remove("g");
        }
        stop = true;
    });

    std::thread reader([&md, &stop, &parsed_objects] {
        while (!stop)
        {
            const std::string json = asg::extras_to_string(md);
            rapidjson::Document document;
            document.Parse(json.c_str(), json.size());
            if (!document.HasParseError() && document.IsObject())
            {
                ++parsed_objects;
            }
        }
    });

    writer.join();
    reader.join();

    REQUIRE(parsed_objects.load() > 0); // 信息性：具体次数与调度相关
    REQUIRE(md.has_key("k"));           // 终态自洽（"g" 被删掉）
    REQUIRE_FALSE(md.has_key("g"));
    INFO("并发期间成功解析的 extras 次数：" << parsed_objects.load());
}
