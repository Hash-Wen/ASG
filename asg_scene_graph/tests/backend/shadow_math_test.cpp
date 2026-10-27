// ---------------------------------------------------------------------------
// v7 阴影 `S2b-2`：光视图正交基与正交投影（纯函数单测）。
//
// 为什么值得单测：有向光只有**方向向量**，光空间矩阵要自己造。造错了的表现是
// "阴影出现在错误的位置/方向反了/整块没阴影"，而且**不会报任何错** —— 只能靠数值断言抓。
// ---------------------------------------------------------------------------

#include <asg/backend/shadow_math.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

namespace
{
using asg::dot;
using asg::mat4;
using asg::vec3;
using asg::vec4;
using asg::backend::ShadowExtent;
using asg::backend::shadow_basis;
using asg::backend::shadow_view_proj;
} // namespace

TEST_CASE("shadow/光视图基：任意方向都正交且互不退化", "[shadow][math]")
{
    const vec3 directions[] = {
        vec3{-0.3f, -1.0f, -0.2f}, // 常见斜向下光
        vec3{0.0f, -1.0f, 0.0f},   // **退化候选**：与标准 up 平行
        vec3{0.0f, 0.0f, -1.0f},   // 另一个轴
        vec3{1.0f, 1.0f, 1.0f},    // 归一化前的斜向
    };

    for (const vec3& dir : directions)
    {
        vec3 right{};
        vec3 up{};
        shadow_basis(dir, right, up);

        INFO("dir = " << dir.x << "," << dir.y << "," << dir.z);
        // ① 三个轴单位长
        REQUIRE(std::fabs(asg::length(right) - 1.0f) < 1e-5f);
        REQUIRE(std::fabs(asg::length(up) - 1.0f) < 1e-5f);
        // ② 两两正交
        REQUIRE(std::fabs(dot(right, up)) < 1e-5f);
        REQUIRE(std::fabs(dot(right, asg::normalize(dir))) < 1e-5f);
        REQUIRE(std::fabs(dot(up, asg::normalize(dir))) < 1e-5f);
    }
}

TEST_CASE("shadow/光视图投影：包围球落在裁剪体内且中心在近平面附近", "[shadow][math]")
{
    const vec3 dir = asg::normalize(vec3{-0.4f, -1.0f, -0.3f});
    const vec3 center{2.0f, 1.0f, -3.0f}; // 故意偏离原点
    ShadowExtent extent;
    extent.radius = 5.0f;
    const mat4 vp = shadow_view_proj(dir, center, extent);

    // ① 球心投影到 NDC 的 xy ≈ (0,0)（正交投影以球心为中心）
    const vec4 clip_center = vp * vec4{center.x, center.y, center.z, 1.0f};
    REQUIRE(clip_center.w == Catch::Approx(1.0f));
    REQUIRE(std::fabs(clip_center.x) < 1e-5f);
    REQUIRE(std::fabs(clip_center.y) < 1e-5f);

    // ② 球面上 6 个轴端点都在 NDC [-1,1] 内（含 z ∈ [0,1]）
    vec3 right{};
    vec3 up{};
    shadow_basis(dir, right, up);
    const vec3 forward = dir;
    const vec3 samples[] = {
        center + right * extent.radius, center - right * extent.radius,
        center + up * extent.radius,    center - up * extent.radius,
        center + forward * extent.radius, center - forward * extent.radius,
    };
    for (const vec3& p : samples)
    {
        const vec4 clip = vp * vec4{p.x, p.y, p.z, 1.0f};
        INFO("p = " << p.x << "," << p.y << "," << p.z << " → clip = " << clip.x << ","
                    << clip.y << "," << clip.z << "," << clip.w);
        REQUIRE(clip.w == Catch::Approx(1.0f));
        REQUIRE(std::fabs(clip.x) <= 1.0f + 1e-4f);
        REQUIRE(std::fabs(clip.y) <= 1.0f + 1e-4f);
        REQUIRE(clip.z >= -1e-4f);
        REQUIRE(clip.z <= 1.0f + 1e-4f);
    }

    // ③ 沿光**反方向**（更靠近光源）的点，深度应更小（更近）—— 验证 z 方向没写反
    const vec3 nearer = center - forward * (extent.radius * 0.5f);
    const vec3 farther = center + forward * (extent.radius * 0.5f);
    const float z_near = (vp * vec4{nearer.x, nearer.y, nearer.z, 1.0f}).z;
    const float z_far = (vp * vec4{farther.x, farther.y, farther.z, 1.0f}).z;
    REQUIRE(z_near < z_far);
}

// ---------------------------------------------------------------------------
// 乘积恒等（v7 阴影排障）：`vp * 单位矩阵` 必须**逐元素等于** `vp`。
// 为什么单独测这条：阴影趟写深度图用 `vp * world`，主 pass 采样用裸 `vp`；
// 若这条不成立，两者就不是同一个投影 —— 表现是"接收面整片自阴影"，极难定位。
// ---------------------------------------------------------------------------
TEST_CASE("shadow: vp * 单位矩阵 == vp（乘积语义自检）", "[shadow]")
{
    ShadowExtent extent;
    extent.radius = 2.0f;
    const mat4 vp = shadow_view_proj(normalize(vec3{0.4f, -1.0f, 0.3f}), vec3{0.0f, 0.0f, 0.0f},
                                     extent);
    const mat4 identity; // 默认构造 = 单位矩阵
    const mat4 product = vp * identity;
    for (int c = 0; c < 4; ++c)
    {
        for (int r = 0; r < 4; ++r)
        {
            INFO("element [" << c << "][" << r << "] = " << product.value[c][r]
                             << " vs " << vp.value[c][r]);
            REQUIRE(std::fabs(product.value[c][r] - vp.value[c][r]) < 1e-6f);
        }
    }
}