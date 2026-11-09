// ---------------------------------------------------------------------------
// 测 include/asg/core/observer_ptr.h（族 2 Object 族补测，2026-09-04）。
// 覆盖：弱引用不计数、valid/可观察、与 ref_ptr/裸指针比较、转强引用（宿主
// 存活时 +1）、宿主销毁后断链失效（valid=false、转强为空 ref_ptr）。
//
// 2026-10-29：观察者能力从 `Object` 下移到 `ObservableObject`（见 core/observable.h），
// 故宿主类型从 `Object` 改为 `ObservableObject`（编译器会拒绝 `observer_ptr<Object>`）。
// ---------------------------------------------------------------------------

#include <asg/core/observable.h>
#include <asg/core/observer_ptr.h>
#include <asg/nodes/geometry.h>

#include <catch2/catch_test_macros.hpp>

#include <type_traits>

// 负向契约（编译期）：只有声明了 Observable 的类型才能被 observer_ptr 观察。
// `Geometry`（Node 派生，非 ObservableObject）没有 `get_or_create_observer_hook` ⇒
// `observer_ptr<Geometry>` 编译失败。用 `is_base_of` 间接钉住（MSVC 下 requires
// 对"成员不存在"是硬错误，不能直接探测）。
static_assert(!std::is_base_of_v<asg::ObservableObject, asg::Geometry>,
              "Geometry 未声明 Observable，observer_ptr<Geometry> 必须编不过");
static_assert(std::is_base_of_v<asg::ObservableObject, asg::ObservableObject>,
              "ObservableObject 自身可被观察");

TEST_CASE("core/observer_ptr.h 弱引用观察与比较", "[core][observer_ptr]")
{
    auto host = asg::ObservableObject::create();
    REQUIRE(host->reference_count() == 1);

    // 从强引用观察；weak 不持有宿主强引用。
    asg::observer_ptr<asg::ObservableObject> obs(host);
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
    asg::observer_ptr<asg::ObservableObject> empty;
    REQUIRE_FALSE(empty.valid());
    REQUIRE_FALSE(static_cast<bool>(empty));
    REQUIRE(empty == static_cast<asg::ObservableObject*>(nullptr));
    REQUIRE(empty == asg::observer_ptr<asg::ObservableObject>{});
    // 空观察者 ≠ 正观察非空宿主的观察者（断链钩子实例不同）。
    REQUIRE_FALSE(empty == obs);
}

TEST_CASE("core/observer_ptr.h 宿主销毁后断链失效", "[core][observer_ptr]")
{
    auto host = asg::ObservableObject::create();
    asg::observer_ptr<asg::ObservableObject> obs(host);
    REQUIRE(obs.valid());

    // 释放宿主唯一强引用 → 宿主销毁 → 观察者断链失效。
    host.reset();
    REQUIRE_FALSE(obs.valid());
    REQUIRE_FALSE(static_cast<bool>(obs));

    // 断链后再转强引用返回空 ref_ptr（安全，不触碰已销毁宿主）。
    asg::ref_ptr<asg::ObservableObject> gone = obs;
    REQUIRE(gone == nullptr);

    // 观察者 reset 后与空观察者等价。
    obs.reset();
    REQUIRE_FALSE(obs);
    REQUIRE(obs == static_cast<asg::ObservableObject*>(nullptr));
}
