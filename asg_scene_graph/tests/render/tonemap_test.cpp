#include <asg/render/tonemap.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

using asg::render::tone_map;
using asg::render::tonemap_aces;
using asg::render::tonemap_reinhard;
using asg::render::ToneMapOperator;
using asg::render::ToneMapSettings;
using asg::vec3;

namespace
{
constexpr float k_eps = 1e-6f;
} // namespace

// ---------------------------------------------------------------------------
// 关闭档：**逐位**原样返回（默认档零扰动的构造性保证）。
// 若这条红了，说明有人在 `None` 分支里加了算术 —— 既有场景会整体变色。
// ---------------------------------------------------------------------------
TEST_CASE("tonemap: 关闭档逐位原样返回", "[tonemap]")
{
    ToneMapSettings off; // 默认 op = None
    const vec3 samples[] = {vec3{0.0f, 0.0f, 0.0f}, vec3{0.25f, 1.0f, 3.7f},
                            vec3{123.5f, 0.001f, 0.5f}};
    for (const vec3& in : samples)
    {
        const vec3 out = tone_map(in, off);
        // 逐位比较：不能用 Approx（Approx 会吞掉"乘了 1.0 之外的东西"这类回归）
        REQUIRE(out.x == in.x);
        REQUIRE(out.y == in.y);
        REQUIRE(out.z == in.z);
    }
}

// ---------------------------------------------------------------------------
// 解析解锚点（CPU 侧 golden）：手算两式在各一个代表点上的值。
// 这两个数字就是 shader 侧同式实现的**对拍基准**。
// ---------------------------------------------------------------------------
TEST_CASE("tonemap: ACES 拟合的解析锚点", "[tonemap]")
{
    // ACES(x=1) = (1*(2.51*1+0.03)) / (1*(2.43*1+0.59)+0.14) = 2.54 / 3.16 = 0.803797...
    const vec3 y = tonemap_aces(vec3{1.0f, 1.0f, 1.0f});
    REQUIRE(y.x == Catch::Approx(2.54f / 3.16f).epsilon(1e-5));

    // 0 ⇒ 0（暗部不发光）
    const vec3 z = tonemap_aces(vec3{0.0f, 0.0f, 0.0f});
    REQUIRE(z.x == 0.0f);

    // 大输入收敛到 1：x=100 时 num/den = (100*251.03)/(100*243.59+0.14) ≈ 1.03 ⇒ clamp 到 1
    REQUIRE(tonemap_aces(vec3{100.0f, 100.0f, 100.0f}).x == 1.0f);
}

TEST_CASE("tonemap: Reinhard 扩展式的白点语义", "[tonemap]")
{
    // 白点 w：tone_map(w) 恰为 1 → w*(1+w/w²)/(1+w) = w*(1+1/w)/(1+w) = 1
    for (const float w : {1.0f, 3.0f, 8.0f})
    {
        const vec3 y = tonemap_reinhard(vec3{w, w, w}, w);
        REQUIRE(y.x == Catch::Approx(1.0f).epsilon(1e-5));
    }
    // 0 ⇒ 0
    REQUIRE(tonemap_reinhard(vec3{0.0f, 0.0f, 0.0f}, 3.0f).x == 0.0f);

    // ⚠️ `w = 1` 时扩展式退化为**恒等**：x(1+x/1)/(1+x) = x（不是经典 Reinhard 的 x/(1+x)）。
    // 经典 Reinhard 等价于 `w → ∞`。这条最初写成了 0.5，被单测当场抓出（概念错），
    // 记在这里避免以后再按直觉改回去。
    REQUIRE(tonemap_reinhard(vec3{1.0f, 1.0f, 1.0f}, 1.0f).x == Catch::Approx(1.0f));
    REQUIRE(tonemap_reinhard(vec3{0.5f, 0.5f, 0.5f}, 1.0f).x == Catch::Approx(0.5f));
}

// ---------------------------------------------------------------------------
// 结构性不变量：两个算子都必须**单调不减**且落在 [0,1]。
// 单调性 = "更亮的输入不该更暗"；这是色调映射最容易被写错的一条。
// ---------------------------------------------------------------------------
TEST_CASE("tonemap: 单调性与值域", "[tonemap]")
{
    ToneMapSettings aces;
    aces.op = ToneMapOperator::Aces;
    ToneMapSettings reinhard;
    reinhard.op = ToneMapOperator::Reinhard;
    reinhard.white_point = 3.0f;

    float prev_aces = -1.0f;
    float prev_rein = -1.0f;
    for (float v = 0.0f; v < 20.0f; v += 0.01f)
    {
        const vec3 a = tone_map(vec3{v, v, v}, aces);
        const vec3 r = tone_map(vec3{v, v, v}, reinhard);
        REQUIRE(a.x >= prev_aces - k_eps);
        REQUIRE(r.x >= prev_rein - k_eps);
        REQUIRE(a.x >= 0.0f);
        REQUIRE(a.x <= 1.0f);
        REQUIRE(r.x >= 0.0f);
        REQUIRE(r.x <= 1.0f);
        prev_aces = a.x;
        prev_rein = r.x;
    }
}

// ---------------------------------------------------------------------------
// 曝光是**线性乘子**且作用在曲线之前：`exposure=2` 的结果必须等于"输入翻倍后再映射"。
// 这条把"曝光放在曲线后"的实现区分开（那是常见错法）。
// ---------------------------------------------------------------------------
TEST_CASE("tonemap: 曝光作用在曲线之前", "[tonemap]")
{
    ToneMapSettings e2;
    e2.op = ToneMapOperator::Aces;
    e2.exposure = 2.0f;

    const vec3 in{0.3f, 0.3f, 0.3f};
    const vec3 a = tone_map(in, e2);
    const vec3 b = tonemap_aces(vec3{in.x * 2.0f, in.y * 2.0f, in.z * 2.0f});
    REQUIRE(a.x == Catch::Approx(b.x).epsilon(1e-6));
}

// ---------------------------------------------------------------------------
// 通道独立：三通道同值进 ⇒ 同值出（防止实现里串了通道/用了 luma 归一化）。
// ---------------------------------------------------------------------------
TEST_CASE("tonemap: 通道独立", "[tonemap]")
{
    ToneMapSettings aces;
    aces.op = ToneMapOperator::Aces;
    const vec3 y = tone_map(vec3{0.7f, 0.7f, 0.7f}, aces);
    REQUIRE(y.x == y.y);
    REQUIRE(y.y == y.z);
}
