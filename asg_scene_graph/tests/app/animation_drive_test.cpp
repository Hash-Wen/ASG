// ---------------------------------------------------------------------------
// 动画「每帧驱动」判据（v8 §B.0 **D-1**）
//
// 背景：数据层（`Animation`/`SkeletonData`/`AnimationGroup`）+ 求值器
//（`apply_animation`，header-only）+ 蒙皮 VS + `skin_matrices` **早就就绪**，
// 但 `Viewer::run` 从不调用它 ⇒ 蒙皮用的是**静止**关节矩阵，「动画已支持」是假的。
//
// 本文件钉住两件事（否则接回去又可能被删）：
//   ① `apply_animation(root, time)` **必须把结果写回 `MatrixTransform::matrix`**
//      —— 这是「固定时间点对拍」的前提（动画必须固定时间才可复现）；
//   ② `AnimationManager::bind + tick(dt)`（`Viewer::run` 每帧走的那条）也能写入。
//
// 为什么写回 `matrix` 这么重要：收集期的 `collect_transform_worlds`
//（`modern_path.cpp:1266`）累乘的就是这个矩阵 ⇒ 蒙皮关节矩阵与 TRS 动画**天然同源**。
// 若改成「直接改 `SkeletonData` 关节矩阵」，两条链会各算一套，画面撕裂。
// ---------------------------------------------------------------------------

#include <asg/animation/animation_player.h>
#include <asg/io/gltf.h>  // `read_gltf`：**直接**读，不依赖全局 ReaderWriter 注册
#include <asg/io/path.h>
#include <asg/maths/mat4.h>
#include <asg/nodes/group.h>
#include <asg/nodes/matrix_transform.h>

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <string>
#include <vector>

namespace
{

const char* animation_asset()
{
    return ASG_TEST_ASSET_DIR "/InterpolationTest/glTF/InterpolationTest.gltf";
}

void collect_transforms(asg::Node& node, std::vector<asg::MatrixTransform*>& out)
{
    if (auto* mt = node.cast<asg::MatrixTransform>(); mt != nullptr)
    {
        out.push_back(mt);
    }
    if (auto* group = node.cast<asg::Group>(); group != nullptr)
    {
        for (const auto& child : group->children())
        {
            if (child != nullptr)
            {
                collect_transforms(*child, out);
            }
        }
    }
}

bool same_matrix(const asg::mat4& lhs, const asg::mat4& rhs) noexcept
{
    return std::memcmp(&lhs, &rhs, sizeof(asg::mat4)) == 0;
}

} // namespace

TEST_CASE("app/animation 求值在固定时间点写回 MatrixTransform::matrix", "[app][animation]")
{
    // ⚠️ 用 `read_gltf` 而不是 `asg::read`：后者靠**全局已注册**的 ReaderWriter 插件，
    //    在 `[app]` 组单独跑时没人注册 ⇒ 读失败（实测）。直接调不依赖注册状态。
    const asg::ref_ptr<asg::Object> loaded = asg::read_gltf(asg::Path(std::string{animation_asset()}));
    REQUIRE(loaded != nullptr);
    auto root = loaded.cast<asg::Node>();
    REQUIRE(root != nullptr);

    std::vector<asg::MatrixTransform*> transforms;
    collect_transforms(*root, transforms);
    REQUIRE_FALSE(transforms.empty());

    // t = 0 的姿态快照
    REQUIRE(asg::apply_animation(*root, 0.0f) > 0u);
    std::vector<asg::mat4> pose_zero;
    pose_zero.reserve(transforms.size());
    for (const auto* mt : transforms)
    {
        pose_zero.push_back(mt->matrix);
    }

    // t = 0.5 必须产生**不同**的姿态（否则说明求值结果没写回场景图）
    REQUIRE(asg::apply_animation(*root, 0.5f) > 0u);
    bool changed = false;
    for (std::size_t i = 0; i < transforms.size(); ++i)
    {
        if (!same_matrix(transforms[i]->matrix, pose_zero[i]))
        {
            changed = true;
            break;
        }
    }
    REQUIRE(changed);
}

TEST_CASE("app/animation AnimationManager::tick 建轨并推进", "[app][animation]")
{
    const asg::ref_ptr<asg::Object> loaded = asg::read_gltf(asg::Path(std::string{animation_asset()}));
    REQUIRE(loaded != nullptr);
    auto root = loaded.cast<asg::Node>();
    REQUIRE(root != nullptr);

    asg::AnimationManager manager;
    manager.bind(*root);
    REQUIRE(manager.track_count() > 0u); // 场景里确实有 `AnimationGroup`（glTF 读入时建的）

    // `bind` 建轨时 `playing` 默认 true ⇒ 不需要额外 `play()` 就会推进。
    REQUIRE(manager.tick(0.5f) > 0u); // 有通道被写入

    // 再推进一帧，仍应持续写入（不是只在第一帧生效）。
    REQUIRE(manager.tick(0.5f) > 0u);
}
