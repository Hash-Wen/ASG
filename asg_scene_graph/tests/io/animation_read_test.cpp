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

#include <asg/animation/animation.h>
#include <asg/animation/skinning.h>
#include <asg/io/gltf.h>
#include <asg/core/array.h>
#include <asg/nodes/geometry.h>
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