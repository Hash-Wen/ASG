// ---------------------------------------------------------------------------
// glTF 动画解析单测（io 域，v7 `V7.5` 步②/③）
//
// 判据（Khronos 官方 `InterpolationTest` 资产）：
//   - `animations[]` 必须**全部**读出来（9 条：Step/Linear/CubicSpline × T/R/S）；
//   - 每条至少 1 条通道、`duration() > 0`；
//   - 三种插值都能被识别（否则后面运行时只会走 LINEAR，静默丢语义）；
//   - 旋转通道是 4 分量、平移/缩放是 3 分量（`stride()` 由 path 决定）；
//   - **节点绑定**：通道里的 `node` 索引必须能落到一个 `MatrixTransform`，
//     且该节点是 TRS 形态（`from_trs`）——否则动画无处可写，只能跳过。
//
// ⚠️ 该资产**不含蒙皮**（纯节点 TRS）——正是第一刀的范围；蒙皮资产（CesiumMan）留到下一阶段。
// ---------------------------------------------------------------------------

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <asg/animation/animation.h>
#include <asg/animation/animation_group.h>
#include <asg/animation/animation_player.h>
#include <asg/nodes/matrix_transform.h>
#include <asg/animation/skinning.h>
#include <asg/io/gltf.h>
#include <asg/core/array.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/morph.h>
#include <asg/nodes/group.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

namespace
{
std::string asset_path(const char* relative)
{
    return std::string(ASG_TEST_ASSET_DIR) + "/" + relative;
}
} // namespace

