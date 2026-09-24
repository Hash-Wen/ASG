// ---------------------------------------------------------------------------
// 测 include/pls/core/data.h（族 3 数据族收尾补测，2026-09-04）。
// 覆盖：
//   1. Properties 三态 compare（同/异/互逆）与 operator= 整表复制；
//   2. Properties::operator= 的 stride 保留语义（rhs.stride==0 时不覆盖目标）；
//   3. Data 便捷访问器（经 Array 实例）：stride() 回退 value_size、contiguous、
//      dynamic() 随 data_variance 变化、width()。
// ---------------------------------------------------------------------------

#include <pls/core/array.h>
#include <pls/core/data.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("core/data.h Properties compare 与 stride 保留", "[core][data][compare]")
{
    // 三态 compare：同构为 0；任一字段差异非 0（互逆亦非 0）。
    pls::Data::Properties a;
    pls::Data::Properties b;
    REQUIRE(a.compare(b) == 0);
    a.format = 37;
    REQUIRE(a.compare(b) != 0);
    REQUIRE(b.compare(a) != 0);

    // operator= 整表复制后 compare 为 0。
    a = b;
    REQUIRE(a.compare(b) == 0);

    // stride 保留语义：目标已有 stride 时，赋值的 rhs.stride==0 不覆盖目标。
    pls::Data::Properties target;
    target.stride = 32;
    pls::Data::Properties rhs;
    target = rhs;
    REQUIRE(target.stride == 32);

    // rhs.stride 非 0 时正常覆盖，其余字段一并复制。
    pls::Data::Properties t2;
    t2.stride = 1;
    pls::Data::Properties r2;
    r2.stride = 64;
    r2.format = 9;
    t2 = r2;
    REQUIRE(t2.stride == 64);
    REQUIRE(t2.format == 9);
}

TEST_CASE("core/data.h Data 便捷访问器（Array 实例）", "[core][data][compare]")
{
    auto arr = pls::UByteArray::create({1, 2, 3});
    REQUIRE(arr->width() == 3);
    REQUIRE(arr->value_size() == 1);

    // Array 构造以 value_size 为 min_stride 把 stride 提升到 1 → 默认连续。
    REQUIRE(arr->properties.stride == 1);
    REQUIRE(arr->stride() == 1);
    REQUIRE(arr->contiguous());

    // 显式 stride 使其不连续；访问器随之变化。
    arr->properties.stride = 2;
    REQUIRE(arr->stride() == 2);
    REQUIRE_FALSE(arr->contiguous());

    // dynamic() 随 data_variance 变化。
    REQUIRE_FALSE(arr->dynamic());
    arr->properties.data_variance = pls::DataVariance::DynamicData;
    REQUIRE(arr->dynamic());
    arr->properties.data_variance = pls::DataVariance::StaticData;
    REQUIRE_FALSE(arr->dynamic());
}
