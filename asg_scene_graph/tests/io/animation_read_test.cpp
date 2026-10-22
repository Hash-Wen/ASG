// ---------------------------------------------------------------------------
// glTF 动画解析单测（io 域，v7 `V7.5` 步②）
//
// 判据（Khronos 官方 `InterpolationTest` 资产）：
//   - `animations[]` 必须**全部**读出来（9 条：Step/Linear/CubicSpline × T/R/S）；
//   - 每条至少 1 条通道、`duration() > 0`；
//   - 三种插值都能被识别（否则后面运行时只会走 LINEAR，静默丢语义）；
//   - 旋转通道是 4 分量、平移/缩放是 3 分量（`stride()` 由 path 决定）。
//
// ⚠️ 该资产**不含蒙皮**（纯节点 TRS）——正是第一刀的范围；蒙皮资产（CesiumMan）留到下一阶段。
// ---------------------------------------------------------------------------

#include <asg/animation/animation.h>
#include <asg/io/gltf.h>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

namespace
{
std::string asset_path(const char* relative)
{
    return std::string(ASG_TEST_ASSET_DIR) + "/" + relative;
}
} // namespace

TEST_CASE("io/gltf 动画解析：InterpolationTest 的 9 条动画", "[io][animation][gltf]")
{
    std::vector<asg::Animation> animations;
    const asg::ref_ptr<asg::Object> root =
        asg::read_gltf(asg::Path(asset_path("InterpolationTest/glTF/InterpolationTest.gltf")), {},
                       &animations);

    REQUIRE(root != nullptr);
    REQUIRE(animations.size() == 9u);

    bool has_step = false;
    bool has_linear = false;
    bool has_cubic = false;
    bool has_rotation = false;
    bool has_translation = false;
    bool has_scale = false;

    for (const asg::Animation& animation : animations)
    {
        REQUIRE(!animation.name.empty());
        REQUIRE(!animation.channels.empty());
        REQUIRE(animation.duration() > 0.0f);

        for (const asg::AnimationChannel& channel : animation.channels)
        {
            REQUIRE(channel.key_count() > 0u);
            REQUIRE(channel.values.size() == channel.key_count() * channel.stride());

            // 时间轴必须单调不减（插值前提）。
            for (std::size_t i = 1; i < channel.times.size(); ++i)
            {
                REQUIRE(channel.times[i] >= channel.times[i - 1]);
            }

            has_step = has_step || channel.interpolation == asg::AnimationInterpolation::Step;
            has_linear = has_linear || channel.interpolation == asg::AnimationInterpolation::Linear;
            has_cubic = has_cubic || channel.interpolation == asg::AnimationInterpolation::CubicSpline;
            has_rotation = has_rotation || channel.path == asg::AnimationPath::Rotation;
            has_translation = has_translation || channel.path == asg::AnimationPath::Translation;
            has_scale = has_scale || channel.path == asg::AnimationPath::Scale;

            // 分量数：旋转 4（四元数），平移/缩放 3。
            const std::size_t components = (channel.path == asg::AnimationPath::Rotation) ? 4u : 3u;
            REQUIRE(channel.stride() == components * channel.value_slots());
        }
    }

    // 三种插值与三条路径都必须被覆盖到（否则解析器在静默丢数据）。
    REQUIRE(has_step);
    REQUIRE(has_linear);
    REQUIRE(has_cubic);
    REQUIRE(has_rotation);
    REQUIRE(has_translation);
    REQUIRE(has_scale);
}

TEST_CASE("io/gltf 动画解析：无 animations 的文件返回空表", "[io][animation][gltf]")
{
    std::vector<asg::Animation> animations;
    const asg::ref_ptr<asg::Object> root =
        asg::read_gltf(asg::Path(asset_path("ToyCar/glTF/ToyCar.gltf")), {}, &animations);

    REQUIRE(root != nullptr);
    REQUIRE(animations.empty()); // 无动画 ⇒ 空表（不是错误）
}
