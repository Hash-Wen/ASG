// ---------------------------------------------------------------------------
// 测 include/pls/core/array3d.h（Array3D<T> 三维数据数组）。
// 当前覆盖：3D 访问/索引/尺寸、拷贝构造与 clone、compare 逐元素与维度差。
// 深化方向：storage 子区间、data_release、read/write 序列化。
// ---------------------------------------------------------------------------

#include <pls/core/array3d.h>

#include <pls/maths/vec3.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("core/array3d.h 3D 访问/拷贝/比较", "[core][array3d][data][compare]")
{
    // 带尺寸构造 + 3D 访问与索引。
    auto a = pls::UByteArray3D::create(2, 3, 4);
    REQUIRE(a->dimensions() == 3);
    REQUIRE(a->width() == 2);
    REQUIRE(a->height() == 3);
    REQUIRE(a->depth() == 4);
    REQUIRE(a->size() == 24);

    a->set(1, 2, 3, 42);
    REQUIRE((*a)(1, 2, 3) == 42);
    REQUIRE(a->at(1, 2, 3) == 42);
    REQUIRE(a->index(1, 2, 3) == 23); // k*w*h + j*w + i = 3*2*3 + 2*2 + 1

    // 填充构造 + 范围遍历。
    auto b = pls::FloatArray3D::create(2, 2, 2, 3.5f);
    for (const auto& v : *b)
    {
        REQUIRE(v == 3.5f);
    }

    // 拷贝构造 / clone 内容一致（Data 元数据 + 三维尺寸 + 逐元素）。
    auto c = pls::Vec3Array3D::create(2, 2, 2);
    (*c)(1, 1, 1) = pls::vec3(1.0f, 2.0f, 3.0f);
    REQUIRE(c->clone(pls::CopyOp{})->compare(*c) == 0);
    auto copy_ctor = pls::Vec3Array3D::create(*c);
    REQUIRE(copy_ctor->compare(*c) == 0);

    // 维度差与元素差导致 compare 非零。
    auto dim_diff = pls::IntArray3D::create(1, 1, 2);
    auto e = pls::IntArray3D::create(1, 1, 1, 1);
    REQUIRE(dim_diff->compare(*e) != 0);
    REQUIRE(e->compare(*pls::IntArray3D::create(1, 1, 1, 2)) != 0);
}
