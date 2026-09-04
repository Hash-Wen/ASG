// ---------------------------------------------------------------------------
// 测 include/pls/core/observer_ptr.h（族 2 Object 族补测，2026-09-04）。
// 覆盖：弱引用不计数、valid/可观察、与 ref_ptr/裸指针比较、转强引用（宿主
// 存活时 +1）、宿主销毁后断链失效（valid=false、转强为空 ref_ptr）。
// ---------------------------------------------------------------------------

#include <pls/core/observer_ptr.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("core/observer_ptr.h 弱引用观察与比较", "[core][observer_ptr]")
{
    auto host = pls::Object::create();
    REQUIRE(host->reference_count() == 1);

    // 从强引用观察；weak 不持有宿主强引用。
    pls::observer_ptr<pls::Object> obs(host);
    REQUIRE(obs.valid());
    REQUIRE(static_cast<bool>(obs));
    REQUIRE(host->reference_count() == 1); // 观察本身不计数

    // 与裸指针 / ref_ptr 比较。
    REQUIRE(obs == host.get());
    REQUIRE(obs == host);
    REQUIRE_FALSE(obs != host);

    // 转强引用：临时 +1，作用域结束回落。
    {
        auto strong = obs.ref_ptr();
        REQUIRE(strong == host);
        REQUIRE(host->reference_count() == 2);
    }
    REQUIRE(host->reference_count() == 1);

    // 空观察者：invalid、与 nullptr 相等、空-空相等。
    pls::observer_ptr<pls::Object> empty;
    REQUIRE_FALSE(empty.valid());
    REQUIRE_FALSE(static_cast<bool>(empty));
    REQUIRE(empty == static_cast<pls::Object*>(nullptr));
    REQUIRE(empty == pls::observer_ptr<pls::Object>{});
    // 空观察者 ≠ 正观察非空宿主的观察者（auxiliary 身份不同）。
    REQUIRE_FALSE(empty == obs);
}

TEST_CASE("core/observer_ptr.h 宿主销毁后断链失效", "[core][observer_ptr]")
{
    auto host = pls::Object::create();
    pls::observer_ptr<pls::Object> obs(host);
    REQUIRE(obs.valid());

    // 释放宿主唯一强引用 → 宿主销毁 → 观察者断链失效。
    host.reset();
    REQUIRE_FALSE(obs.valid());
    REQUIRE_FALSE(static_cast<bool>(obs));

    // 断链后再转强引用返回空 ref_ptr（安全，不触碰已销毁宿主）。
    pls::ref_ptr<pls::Object> gone = obs;
    REQUIRE(gone == nullptr);

    // 观察者 reset 后与空观察者等价。
    obs.reset();
    REQUIRE_FALSE(obs);
    REQUIRE(obs == static_cast<pls::Object*>(nullptr));
}