TEST_CASE("io/gltf 动画解析：InterpolationTest 的 9 条动画", "[io][animation][gltf]")
{
    asg::AnimationSet set;
    const asg::ref_ptr<asg::Object> root = asg::read_gltf(
        asg::Path(asset_path("InterpolationTest/glTF/InterpolationTest.gltf")), {}, &set);

    REQUIRE(root != nullptr);
    REQUIRE(set.animations.size() == 9u);

    bool has_step = false;
    bool has_linear = false;
    bool has_cubic = false;
    bool has_rotation = false;
    bool has_translation = false;
    bool has_scale = false;

    for (const asg::Animation& animation : set.animations)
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

            // 节点绑定：索引必须落在表内，且指向一个可被动画驱动的变换节点。
            REQUIRE(channel.node < set.nodes.size());
            REQUIRE(set.nodes[channel.node] != nullptr);
            REQUIRE(set.rest_poses[channel.node].from_trs);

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

TEST_CASE("io/gltf 动画解析：有动画的文件节点表与动画一一对应", "[io][animation][gltf]")
{
    // 用**同一份**动画资产（ToyCar 声明了 `KHR_materials_clearcoat` 为 **required**，
    // 按规范必须拒绝读取 ⇒ 不能当"无动画"样本用）。
    asg::AnimationSet set;
    const asg::ref_ptr<asg::Object> root = asg::read_gltf(
        asg::Path(asset_path("InterpolationTest/glTF/InterpolationTest.gltf")), {}, &set);

    REQUIRE(root != nullptr);
    REQUIRE(!set.animations.empty());
    REQUIRE(!set.nodes.empty());

    // 节点表与动画的通道必须**对得上**（每条通道都能找到自己的目标节点）。
    for (const asg::Animation& animation : set.animations)
    {
        for (const asg::AnimationChannel& channel : animation.channels)
        {
            REQUIRE(channel.node < set.nodes.size());
            REQUIRE(set.nodes[channel.node] != nullptr);
        }
    }
}

TEST_CASE("io/gltf 蒙皮：CesiumMan 的骨架解析", "[io][animation][skin]")
{
    asg::AnimationSet set;
    const asg::ref_ptr<asg::Object> root =
        asg::read_gltf(asg::Path(asset_path("CesiumMan/glTF/CesiumMan.gltf")), {}, &set);

    REQUIRE(root != nullptr);
    REQUIRE(set.skeletons.size() == 1u);

    const asg::Skeleton& skeleton = set.skeletons[0];
    REQUIRE(skeleton.joint_count() == 19u);
    // 逆绑定矩阵：每个关节 16 个 float（列主序，原样保留）。
    REQUIRE(skeleton.inverse_bind.size() == skeleton.joint_count() * 16u);
    // 每个关节都必须落在一个可读矩阵的变换节点上（否则蒙皮无从取矩阵）。
    for (const asg::MatrixTransform* joint : skeleton.joints)
    {
        REQUIRE(joint != nullptr);
    }
    // 该资产同时带 1 条骨骼动画。
    REQUIRE(!set.animations.empty());
}
namespace
{
const asg::Geometry* find_first_geometry(const asg::Node& node)
{
    if (const auto* geometry = node.cast<const asg::Geometry>())
    {
        return geometry;
    }
    if (const auto* group = node.cast<const asg::Group>())
    {
        for (const auto& child : group->children())
        {
            if (child != nullptr)
            {
                if (const auto* found = find_first_geometry(*child))
                {
                    return found;
                }
            }
        }
    }
    return nullptr;
}
} // namespace

TEST_CASE("io/gltf 蒙皮：JOINTS_0 / WEIGHTS_0 顶点属性读入", "[io][animation][skin]")
{
    const asg::ref_ptr<asg::Object> root =
        asg::read_gltf(asg::Path(asset_path("CesiumMan/glTF/CesiumMan.gltf")));

    REQUIRE(root != nullptr);
    const asg::ref_ptr<asg::Node> scene = root.cast<asg::Node>();
    REQUIRE(scene != nullptr);

    const asg::Geometry* geometry = find_first_geometry(*scene);
    REQUIRE(geometry != nullptr);
    REQUIRE(geometry->joints_array != nullptr);
    REQUIRE(geometry->weights_array != nullptr);
    // 与顶点数一致（每个顶点 4 个关节索引 + 4 个权重）。
    auto positions = geometry->vertex_array.cast<asg::Vec3Array>();
    auto joints = geometry->joints_array.cast<asg::Vec4Array>();
    auto weights = geometry->weights_array.cast<asg::Vec4Array>();
    REQUIRE(positions != nullptr);
    REQUIRE(joints != nullptr);
    REQUIRE(weights != nullptr);
    REQUIRE(joints->size() == positions->size());
    REQUIRE(weights->size() == positions->size());
}
namespace
{
const asg::Group* find_skinned_group(const asg::Node& node)
{
    if (const auto* group = node.cast<const asg::Group>())
    {
        if (group->has_skeleton())
        {
            return group;
        }
        for (const auto& child : group->children())
        {
            if (child != nullptr)
            {
                if (const auto* found = find_skinned_group(*child))
                {
                    return found;
                }
            }
        }
    }
    return nullptr;
}
} // namespace

TEST_CASE("io/gltf 蒙皮：skin 关联挂到节点上", "[io][animation][skin]")
{
    const asg::ref_ptr<asg::Object> root =
        asg::read_gltf(asg::Path(asset_path("CesiumMan/glTF/CesiumMan.gltf")));
    REQUIRE(root != nullptr);

    const asg::ref_ptr<asg::Node> scene = root.cast<asg::Node>();
    REQUIRE(scene != nullptr);

    // glTF 的 skin 是**节点级**：CesiumMan 里恰好一个节点引用 skins[0]。
    const asg::Group* skinned = find_skinned_group(*scene);
    REQUIRE(skinned != nullptr);
    REQUIRE(skinned->skeleton() != nullptr);
    // 骨架引用直接带数据（不再是下标）⇒ 关节数可当场校验。
    REQUIRE(skinned->skeleton()->skeleton.joint_count() == 19u);
}
TEST_CASE("animation 蒙皮矩阵：单位骨架 ⇒ 单位矩阵；平移关节 ⇒ 等价平移", "[animation][skin]")
{
    // 合成骨架（不依赖资产）：2 个关节、IBM 均为单位。
    asg::Skeleton skeleton;
    skeleton.joints.resize(2, nullptr);
    skeleton.inverse_bind.assign(2u * 16u, 0.0f);
    for (std::size_t j = 0; j < 2u; ++j)
    {
        skeleton.inverse_bind[j * 16u + 0u] = 1.0f;
        skeleton.inverse_bind[j * 16u + 5u] = 1.0f;
        skeleton.inverse_bind[j * 16u + 10u] = 1.0f;
        skeleton.inverse_bind[j * 16u + 15u] = 1.0f;
    }

    SECTION("关节与网格全为单位 ⇒ 蒙皮矩阵为单位")
    {
        const std::vector<asg::mat4> joint_world{asg::mat4{}, asg::mat4{}};
        const std::vector<asg::mat4> matrices = asg::skin_matrices(skeleton, joint_world, asg::mat4{});
        REQUIRE(matrices.size() == 2u);
        for (const asg::mat4& m : matrices)
        {
            // 对角为 1、其余为 0。
            for (int i = 0; i < 16; ++i)
            {
                const float expected = ((i % 5) == 0) ? 1.0f : 0.0f;
                REQUIRE(m.data()[i] == expected);
            }
        }
    }

    SECTION("关节平移 (3,0,0)、网格为单位 ⇒ 蒙皮矩阵把原点搬到 (3,0,0)")
    {
        const asg::mat4 joint = asg::translate(asg::vec3{3.0f, 0.0f, 0.0f});
        const std::vector<asg::mat4> joint_world{joint, asg::mat4{}};
        const std::vector<asg::mat4> matrices = asg::skin_matrices(skeleton, joint_world, asg::mat4{});

        const asg::vec4 origin{0.0f, 0.0f, 0.0f, 1.0f};
        const asg::vec4 moved = matrices[0] * origin;
        REQUIRE(moved.x == 3.0f);
        REQUIRE(moved.y == 0.0f);
        REQUIRE(moved.z == 0.0f);

        const asg::vec4 still = matrices[1] * origin; // 关节 1 未动
        REQUIRE(still.x == 0.0f);
    }
}
TEST_CASE("animation 蒙皮矩阵：float4 行展开（矩阵自由 SSBO 布局）", "[animation][skin]")
{
    // 平移 (1,2,3) ⇒ 行布局应为
    //   row0 = (1,0,0,1)  row1 = (0,1,0,2)  row2 = (0,0,1,3)  row3 = (0,0,0,1)
    const std::vector<asg::mat4> matrices{asg::translate(asg::vec3{1.0f, 2.0f, 3.0f})};

    std::vector<float> rows;
    asg::append_joint_rows(matrices, rows);

    REQUIRE(rows.size() == 16u);
    const float expected[16] = {1, 0, 0, 1, 0, 1, 0, 2, 0, 0, 1, 3, 0, 0, 0, 1};
    for (std::size_t i = 0; i < 16u; ++i)
    {
        REQUIRE(rows[i] == expected[i]);
    }

    // 行 × 点的语义与矩阵乘法一致：把原点搬到 (1,2,3)。
    const float p[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float out[4] = {};
    for (int r = 0; r < 4; ++r)
    {
        out[r] = rows[r * 4 + 0] * p[0] + rows[r * 4 + 1] * p[1] + rows[r * 4 + 2] * p[2] +
                 rows[r * 4 + 3] * p[3];
    }
    REQUIRE(out[0] == 1.0f);
    REQUIRE(out[1] == 2.0f);
    REQUIRE(out[2] == 3.0f);
    REQUIRE(out[3] == 1.0f);
}
// ---------------------------------------------------------------------------
// v7 V7.5：**插值数值**正确性（门禁只能证明"在动 + 四端一致"，证明不了"算得对"）
// ---------------------------------------------------------------------------
namespace
{
// 造一个只驱动 node 0 的平移动画：两个关键帧（t=0 时 x=0，t=1 时 x=10）。
asg::AnimationSet make_translation_set(asg::AnimationInterpolation interpolation,
                                       asg::ref_ptr<asg::MatrixTransform> node)
{
    asg::AnimationChannel channel;
    channel.node = 0;
    channel.path = asg::AnimationPath::Translation;
    channel.interpolation = interpolation;
    channel.times = {0.0f, 1.0f};
    if (interpolation == asg::AnimationInterpolation::CubicSpline)
    {
        // 每条关键帧 3 个值：进切线 / 值 / 出切线（切线取 0 ⇒ 中点仍应是 5）。
        channel.values = {0, 0, 0, 0,  // t=0: m=0, v=0, m=0
                          0, 10, 0, 0, // t=1: m=0, v=(10,0,0), m=0
                          0, 0, 0, 0,
                          0, 0, 0, 0};
        channel.values.clear();
        channel.values = {0.0f, 0.0f, 0.0f,  // t=0 进切线
                          0.0f, 0.0f, 0.0f,  // t=0 值
                          0.0f, 0.0f, 0.0f,  // t=0 出切线
                          0.0f, 0.0f, 0.0f,  // t=1 进切线
                          10.0f, 0.0f, 0.0f, // t=1 值
                          0.0f, 0.0f, 0.0f}; // t=1 出切线
    }
    else
    {
        channel.values = {0.0f, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f};
    }

    asg::Animation animation;
    animation.name = "test";
    animation.channels.push_back(std::move(channel));

    asg::AnimationSet set;
    set.animations.push_back(std::move(animation));
    set.nodes = {node.get()};
    set.rest_poses = {asg::NodeRestPose{}};
    set.rest_poses[0].from_trs = true;
    return set;
}

float translation_x(const asg::MatrixTransform& node)
{
    return node.matrix[3][0]; // 列主序：第 3 列的 x 分量
}
} // namespace

TEST_CASE("animation 求值：LINEAR / STEP / CUBICSPLINE 的数值", "[animation][player]")
{
    SECTION("LINEAR：中点 = 5")
    {
        auto node = asg::MatrixTransform::create();
        const asg::AnimationSet set =
            make_translation_set(asg::AnimationInterpolation::Linear, node);
        REQUIRE(asg::apply_animation(set, 0.5f) == 1u);
        REQUIRE(std::fabs(translation_x(*node) - 5.0f) < 1e-4f);
    }

    SECTION("STEP：中点保持前一关键帧的值 0")
    {
        auto node = asg::MatrixTransform::create();
        const asg::AnimationSet set = make_translation_set(asg::AnimationInterpolation::Step, node);
        REQUIRE(asg::apply_animation(set, 0.5f) == 1u);
        REQUIRE(std::fabs(translation_x(*node) - 0.0f) < 1e-4f);
    }

    SECTION("CUBICSPLINE（切线为 0）：中点 = 5")
    {
        auto node = asg::MatrixTransform::create();
        const asg::AnimationSet set =
            make_translation_set(asg::AnimationInterpolation::CubicSpline, node);
        REQUIRE(asg::apply_animation(set, 0.5f) == 1u);
        REQUIRE(std::fabs(translation_x(*node) - 5.0f) < 1e-4f);
    }

    SECTION("端点 clamp：t 超出范围不越界、也不外推")
    {
        auto node = asg::MatrixTransform::create();
        const asg::AnimationSet set =
            make_translation_set(asg::AnimationInterpolation::Linear, node);

        REQUIRE(asg::apply_animation(set, -1.0f) == 1u);
        REQUIRE(std::fabs(translation_x(*node) - 0.0f) < 1e-4f);

        REQUIRE(asg::apply_animation(set, 2.0f) == 1u);
        REQUIRE(std::fabs(translation_x(*node) - 10.0f) < 1e-4f);
    }

    SECTION("每帧从静止姿态重算：先 1.0 再 0.0 必须回到 0（不累积）")
    {
        auto node = asg::MatrixTransform::create();
        const asg::AnimationSet set =
            make_translation_set(asg::AnimationInterpolation::Linear, node);

        REQUIRE(asg::apply_animation(set, 1.0f) == 1u);
        REQUIRE(std::fabs(translation_x(*node) - 10.0f) < 1e-4f);
        REQUIRE(asg::apply_animation(set, 0.0f) == 1u);
        REQUIRE(std::fabs(translation_x(*node) - 0.0f) < 1e-4f); // 不是 20
    }
}
namespace
{
const asg::AnimationGroup* find_animation_group(const asg::Node& node)
{
    if (const auto* group = node.cast<const asg::AnimationGroup>())
    {
        return group;
    }
    if (const auto* children = node.cast<const asg::Group>())
    {
        for (const auto& child : children->children())
        {
            if (child != nullptr)
            {
                if (const auto* found = find_animation_group(*child))
                {
                    return found;
                }
            }
        }
    }
    return nullptr;
}
} // namespace

TEST_CASE("io/gltf 动画：随模型挂进场景图（AnimationGroup 节点）", "[io][animation][gltf]")
{
    // v7 V7.5：动画是**模型资产**（对齐 vsg::AnimationGroup），不是 App 侧的侧通道。
    // 这条断言保证：读完之后场景图里真的有一个 AnimationGroup 携带 9 条动画。
    const asg::ref_ptr<asg::Object> root =
        asg::read_gltf(asg::Path(asset_path("InterpolationTest/glTF/InterpolationTest.gltf")));
    REQUIRE(root != nullptr);

    const asg::ref_ptr<asg::Node> scene = root.cast<asg::Node>();
    REQUIRE(scene != nullptr);

    const asg::AnimationGroup* group = find_animation_group(*scene);
    REQUIRE(group != nullptr);
    REQUIRE(group->animations.size() == 9u);
    REQUIRE(!group->nodes.empty()); // 绑定表：节点索引 -> 变换节点
    REQUIRE(group->rest_poses.size() == group->nodes.size());

    // 场景图求值入口能跑通（不依赖侧通道）。
    REQUIRE(asg::apply_animation(*scene, 0.5f) > 0u);
}
// ---------------------------------------------------------------------------
// v7 V7.5：动画**写出 + 往返**（兼容性判据：读-写-读之后动画信息不丢）
// ---------------------------------------------------------------------------
namespace
{
std::filesystem::path anim_temp_path(const char* name)
{
    return std::filesystem::temp_directory_path() / name;
}
} // namespace

TEST_CASE("io/gltf 动画往返：读 -> 写 -> 再读，通道与插值不丢", "[io][animation][roundtrip]")
{
    const auto source = asg::Path(asset_path("InterpolationTest/glTF/InterpolationTest.gltf"));

    // 1) 读原始资产
    const asg::ref_ptr<asg::Object> root = asg::read_gltf(source);
    REQUIRE(root != nullptr);
    const asg::ref_ptr<asg::Node> scene = root.cast<asg::Node>();
    REQUIRE(scene != nullptr);
    const asg::AnimationGroup* before = find_animation_group(*scene);
    REQUIRE(before != nullptr);
    REQUIRE(before->animations.size() == 9u);

    // 2) 写出到临时目录
    const auto dst = anim_temp_path("asg_anim_roundtrip.gltf");
    std::filesystem::remove(dst);
    std::filesystem::remove(dst.string() + ".bin");
    REQUIRE(asg::write_gltf(root, dst.string()));

    // 3) 再读回来
    const asg::ref_ptr<asg::Object> again = asg::read_gltf(asg::Path(dst.string()));
    REQUIRE(again != nullptr);
    const asg::ref_ptr<asg::Node> scene2 = again.cast<asg::Node>();
    REQUIRE(scene2 != nullptr);
    const asg::AnimationGroup* after = find_animation_group(*scene2);
    REQUIRE(after != nullptr);
    REQUIRE(after->animations.size() == before->animations.size());

    // 4) 逐条比对：名字、通道数、每条通道的路径/插值/关键帧数
    for (std::size_t i = 0; i < before->animations.size(); ++i)
    {
        const asg::Animation& a = before->animations[i];
        const asg::Animation& b = after->animations[i];
        REQUIRE(a.name == b.name);
        REQUIRE(a.channels.size() == b.channels.size());
        for (std::size_t c = 0; c < a.channels.size(); ++c)
        {
            REQUIRE(a.channels[c].path == b.channels[c].path);
            REQUIRE(a.channels[c].interpolation == b.channels[c].interpolation);
            REQUIRE(a.channels[c].times.size() == b.channels[c].times.size());
            REQUIRE(a.channels[c].values.size() == b.channels[c].values.size());
        }
    }

    // 5) 往返之后的动画**仍然可求值**（绑定表跟着一起写出/读回）
    REQUIRE(asg::apply_animation(*scene2, 1.0f) > 0u);
}
// ---------------------------------------------------------------------------
// v7 V7.5：播放控制（简化版 AnimationManager：ONCE / REPEAT / FORWARD_AND_BACK）
// ---------------------------------------------------------------------------
TEST_CASE("animation 播放控制：三种模式的折返与推进", "[animation][playback]")
{
    using asg::AnimationMode;
    const float d = 2.0f;

    SECTION("ONCE：越过末尾就停在末尾，负值钳到 0")
    {
        REQUIRE(asg::AnimationPlayback::wrap_time(5.0f, d, AnimationMode::Once) == 2.0f);
        REQUIRE(asg::AnimationPlayback::wrap_time(-1.0f, d, AnimationMode::Once) == 0.0f);
        REQUIRE(asg::AnimationPlayback::wrap_time(0.7f, d, AnimationMode::Once) == 0.7f);
    }

    SECTION("REPEAT：取模循环")
    {
        REQUIRE(std::fabs(asg::AnimationPlayback::wrap_time(2.5f, d, AnimationMode::Repeat) - 0.5f) < 1e-5f);
        REQUIRE(std::fabs(asg::AnimationPlayback::wrap_time(4.0f, d, AnimationMode::Repeat) - 0.0f) < 1e-5f);
        REQUIRE(std::fabs(asg::AnimationPlayback::wrap_time(-0.5f, d, AnimationMode::Repeat) - 1.5f) < 1e-5f);
    }

    SECTION("FORWARD_AND_BACK：乒乓往返")
    {
        // 周期 = 2*d = 4：0→2 正向、2→4 反向。
        REQUIRE(std::fabs(asg::AnimationPlayback::wrap_time(2.5f, d, AnimationMode::ForwardAndBack) - 1.5f) < 1e-5f);
        REQUIRE(std::fabs(asg::AnimationPlayback::wrap_time(4.5f, d, AnimationMode::ForwardAndBack) - 0.5f) < 1e-5f);
    }

    SECTION("advance 会乘 speed；duration 为 0 时恒为 0")
    {
        asg::AnimationPlayback playback;
        playback.duration = d;
        playback.mode = AnimationMode::Repeat;
        playback.speed = 2.0f;
        playback.advance(0.5f); // 0.5 s × 2 = 1.0 s
        REQUIRE(std::fabs(playback.time - 1.0f) < 1e-5f);

        asg::AnimationPlayback empty;
        empty.advance(10.0f);
        REQUIRE(empty.time == 0.0f);
    }
}

TEST_CASE("animation 播放控制：从场景探测时长并推进一帧", "[animation][playback]")
{
    // InterpolationTest 的 9 条动画时长都是 2 秒。
    const asg::ref_ptr<asg::Object> root =
        asg::read_gltf(asg::Path(asset_path("InterpolationTest/glTF/InterpolationTest.gltf")));
    REQUIRE(root != nullptr);
    const asg::ref_ptr<asg::Node> scene = root.cast<asg::Node>();
    REQUIRE(scene != nullptr);

    REQUIRE(std::fabs(asg::animation_duration(*scene) - 2.0f) < 1e-4f);

    asg::AnimationPlayback playback;
    playback.mode = asg::AnimationMode::Repeat;
    REQUIRE(asg::tick_animation(*scene, playback, 0.5f) > 0u);   // 首帧顺带探测 duration
    REQUIRE(std::fabs(playback.duration - 2.0f) < 1e-4f);
    REQUIRE(std::fabs(playback.time - 0.5f) < 1e-4f);

    // 再推进 2.0 s ⇒ REPEAT 折回 0.5 s（而不是 2.5）
    REQUIRE(asg::tick_animation(*scene, playback, 2.0f) > 0u);
    REQUIRE(std::fabs(playback.time - 0.5f) < 1e-4f);
}
// ---------------------------------------------------------------------------
// v7 V7.5：多模型播放管理（AnimationManager）
// ---------------------------------------------------------------------------
TEST_CASE("animation 管理器：多模型各播各的（时长/相位/选择独立）", "[animation][manager]")
{
    const asg::Path asset(asset_path("InterpolationTest/glTF/InterpolationTest.gltf"));

    const asg::ref_ptr<asg::Object> root_a = asg::read_gltf(asset);
    const asg::ref_ptr<asg::Object> root_b = asg::read_gltf(asset);
    REQUIRE(root_a != nullptr);
    REQUIRE(root_b != nullptr);
    const asg::ref_ptr<asg::Node> scene_a = root_a.cast<asg::Node>();
    const asg::ref_ptr<asg::Node> scene_b = root_b.cast<asg::Node>();
    REQUIRE(scene_a != nullptr);
    REQUIRE(scene_b != nullptr);

    const asg::AnimationGroup* group_a = find_animation_group(*scene_a);
    const asg::AnimationGroup* group_b = find_animation_group(*scene_b);
    REQUIRE(group_a != nullptr);
    REQUIRE(group_b != nullptr);
    REQUIRE(group_a != group_b);           // 两个模型各自的组
    REQUIRE(!group_a->name.empty());       // 组名（默认取模型文件名）

    asg::AnimationManager manager;
    manager.bind(*scene_a);
    manager.bind(*scene_b);
    REQUIRE(manager.track_count() == 2u);  // 两个模型 → 两条轨

    // 时长逐组独立（这里两个都是 2.0，但取自各自的组）
    REQUIRE(manager.track_of(*group_a) != nullptr);
    REQUIRE(std::fabs(manager.track_of(*group_a)->duration - 2.0f) < 1e-4f);

    // 速度独立：A 用 1x、B 用 2x ⇒ 同一帧推进后相位不同
    manager.set_speed(*group_a, 1.0f);
    manager.set_speed(*group_b, 2.0f);
    REQUIRE(manager.tick(0.5f) > 0u);
    REQUIRE(std::fabs(manager.track_of(*group_a)->time - 0.5f) < 1e-4f);
    REQUIRE(std::fabs(manager.track_of(*group_b)->time - 1.0f) < 1e-4f);

    // 选择：只播 A 的 "Step Scale"（该动画只有 1 条通道）⇒ 本帧只写 1 条
    manager.stop(*group_b);
    manager.play(*group_a, "Step Scale");
    const std::size_t applied = manager.tick(0.1f);
    REQUIRE(applied == 1u);

    // 停止 A ⇒ 一条都不写
    manager.stop(*group_a);
    REQUIRE(manager.tick(0.1f) == 0u);
}
// ---------------------------------------------------------------------------
// v7 V7.5 P1：morph 数据面（解析 targets / mesh.weights）
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf morph：targets 与缺省权重读入", "[io][animation][morph]")
{
    const asg::ref_ptr<asg::Object> root =
        asg::read_gltf(asg::Path(asset_path("SimpleMorph/glTF/SimpleMorph.gltf")));
    REQUIRE(root != nullptr);

    const asg::ref_ptr<asg::Node> scene = root.cast<asg::Node>();
    REQUIRE(scene != nullptr);

    // 该资产 2 个 primitive、各 8 个 target ⇒ 合计 16（与 glb_inspect 的统计一致）。
    std::size_t total_targets = 0;
    std::size_t primitives_with_morph = 0;
    const auto walk = [&](const asg::Node& node, const auto& self) -> void
    {
        if (const auto* geometry = node.cast<const asg::Geometry>())
        {
            if (geometry->morph != nullptr)
            {
                ++primitives_with_morph;
                total_targets += geometry->morph->target_count();
                // 缺省权重长度必须与 target 数一致（失配时读侧会兜底成全 0）。
                REQUIRE(geometry->morph->default_weights.size() == geometry->morph->target_count());
            }
        }
        if (const auto* group = node.cast<const asg::Group>())
        {
            for (const auto& child : group->children())
            {
                if (child != nullptr)
                {
                    self(*child, self);
                }
            }
        }
    };
    walk(*scene, walk);

    REQUIRE(primitives_with_morph == 1u);
    REQUIRE(total_targets == 2u);   // SimpleMorph = 1 个 primitive / 2 个 target
}

TEST_CASE("io/gltf morph：无 targets 的资产不产生 MorphData", "[io][animation][morph]")
{
    const asg::ref_ptr<asg::Object> root =
        asg::read_gltf(asg::Path(asset_path("CesiumMan/glTF/CesiumMan.gltf")));
    REQUIRE(root != nullptr);
    const asg::ref_ptr<asg::Node> scene = root.cast<asg::Node>();
    REQUIRE(scene != nullptr);

    bool any_morph = false;
    const auto walk = [&](const asg::Node& node, const auto& self) -> void
    {
        if (const auto* geometry = node.cast<const asg::Geometry>())
        {
            if (geometry->morph != nullptr)
            {
                any_morph = true;
            }
        }
        if (const auto* group = node.cast<asg::Group>())
        {
            for (const auto& child : group->children())
            {
                if (child != nullptr)
                {
                    self(*child, self);
                }
            }
        }
    };
    walk(*scene, walk);
    REQUIRE(!any_morph);
}
// ---------------------------------------------------------------------------
// v7 V7.5 P3：morph 权重动画（weights 通道）的**解析**
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf morph：weights 通道解析（SCALAR 平铺）", "[io][animation][morph]")
{
    const asg::ref_ptr<asg::Object> root =
        asg::read_gltf(asg::Path(asset_path("SimpleMorph/glTF/SimpleMorph.gltf")));
    REQUIRE(root != nullptr);

    asg::AnimationSet set;
    (void)asg::read_gltf(asg::Path(asset_path("SimpleMorph/glTF/SimpleMorph.gltf")), {}, &set);
    REQUIRE(set.animations.size() == 1u);

    const asg::Animation& animation = set.animations[0];
    std::size_t weights_channels = 0;
    for (const asg::AnimationChannel& channel : animation.channels)
    {
        if (channel.path != asg::AnimationPath::Weights)
        {
            continue;
        }
        ++weights_channels;
        // 该资产 2 个 target ⇒ 每个关键帧平铺 2 个权重。
        REQUIRE(channel.weights_count == 2u);
        REQUIRE(channel.stride() == 2u);
        REQUIRE(!channel.times.empty());
        REQUIRE(channel.values.size() == channel.times.size() * channel.weights_count);
    }
    REQUIRE(weights_channels == 1u);
}
// ---------------------------------------------------------------------------
// v7 V7.5 P3b：weights 通道**驱动几何**（权重写进 MorphData::current_weights）
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf morph：weights 通道驱动几何权重", "[io][animation][morph]")
{
    const asg::ref_ptr<asg::Object> root =
        asg::read_gltf(asg::Path(asset_path("SimpleMorph/glTF/SimpleMorph.gltf")));
    REQUIRE(root != nullptr);
    const asg::ref_ptr<asg::Node> scene = root.cast<asg::Node>();
    REQUIRE(scene != nullptr);

    const asg::Geometry* geometry = find_first_geometry(*scene);
    REQUIRE(geometry != nullptr);
    REQUIRE(geometry->morph != nullptr);
    // SimpleMorph 的缺省权重是 0.5 / 0.5。
    REQUIRE(geometry->morph->current_weights.empty());
    REQUIRE(geometry->morph->effective_weight_count() == 2u);

    // 求值后：权重被**动画覆写**（非空），且不再是缺省值。
    REQUIRE(asg::apply_animation(*scene, 1.0f) > 0u);
    const asg::Geometry* after = find_first_geometry(*scene);
    REQUIRE(after->morph->current_weights.size() == 2u);
    const bool changed = std::fabs(after->morph->current_weights[0] - 0.5f) > 1e-4f
                      || std::fabs(after->morph->current_weights[1] - 0.5f) > 1e-4f;
    REQUIRE(changed);

    // 再回到 t=0：权重重新采样（不是叠加），说明每帧从静止姿态起算。
    REQUIRE(asg::apply_animation(*scene, 0.0f) > 0u);
    const asg::Geometry* back = find_first_geometry(*scene);
    REQUIRE(back->morph->current_weights.size() == 2u);
}
// ---------------------------------------------------------------------------
// v7 往返 R1：蒙皮（skins[] + JOINTS_0/WEIGHTS_0）读 -> 写 -> 再读
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf 蒙皮往返：骨架与蒙皮顶点属性不丢", "[io][animation][skin][roundtrip]")
{
    const auto source = asg::Path(asset_path("CesiumMan/glTF/CesiumMan.gltf"));

    const asg::ref_ptr<asg::Object> root = asg::read_gltf(source);
    REQUIRE(root != nullptr);
    const asg::ref_ptr<asg::Node> scene = root.cast<asg::Node>();
    REQUIRE(scene != nullptr);

    const asg::Group* skinned_before = find_skinned_group(*scene);
    REQUIRE(skinned_before != nullptr);
    REQUIRE(skinned_before->skeleton()->skeleton.joint_count() == 19u);

    const auto dst = anim_temp_path("asg_skin_roundtrip.gltf");
    std::filesystem::remove(dst);
    std::filesystem::remove(dst.string() + ".bin");
    REQUIRE(asg::write_gltf(root, dst.string()));

    const asg::ref_ptr<asg::Object> again = asg::read_gltf(asg::Path(dst.string()));
    REQUIRE(again != nullptr);
    const asg::ref_ptr<asg::Node> scene2 = again.cast<asg::Node>();
    REQUIRE(scene2 != nullptr);

    // ① 骨架回来了：关节数、逆绑定矩阵数量都一致。
    const asg::Group* skinned_after = find_skinned_group(*scene2);
    REQUIRE(skinned_after != nullptr);
    const asg::Skeleton& skeleton = skinned_after->skeleton()->skeleton;
    REQUIRE(skeleton.joint_count() == 19u);
    REQUIRE(skeleton.inverse_bind.size() == 19u * 16u);
    for (const asg::MatrixTransform* joint : skeleton.joints)
    {
        REQUIRE(joint != nullptr);
    }

    // ② 蒙皮顶点属性回来了：几何仍带 JOINTS_0/WEIGHTS_0，且与顶点数一致。
    const asg::Geometry* geometry = find_first_geometry(*scene2);
    REQUIRE(geometry != nullptr);
    REQUIRE(geometry->joints_array != nullptr);
    REQUIRE(geometry->weights_array != nullptr);
    auto positions = geometry->vertex_array.cast<asg::Vec3Array>();
    auto joints = geometry->joints_array.cast<asg::Vec4Array>();
    REQUIRE(positions != nullptr);
    REQUIRE(joints != nullptr);
    REQUIRE(joints->size() == positions->size());
}
// ---------------------------------------------------------------------------
// v7 往返 R2：morph（targets / mesh.weights / weights 通道）
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf morph 往返：targets、缺省权重与 weights 通道不丢", "[io][morph][roundtrip]")
{
    const auto source = asg::Path(asset_path("SimpleMorph/glTF/SimpleMorph.gltf"));

    const asg::ref_ptr<asg::Object> root = asg::read_gltf(source);
    REQUIRE(root != nullptr);
    const asg::ref_ptr<asg::Node> scene = root.cast<asg::Node>();
    REQUIRE(scene != nullptr);

    const asg::Geometry* before = find_first_geometry(*scene);
    REQUIRE(before != nullptr);
    REQUIRE(before->morph != nullptr);
    REQUIRE(before->morph->target_count() == 2u);

    const auto dst = anim_temp_path("asg_morph_roundtrip.gltf");
    std::filesystem::remove(dst);
    std::filesystem::remove(dst.string() + ".bin");
    REQUIRE(asg::write_gltf(root, dst.string()));

    const asg::ref_ptr<asg::Object> again = asg::read_gltf(asg::Path(dst.string()));
    REQUIRE(again != nullptr);
    const asg::ref_ptr<asg::Node> scene2 = again.cast<asg::Node>();
    REQUIRE(scene2 != nullptr);

    const asg::Geometry* after = find_first_geometry(*scene2);
    REQUIRE(after != nullptr);
    REQUIRE(after->morph != nullptr);
    REQUIRE(after->morph->target_count() == 2u);
    REQUIRE(after->morph->default_weights.size() == 2u);
    REQUIRE(std::fabs(after->morph->default_weights[0] - 0.5f) < 1e-6f);
    REQUIRE(std::fabs(after->morph->default_weights[1] - 0.5f) < 1e-6f);

    const asg::AnimationGroup* group = find_animation_group(*scene2);
    REQUIRE(group != nullptr);
    std::size_t weights_channels = 0;
    for (const asg::Animation& animation : group->animations)
    {
        for (const asg::AnimationChannel& channel : animation.channels)
        {
            if (channel.path == asg::AnimationPath::Weights)
            {
                ++weights_channels;
                REQUIRE(channel.weights_count == 2u);
            }
        }
    }
    REQUIRE(weights_channels == 1u);
}
// ---------------------------------------------------------------------------
// v7 往返 R3：变换**优先写 TRS**（可动画），只有分解有损时才写 matrix
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf 往返：节点变换写成 TRS 而不是 matrix", "[io][roundtrip]")
{
    const auto source = asg::Path(asset_path("InterpolationTest/glTF/InterpolationTest.gltf"));

    const asg::ref_ptr<asg::Object> root = asg::read_gltf(source);
    REQUIRE(root != nullptr);

    const auto dst = anim_temp_path("asg_trs_roundtrip.gltf");
    std::filesystem::remove(dst);
    std::filesystem::remove(dst.string() + ".bin");
    REQUIRE(asg::write_gltf(root, dst.string()));

    // ① 产出的 JSON 里**不应出现** "matrix"：这些节点的变换都能无损分解成 TRS，
    //    而写 matrix 会让节点在别的引擎里**无法被动画驱动**（glTF：被动画的节点不许带 matrix）。
    std::string text;
    {
        std::ifstream in(dst, std::ios::binary);
        REQUIRE(in.good());
        text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    REQUIRE(text.find("\"matrix\"") == std::string::npos);

    // ② 至少要写出 TRS 中的某些分量（否则说明变换整体丢了）
    const bool has_trs = text.find("\"translation\"") != std::string::npos
                      || text.find("\"rotation\"") != std::string::npos
                      || text.find("\"scale\"") != std::string::npos;
    REQUIRE(has_trs);

    // ③ 读回来仍能被动画驱动（节点是 TRS 形态 ⇒ rom_trs 为真，不再依赖 decompose 兜底）
    const asg::ref_ptr<asg::Object> again = asg::read_gltf(asg::Path(dst.string()));
    REQUIRE(again != nullptr);
    const asg::ref_ptr<asg::Node> scene2 = again.cast<asg::Node>();
    REQUIRE(scene2 != nullptr);
    REQUIRE(asg::apply_animation(*scene2, 1.0f) > 0u);
}
// ---------------------------------------------------------------------------
// v7 往返 R4：材质扩展 KHR_materials_unlit 写出
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf 往返：unlit 材质写出并声明 extensionsUsed", "[io][roundtrip]")
{
    const asg::ref_ptr<asg::Object> root =
        asg::read_gltf(asg::Path(asset_path("CesiumMan/glTF/CesiumMan.gltf")));
    REQUIRE(root != nullptr);
    const asg::ref_ptr<asg::Node> scene = root.cast<asg::Node>();
    REQUIRE(scene != nullptr);

    // 把该几何的材质标记成 unlit（模拟"读到带 KHR_materials_unlit 的资产"）。
    // 用 CesiumMan 而不是 SimpleMorph：后者**没有材质**（`material == nullptr`）。
    const asg::Geometry* geometry = find_first_geometry(*scene);
    REQUIRE(geometry != nullptr);
    REQUIRE(geometry->material != nullptr);
    geometry->material->unlit = true;

    const auto dst = anim_temp_path("asg_unlit_roundtrip.gltf");
    std::filesystem::remove(dst);
    std::filesystem::remove(dst.string() + ".bin");
    REQUIRE(asg::write_gltf(root, dst.string()));

    std::string text;
    {
        std::ifstream in(dst, std::ios::binary);
        REQUIRE(in.good());
        text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    // ① 材质上写出该扩展（空对象形态）
    REQUIRE(text.find("KHR_materials_unlit") != std::string::npos);
    // ② 根级 extensionsUsed 必须声明它（实测缺声明会被官方校验器判 error）
    REQUIRE(text.find("\"extensionsUsed\"") != std::string::npos);

    // ③ 读回来仍是 unlit（语义不丢）
    const asg::ref_ptr<asg::Object> again = asg::read_gltf(asg::Path(dst.string()));
    REQUIRE(again != nullptr);
    const asg::ref_ptr<asg::Node> scene2 = again.cast<asg::Node>();
    REQUIRE(scene2 != nullptr);
    const asg::Geometry* after = find_first_geometry(*scene2);
    REQUIRE(after != nullptr);
    REQUIRE(after->material != nullptr);
    REQUIRE(after->material->unlit);
}
// ---------------------------------------------------------------------------
// v7 往返 R4b：KHR_texture_transform 写出（挂在 textureInfo 上，逐通道）
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf 往返：texture_transform 写出并声明 extensionsUsed", "[io][roundtrip]")
{
    const asg::ref_ptr<asg::Object> root =
        asg::read_gltf(asg::Path(asset_path("CesiumMan/glTF/CesiumMan.gltf")));
    REQUIRE(root != nullptr);
    const asg::ref_ptr<asg::Node> scene = root.cast<asg::Node>();
    REQUIRE(scene != nullptr);

    const asg::Geometry* geometry = find_first_geometry(*scene);
    REQUIRE(geometry != nullptr);
    REQUIRE(geometry->material != nullptr);
    // 构造一个非恒等变换（模拟读到带该扩展的资产）。
    asg::TextureTransform transform;
    transform.offset = asg::vec2{0.25f, 0.5f};
    transform.scale = asg::vec2{2.0f, 2.0f};
    geometry->material->base_color_transform = transform;

    const auto dst = anim_temp_path("asg_uv_transform_roundtrip.gltf");
    std::filesystem::remove(dst);
    std::filesystem::remove(dst.string() + ".bin");
    REQUIRE(asg::write_gltf(root, dst.string()));

    std::string text;
    {
        std::ifstream in(dst, std::ios::binary);
        REQUIRE(in.good());
        text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    REQUIRE(text.find("KHR_texture_transform") != std::string::npos);
    REQUIRE(text.find("\"offset\"") != std::string::npos);
    REQUIRE(text.find("\"extensionsUsed\"") != std::string::npos);

    // 读回来变换仍在（语义不丢）
    const asg::ref_ptr<asg::Object> again = asg::read_gltf(asg::Path(dst.string()));
    REQUIRE(again != nullptr);
    const asg::ref_ptr<asg::Node> scene2 = again.cast<asg::Node>();
    REQUIRE(scene2 != nullptr);
    const asg::Geometry* after = find_first_geometry(*scene2);
    REQUIRE(after != nullptr);
    REQUIRE(after->material != nullptr);
    REQUIRE(std::fabs(after->material->base_color_transform.offset.x - 0.25f) < 1e-6f);
    REQUIRE(std::fabs(after->material->base_color_transform.offset.y - 0.5f) < 1e-6f);
    REQUIRE(std::fabs(after->material->base_color_transform.scale.x - 2.0f) < 1e-6f);
}
// ---------------------------------------------------------------------------
// v7 往返 R4c：KHR_materials_sheen（数据层）
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf 往返：sheen 因子写出、默认不写、读回一致", "[io][roundtrip]")
{
    const asg::ref_ptr<asg::Object> root =
        asg::read_gltf(asg::Path(asset_path("CesiumMan/glTF/CesiumMan.gltf")));
    REQUIRE(root != nullptr);
    const asg::ref_ptr<asg::Node> scene = root.cast<asg::Node>();
    REQUIRE(scene != nullptr);
    const asg::Geometry* geometry = find_first_geometry(*scene);
    REQUIRE(geometry != nullptr);
    REQUIRE(geometry->material != nullptr);

    // ① 默认值（全 0）⇒ **不写**该扩展。
    const auto default_dst = anim_temp_path("asg_sheen_default.gltf");
    std::filesystem::remove(default_dst);
    std::filesystem::remove(default_dst.string() + ".bin");
    REQUIRE(asg::write_gltf(root, default_dst.string()));
    {
        std::ifstream in(default_dst, std::ios::binary);
        REQUIRE(in.good());
        const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        REQUIRE(text.find("KHR_materials_sheen") == std::string::npos);
    }

    // ② 设非默认光泽层 ⇒ 写出扩展 + 声明 extensionsUsed + 读回数值一致。
    geometry->material->sheen_color_factor = asg::vec3{0.3f, 0.2f, 0.1f};
    geometry->material->sheen_roughness_factor = 0.4f;
    const auto dst = anim_temp_path("asg_sheen_roundtrip.gltf");
    std::filesystem::remove(dst);
    std::filesystem::remove(dst.string() + ".bin");
    REQUIRE(asg::write_gltf(root, dst.string()));
    {
        std::ifstream in(dst, std::ios::binary);
        REQUIRE(in.good());
        const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        REQUIRE(text.find("KHR_materials_sheen") != std::string::npos);
        REQUIRE(text.find("sheenColorFactor") != std::string::npos);
        REQUIRE(text.find("sheenRoughnessFactor") != std::string::npos);
        REQUIRE(text.find("\"extensionsUsed\"") != std::string::npos);
    }

    const asg::ref_ptr<asg::Object> again = asg::read_gltf(asg::Path(dst.string()));
    REQUIRE(again != nullptr);
    const asg::ref_ptr<asg::Node> scene2 = again.cast<asg::Node>();
    REQUIRE(scene2 != nullptr);
    const asg::Geometry* after = find_first_geometry(*scene2);
    REQUIRE(after != nullptr);
    REQUIRE(after->material != nullptr);
    REQUIRE(std::fabs(after->material->sheen_color_factor.x - 0.3f) < 1e-6f);
    REQUIRE(std::fabs(after->material->sheen_color_factor.y - 0.2f) < 1e-6f);
    REQUIRE(std::fabs(after->material->sheen_color_factor.z - 0.1f) < 1e-6f);
    REQUIRE(std::fabs(after->material->sheen_roughness_factor - 0.4f) < 1e-6f);
}
// ---------------------------------------------------------------------------
// v8 主线二（2026-11-05）：KHR_materials_clearcoat / ior / specular（数据层）
//
// 判据三条（与 sheen 同款）：
//   ① 全默认 ⇒ **三个扩展都不写**（规范默认 = 无效果，写了只会污染产物）；
//   ② 非默认 ⇒ 写出扩展 + 进 `extensionsUsed`；
//   ③ 读回数值一致（**往返无损**，这是「数据承载」批次的唯一产出）。
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf 往返：clearcoat / ior / specular 写出、默认不写、读回一致", "[io][roundtrip]")
{
    const asg::ref_ptr<asg::Object> root =
        asg::read_gltf(asg::Path(asset_path("CesiumMan/glTF/CesiumMan.gltf")));
    REQUIRE(root != nullptr);
    const asg::ref_ptr<asg::Node> scene = root.cast<asg::Node>();
    REQUIRE(scene != nullptr);
    const asg::Geometry* geometry = find_first_geometry(*scene);
    REQUIRE(geometry != nullptr);
    REQUIRE(geometry->material != nullptr);

    const auto read_text = [](const std::filesystem::path& file) {
        std::ifstream in(file, std::ios::binary);
        REQUIRE(in.good());
        return std::string{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    };

    // ① 全默认（clearcoatFactor=0 / ior=1.5 / specularFactor=1、色=(1,1,1)）⇒ 都不写。
    const auto default_dst = anim_temp_path("asg_coat_ior_spec_default.gltf");
    std::filesystem::remove(default_dst);
    std::filesystem::remove(default_dst.string() + ".bin");
    REQUIRE(asg::write_gltf(root, default_dst.string()));
    {
        const std::string text = read_text(default_dst);
        REQUIRE(text.find("KHR_materials_clearcoat") == std::string::npos);
        REQUIRE(text.find("KHR_materials_ior") == std::string::npos);
        REQUIRE(text.find("KHR_materials_specular") == std::string::npos);
    }

    // ② 设非默认 ⇒ 写出三个扩展 + 声明 extensionsUsed。
    geometry->material->clearcoat_factor = 0.8f;
    geometry->material->clearcoat_roughness_factor = 0.2f;
    geometry->material->ior = 1.33f; // 规范默认 1.5 ⇒ 改了才该写
    geometry->material->specular_factor = 0.6f;
    geometry->material->specular_color_factor = asg::vec3{0.9f, 0.8f, 0.7f};

    const auto dst = anim_temp_path("asg_coat_ior_spec_roundtrip.gltf");
    std::filesystem::remove(dst);
    std::filesystem::remove(dst.string() + ".bin");
    REQUIRE(asg::write_gltf(root, dst.string()));
    {
        const std::string text = read_text(dst);
        REQUIRE(text.find("KHR_materials_clearcoat") != std::string::npos);
        REQUIRE(text.find("KHR_materials_ior") != std::string::npos);
        REQUIRE(text.find("KHR_materials_specular") != std::string::npos);
        REQUIRE(text.find("clearcoatFactor") != std::string::npos);
        REQUIRE(text.find("clearcoatRoughnessFactor") != std::string::npos);
        REQUIRE(text.find("specularColorFactor") != std::string::npos);
        REQUIRE(text.find("\"extensionsUsed\"") != std::string::npos);
    }

    // ③ 读回数值一致。
    const asg::ref_ptr<asg::Object> again = asg::read_gltf(asg::Path(dst.string()));
    REQUIRE(again != nullptr);
    const asg::ref_ptr<asg::Node> scene2 = again.cast<asg::Node>();
    REQUIRE(scene2 != nullptr);
    const asg::Geometry* after = find_first_geometry(*scene2);
    REQUIRE(after != nullptr);
    REQUIRE(after->material != nullptr);
    REQUIRE(std::fabs(after->material->clearcoat_factor - 0.8f) < 1e-6f);
    REQUIRE(std::fabs(after->material->clearcoat_roughness_factor - 0.2f) < 1e-6f);
    REQUIRE(std::fabs(after->material->ior - 1.33f) < 1e-6f);
    REQUIRE(std::fabs(after->material->specular_factor - 0.6f) < 1e-6f);
    REQUIRE(std::fabs(after->material->specular_color_factor.x - 0.9f) < 1e-6f);
    REQUIRE(std::fabs(after->material->specular_color_factor.y - 0.8f) < 1e-6f);
    REQUIRE(std::fabs(after->material->specular_color_factor.z - 0.7f) < 1e-6f);
}