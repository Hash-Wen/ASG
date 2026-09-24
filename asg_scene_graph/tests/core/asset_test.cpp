// ---------------------------------------------------------------------------
// 测 include/asg/core/asset.h 的**稳定身份**部分（D95 §7.1，2026-09-23）。
//
// ⚠️ 为什么用 `Material` 而不是直接造 `Asset`：`Asset::~Asset` 是 **protected**（生命周期只能
//    经引用计数归零后的协商删除，与 `Object` 同约定）⇒ **栈上无法实例化**，必须走
//    `create()` + `ref_ptr`。同理"拷贝"走仓库惯用法 `clone(CopyOp{})`。
//    （`tests/core/` 里跨域引用 `state/material.h` 有先例：`footprint_test.cpp` 同款。）
//
// 当前覆盖：
//   1. 默认未设置：`has_uuid() == false`，全 0 哨兵 ⇒ `uuid_text()` = 22 个 `A`；
//   2. `set_uuid()` / `uuid_text()` 的 **base64url 往返**（测试侧自带解码器对照；
//      且只用 `-`/`_` 两个替换字符、长度恰为 22、无 `=` 补齐）；
//   3. `generate_uuid()`：**version 7** / variant `0b10` / 两次生成不相同；
//   4. **克隆保留** uuid（D95 §7.1：导出据此把多份拷贝映射到同一 glTF 实体）；
//   5. `clear_uuid()` 回到哨兵。
// 体积台账（`Asset` = `Object` + 指针 + 16 B）由 `tests/core/footprint_test.cpp` 打印与断言。
// ---------------------------------------------------------------------------

#include <asg/core/asset.h>

#include <asg/core/copy_op.h> // clone(CopyOp{})
#include <asg/core/ref_ptr.h>
#include <asg/state/material.h> // 具象 Asset 派生类型（`Asset` 析构 protected ⇒ 不直接实例化）

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>

namespace
{

bool same(const asg::block128& lhs, const asg::block128& rhs)
{
    return std::equal(std::begin(lhs.value), std::end(lhs.value), std::begin(rhs.value));
}

asg::block128 make_id()
{
    asg::block128 id{};
    for (int i = 0; i < 16; ++i)
    {
        id.value[i] = static_cast<std::uint8_t>(i + 1); // 01 02 … 10
    }
    return id;
}

// base64url（无补齐）解码器 —— **只在测试侧**做对照（生产侧只编码；读侧 round-trip 属后续步骤，
// 见 `planning/gltf_export_modes.md` §8）。
asg::block128 decode_base64url(const std::string& text)
{
    static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    auto index_of = [](char c) {
        for (int i = 0; i < 64; ++i)
        {
            if (alphabet[i] == c)
            {
                return i;
            }
        }
        return -1;
    };

    asg::block128 out{};
    std::uint32_t buffer = 0;
    int bits = 0;
    std::size_t written = 0;
    for (const char c : text)
    {
        buffer = ((buffer << 6) | static_cast<std::uint32_t>(index_of(c))) & 0xFFFFu;
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            if (written < 16u)
            {
                out.value[written] = static_cast<std::uint8_t>((buffer >> bits) & 0xFFu);
                ++written;
            }
        }
    }
    return out;
}

} // namespace

TEST_CASE("core/asset.h 稳定身份：哨兵 / base64url 往返 / v7 / 克隆保留", "[core][asset][uuid]")
{
    SECTION("默认未设置 = 全 0 哨兵")
    {
        const auto asset = asg::Material::create();
        REQUIRE_FALSE(asset->has_uuid());
        REQUIRE(asset->uuid_text() == std::string(22, 'A')); // 全 0 的 base64url
    }

    SECTION("set_uuid / uuid_text：22 字符 base64url，往返无损")
    {
        const asg::block128 id = make_id();
        const auto asset = asg::Material::create();
        asset->set_uuid(id);

        REQUIRE(asset->has_uuid());
        REQUIRE(asset->uuid_text().size() == 22u); // 16 B → 22 字符（**无 `=` 补齐**）
        REQUIRE(same(decode_base64url(asset->uuid_text()), id));
        REQUIRE(asset->uuid_text().find('+') == std::string::npos); // base64**url** 字母表
        REQUIRE(asset->uuid_text().find('/') == std::string::npos);
        REQUIRE(asset->uuid_text().find('=') == std::string::npos);
    }

    SECTION("clear_uuid 回到哨兵")
    {
        const auto asset = asg::Material::create();
        asset->generate_uuid();
        REQUIRE(asset->has_uuid());
        asset->clear_uuid();
        REQUIRE_FALSE(asset->has_uuid());
        REQUIRE(asset->uuid_text() == std::string(22, 'A'));
    }

    SECTION("generate_uuid：version 7 / variant 0b10 / 两次不相同")
    {
        const auto first = asg::Material::create();
        first->generate_uuid();
        const auto* bytes = first->uuid().value;
        REQUIRE((bytes[6] >> 4) == 7u);    // version 半字节
        REQUIRE((bytes[8] >> 6) == 0b10u); // variant 高两位
        REQUIRE(first->has_uuid());

        const auto second = asg::Material::create();
        second->generate_uuid();
        REQUIRE_FALSE(same(first->uuid(), second->uuid())); // 随机段 ⇒ 不会相同
    }

    SECTION("set_uuid_text 往返（读侧还原）与非法输入 fail-closed")
    {
        const asg::block128 id = make_id();
        const auto source = asg::Material::create();
        source->set_uuid(id);

        const auto target = asg::Material::create();
        REQUIRE(target->set_uuid_text(source->uuid_text()));
        REQUIRE(same(target->uuid(), id));

        // 非法输入 ⇒ false 且**不改动**（"宁可没身份，不要错身份"）
        REQUIRE_FALSE(target->set_uuid_text("!!!!"));                // 字符表外
        REQUIRE_FALSE(target->set_uuid_text("AAA"));                 // 只解出 2 字节
        REQUIRE_FALSE(target->set_uuid_text(std::string(24, 'A'))); // 24 字符 ⇒ 18 字节（超长）
        REQUIRE(same(target->uuid(), id));                           // 仍保持原值
    }

    SECTION("克隆保留身份（导出据此去重）")
    {
        const asg::block128 id = make_id();
        const auto source = asg::Material::create();
        source->set_uuid(id);

        const auto clone = source->clone(asg::CopyOp{}).cast<asg::Material>();
        REQUIRE(clone != nullptr);
        REQUIRE(clone.get() != source.get());
        REQUIRE(clone->has_uuid());
        REQUIRE(same(clone->uuid(), id));
        REQUIRE(clone->uuid_text() == source->uuid_text());
    }
}
