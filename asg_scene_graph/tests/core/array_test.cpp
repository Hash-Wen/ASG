// ---------------------------------------------------------------------------
// 测 include/asg/core/array.h（Array<T> 一维数据数组，族 3 数据族补测）。
// 当前覆盖：initializer_list 构造、维度/尺寸/步长元数据、operator[]/at 访问、
// 范围迭代、拷贝构造/clone 一致、compare 逐元素差异。
// 深化方向：storage/offset 子区间、data_release、read/write 序列化。
// ---------------------------------------------------------------------------

#include <asg/core/array.h>

#include <catch2/catch_test_macros.hpp>

#include <numeric>

TEST_CASE("core/array.h 一维访问/迭代/比较", "[core][array][data][compare]")
{
    // initializer_list 构造：内容与元数据。
    auto b = asg::IntArray::create({1, 2, 3});
    REQUIRE(b->dimensions() == 1);
    REQUIRE(b->width() == 3);
    REQUIRE(b->value_count() == 3);
    REQUIRE(b->value_size() == sizeof(std::int32_t));
    REQUIRE(b->data_size() == 3 * sizeof(std::int32_t));

    // operator[] / at / 下标写回。
    REQUIRE((*b)[0] == 1);
    REQUIRE(b->at(2) == 3);
    (*b)[0] = 10;
    REQUIRE((*b)[0] == 10);

    // 范围迭代（顺序合计）。
    auto b2 = asg::FloatArray::create({1.0f, 2.0f, 3.0f});
    float sum = 0.0f;
    for (const auto& v : *b2)
    {
        sum += v;
    }
    REQUIRE(sum == 6.0f);

    // 拷贝构造 / clone：内容一致。
    auto copy = asg::IntArray::create(*b);
    REQUIRE(copy->compare(*b) == 0);
    auto cloned = b->clone(asg::CopyOp{}).cast<asg::IntArray>();
    REQUIRE(cloned != nullptr);
    REQUIRE(cloned->compare(*b) == 0);

    // 逐元素差异导致 compare 非零（注意上面已把 b[0] 写为 10）。
    auto diff = asg::IntArray::create({10, 2, 4});
    REQUIRE(diff->compare(*b) != 0);
}
