// ---------------------------------------------------------------------------
// 测 include/pls/core/mipmap_layout.h 的序列化（read/write，P1-1 审计补全）。
// 用 ascii 格式流式 round-trip（ObjectFactory 已注册 MipmapLayout）验证
// mipmap_count + 逐级 x/y/z 的写读一致。
// ---------------------------------------------------------------------------

#include <pls/core/mipmap_layout.h>

#include <pls/io/ascii_input.h>
#include <pls/io/ascii_output.h>
#include <pls/io/object_factory.h>

#include <catch2/catch_test_macros.hpp>

#include <sstream>

TEST_CASE("core/mipmap_layout.h read/write ascii round-trip", "[core][mipmap_layout][serialize][round_trip]")
{
    auto src = pls::MipmapLayout::create(3);
    src->set(0, pls::Mipmap{256, 256, 1});
    src->set(1, pls::Mipmap{128, 128, 1});
    src->set(2, pls::Mipmap{64, 64, 1});

    // 写端：对象引用写盘（类名 + 内容）。
    std::ostringstream oss;
    pls::AsciiOutput out(oss);
    out.write(src.get());

    // 读端：按类名经 ObjectFactory 创建并回调 read()。
    std::istringstream iss(oss.str());
    pls::AsciiInput in(iss, pls::ObjectFactory::instance());
    auto obj = in.read();
    REQUIRE(obj != nullptr);

    auto dst = obj->cast<pls::MipmapLayout>();
    REQUIRE(dst != nullptr);
    REQUIRE(dst->class_name() == std::string("pls::MipmapLayout"));
    REQUIRE(dst->mipmaps.size() == 3);
    REQUIRE(dst->mipmaps[0].x == 256);
    REQUIRE(dst->mipmaps[0].y == 256);
    REQUIRE(dst->mipmaps[1].x == 128);
    REQUIRE(dst->mipmaps[1].z == 1);
    REQUIRE(dst->mipmaps[2].x == 64);
    REQUIRE(dst->mipmaps[2].y == 64);
}
