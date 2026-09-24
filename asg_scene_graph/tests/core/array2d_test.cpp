// ---------------------------------------------------------------------------
// 测 include/asg/core/array2d.h（Array2D<T> 二维数据数组，族 3 数据族补测）。
// 当前覆盖：宽高构造与元数据、行主序 index、set/operator()/at 2D 访问、
// 范围迭代、拷贝构造/clone 一致、compare 逐元素差异。
// 深化方向：data_release、read/write 序列化。
// ---------------------------------------------------------------------------

#include <asg/core/array2d.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("core/array2d.h 二维访问/迭代/比较", "[core][array2d][data][compare]")
{
    // 宽高构造 + 元数据。
    auto m = asg::IntArray2D::create(3, 2);
    REQUIRE(m->dimensions() == 2);
    REQUIRE(m->width() == 3);
    REQUIRE(m->height() == 2);
    REQUIRE(m->depth() == 1);
    REQUIRE(m->value_count() == 6);
    REQUIRE(m->value_size() == sizeof(std::int32_t));
    REQUIRE(m->data_size() == 6 * sizeof(std::int32_t));

    // 行主序线性索引：index(i, j) = j*width + i。
    REQUIRE(m->index(2, 1) == 1 * 3 + 2);
    REQUIRE(m->index(0, 0) == 0);
    REQUIRE(m->index(2, 1) == 5); // 最后元素

    // 显式清零（Array2D 分配的元素不保证零初始化），保证后续求和确定。
    for (uint32_t j = 0; j < 2; ++j)
    {
        for (uint32_t i = 0; i < 3; ++i)
        {
            m->set(i, j, 0);
        }
    }

    // set / operator() / at（2D 与线性）。
    m->set(2, 1, 42);
    REQUIRE((*m)(2, 1) == 42);
    REQUIRE(m->at(2, 1) == 42);
    REQUIRE(m->at(5) == 42);
    (*m)(0, 0) = 1;

    // 范围迭代合计（其余 4 元素已清零）。
    std::int32_t total = 0;
    for (const auto& v : *m)
    {
        total += v;
    }
    REQUIRE(total == 43);

    // 拷贝构造 / clone 一致。
    auto copy = asg::IntArray2D::create(*m);
    REQUIRE(copy->compare(*m) == 0);
    auto cloned = m->clone(asg::CopyOp{}).cast<asg::IntArray2D>();
    REQUIRE(cloned != nullptr);
    REQUIRE(cloned->compare(*m) == 0);

    // 逐元素差异导致 compare 非零（diff 同样先清零再制造一处差异）。
    auto diff = asg::IntArray2D::create(3, 2);
    for (uint32_t j = 0; j < 2; ++j)
    {
        for (uint32_t i = 0; i < 3; ++i)
        {
            diff->set(i, j, 0);
        }
    }
    diff->set(0, 0, 9);
    REQUIRE(diff->compare(*m) != 0);
}
