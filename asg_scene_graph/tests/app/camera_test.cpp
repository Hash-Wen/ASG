// camera 域单测 —— 被测头文件：include/asg/app/camera.h
//
// 覆盖用例（当前）：
//   1. `set_aspect_ratio` 只换 aspect 重算投影（保留 fov/near/far）—— 把 backlog 2026-09-12
//      「窗口缩放」②（画面被拉伸）的修复**断言化**（实现见 src/app/camera.cpp）。
//   2. 边界：从未 `set_perspective` / 传过自定义投影矩阵 / 非法 aspect ⇒ 一律不动作。
//
// 纯 CPU 用例（不建窗口、不需 GPU）：`Window` 侧的"回调里补帧"属 GPU/交互面，由
// `asg_examples` 手工抽验覆盖（见 docs/planning/roadmap_v5.md V5.3.3）。

#include <asg/app/camera.h>
#include <asg/maths/transform.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstddef>

namespace
{
constexpr float k_fov_y = 1.0f; // 弧度
constexpr float k_near = 0.1f;
constexpr float k_far = 1000.0f;

// 逐元素比较（投影矩阵是纯数据，逐位比较足够且无容差歧义）
bool same_matrix(const asg::mat4& lhs, const asg::mat4& rhs)
{
    for (std::size_t i = 0; i < 16; ++i)
    {
        if (lhs.data()[i] != rhs.data()[i])
        {
            return false;
        }
    }
    return true;
}
} // namespace

TEST_CASE("app/camera.h set_aspect_ratio 只换 aspect 重算投影", "[app][camera][resize]")
{
    auto camera = asg::Camera::create();
    camera->set_perspective(k_fov_y, 16.0f / 9.0f, k_near, k_far);
    const asg::mat4 before = camera->projection_matrix();
    CHECK(camera->aspect_ratio() == Catch::Approx(16.0f / 9.0f));

    camera->set_aspect_ratio(4.0f / 3.0f);

    // ① 确实变了（否则"跟随"没发生 —— 这条同时是"修复有效"的反证）
    CHECK_FALSE(same_matrix(before, camera->projection_matrix()));
    // ② 变成的正好是"以新 aspect 重算的透视矩阵" ⇒ 语义 = 只换 aspect，fov/near/far 未动
    CHECK(same_matrix(asg::perspective(k_fov_y, 4.0f / 3.0f, k_near, k_far), camera->projection_matrix()));
    // ③ 新 aspect 被记住（供下次比较 / 查询）
    CHECK(camera->aspect_ratio() == Catch::Approx(4.0f / 3.0f));
}

TEST_CASE("app/camera.h set_aspect_ratio 的边界：不覆盖自定义投影 / 忽略非法值", "[app][camera][resize]")
{
    auto camera = asg::Camera::create();

    SECTION("从未 set_perspective ⇒ 不凭空造透视矩阵")
    {
        const asg::mat4 identity_before = camera->projection_matrix();
        camera->set_aspect_ratio(2.0f);
        CHECK(same_matrix(identity_before, camera->projection_matrix()));
    }

    SECTION("set_projection_matrix 传自定义矩阵后 ⇒ 窗口缩放不得改写它")
    {
        camera->set_perspective(k_fov_y, 1.0f, k_near, k_far);
        const asg::mat4 custom = asg::perspective(0.7f, 3.0f, 0.5f, 50.0f);
        camera->set_projection_matrix(custom);

        camera->set_aspect_ratio(16.0f / 9.0f);
        CHECK(same_matrix(custom, camera->projection_matrix()));
    }

    SECTION("非法 aspect（0 / 负）⇒ 空操作")
    {
        camera->set_perspective(k_fov_y, 1.5f, k_near, k_far);
        const asg::mat4 keep = camera->projection_matrix();

        camera->set_aspect_ratio(0.0f);
        camera->set_aspect_ratio(-3.0f);
        CHECK(same_matrix(keep, camera->projection_matrix()));
    }
}
