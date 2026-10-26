// 资产冒烟（v7 覆盖缺口 #4，2026-10-23）
//
// 为什么需要：其他 io 用例都是**逐个点名**某份资产 + 某个特性。新增资产、或读器新增/改动了
// 某条分支（如 morph 的 `targets`、蒙皮的 `skins`）时，没人保证"**目录里每一个**资产都还读得进来"。
// 这条用例把 `tests/assets` 下的全部 `.gltf` / `.glb` 扫一遍：
//
//   · 每一个都必须**读成功**（返回非空）；
//   · 已知**会被规范拒读**的资产要**显式登记**（附原因），否则算失败；
//   · 汇总里顺带报出"有几何 / 有动画 / 有骨架 / 有 morph"的资产数，
//     让"某类资产一份都没有"也能被发现（而不是静默零覆盖）。
//
// 口径：这是**存在性/健壮性**冒烟，不校验数值正确性（那是各专项用例的事）。

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include <asg/animation/animation_group.h>
#include <asg/io/gltf.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/nodes/morph.h>
#include <asg/nodes/node.h>

#ifndef ASG_TEST_ASSET_DIR
#error "ASG_TEST_ASSET_DIR 未定义：见 tests/CMakeLists.txt"
#endif

namespace
{

// 已知**会被拒读**的资产（规范允许：`extensionsRequired` 含不支持的扩展 ⇒ 必须拒绝）。
// 每一条都要写清原因，避免变成"悄悄放行"的白名单。
struct KnownRejected
{
    const char* name;
    const char* reason;
};

// 用 `std::vector`（而非定长数组）：允许为空表 —— 当前 tests/assets 下没有这类资产。
const std::vector<KnownRejected> k_known_rejected = {
    // 保留机制给将来（例如引入 ToyCar 会因 `KHR_materials_clearcoat` 进
    // `extensionsRequired` 而**按规范拒读**，届时在此登记并写清原因）。
};

std::vector<std::filesystem::path> list_models(const std::filesystem::path& root)
{
    std::vector<std::filesystem::path> out;
    if (!std::filesystem::exists(root))
    {
        return out;
    }
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root))
    {
        if (!entry.is_regular_file())
        {
            continue;
        }
        const std::string ext = entry.path().extension().string();
        if (ext == ".gltf" || ext == ".glb")
        {
            out.push_back(entry.path());
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

struct SceneStats
{
    std::size_t geometries = 0;
    std::size_t skinned_geometries = 0;
    std::size_t morph_geometries = 0;
    std::size_t animations = 0;
};

void accumulate(const asg::Node& node, SceneStats& stats)
{
    if (const auto* geometry = node.cast<const asg::Geometry>())
    {
        ++stats.geometries;
        if (geometry->joints_array != nullptr && geometry->weights_array != nullptr)
        {
            ++stats.skinned_geometries;
        }
        if (geometry->morph != nullptr)
        {
            ++stats.morph_geometries;
        }
    }
    if (const auto* group = node.cast<const asg::AnimationGroup>())
    {
        stats.animations += group->animations.size();
    }
    if (const auto* children = node.cast<const asg::Group>())
    {
        for (const auto& child : children->children())
        {
            if (child != nullptr)
            {
                accumulate(*child, stats);
            }
        }
    }
}

bool is_known_rejected(const std::string& filename)
{
    for (const KnownRejected& entry : k_known_rejected)
    {
        if (filename.find(entry.name) != std::string::npos)
        {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("io/资产冒烟：tests/assets 下每个 glTF 都必须能读入", "[io][smoke]")
{
    const std::filesystem::path root{ASG_TEST_ASSET_DIR};
    REQUIRE(std::filesystem::exists(root));

    const std::vector<std::filesystem::path> models = list_models(root);
    REQUIRE(!models.empty());

    SceneStats total;
    std::size_t ok = 0;
    std::size_t known_rejected = 0;
    std::vector<std::string> failures;

    for (const std::filesystem::path& model : models)
    {
        const std::string filename = model.filename().string();
        const asg::ref_ptr<asg::Object> object = asg::read_gltf(asg::Path(model.string()));

        if (object == nullptr)
        {
            if (is_known_rejected(filename))
            {
                ++known_rejected;
                continue;
            }
            // 不用 REQUIRE：一次跑完整个目录，把**所有**失败一起报出来（逐个修更快）。
            failures.push_back(filename);
            continue;
        }

        const asg::ref_ptr<asg::Node> scene = object.cast<asg::Node>();
        if (scene == nullptr)
        {
            failures.push_back(filename + "（读入的不是 Node）");
            continue;
        }
        ++ok;
        accumulate(*scene, total);
    }

    INFO("资产总数=" << models.size() << " 成功=" << ok << " 已知拒读=" << known_rejected
                     << " 失败=" << failures.size());
    INFO("几何=" << total.geometries << " 蒙皮=" << total.skinned_geometries
                 << " morph=" << total.morph_geometries << " 动画=" << total.animations);

    for (const std::string& name : failures)
    {
        INFO("读入失败: " << name);
    }
    REQUIRE(failures.empty());

    // 覆盖面断言：真值表里的四类资产各至少一份 —— 否则"冒烟"看着绿、其实某类资产一份都没测到。
    REQUIRE(total.geometries > 0u);
    REQUIRE(total.skinned_geometries > 0u);  // CesiumMan
    REQUIRE(total.morph_geometries > 0u);    // SimpleMorph
    REQUIRE(total.animations > 0u);          // InterpolationTest
}

// ---------------------------------------------------------------------------
// 往返冒烟（v7 R5）：tests/assets 下**每个**资产 读 → 写 → 再读，结构计数不变
//
// 为什么这条比"逐条 warn 归零"更实用：warning 是**症状**，而这里断言的是**结果** ——
// 几何数 / 材质数 / 动画数 / 骨架数 / morph target 数，任何一处被静默丢弃都会红。
// ---------------------------------------------------------------------------
namespace
{
struct SceneFingerprint
{
    std::size_t geometries = 0;
    std::size_t materials = 0;
    std::size_t animations = 0;
    std::size_t skeletons = 0;
    std::size_t morph_targets = 0;
    std::size_t morph_weights = 0;

    bool operator==(const SceneFingerprint& rhs) const noexcept
    {
        return geometries == rhs.geometries && materials == rhs.materials
               && animations == rhs.animations && skeletons == rhs.skeletons
               && morph_targets == rhs.morph_targets && morph_weights == rhs.morph_weights;
    }
};

void fingerprint(const asg::Node& node, SceneFingerprint& out)
{
    if (const auto* geometry = node.cast<const asg::Geometry>())
    {
        ++out.geometries;
        if (geometry->material != nullptr)
        {
            ++out.materials;
        }
        if (geometry->morph != nullptr)
        {
            out.morph_targets += geometry->morph->target_count();
            out.morph_weights += geometry->morph->default_weights.size();
        }
    }
    if (const auto* group = node.cast<const asg::Group>())
    {
        if (group->has_skeleton())
        {
            ++out.skeletons;
        }
    }
    if (const auto* animation_group = node.cast<const asg::AnimationGroup>())
    {
        out.animations += animation_group->animations.size();
    }
    if (const auto* children = node.cast<const asg::Group>())
    {
        for (const auto& child : children->children())
        {
            if (child != nullptr)
            {
                fingerprint(*child, out);
            }
        }
    }
}
} // namespace

TEST_CASE("io/往返冒烟：每个资产读-写-读后结构计数不变", "[io][smoke][roundtrip]")
{
    const std::filesystem::path root{ASG_TEST_ASSET_DIR};
    const std::vector<std::filesystem::path> models = list_models(root);
    REQUIRE(!models.empty());

    std::size_t checked = 0;
    for (const std::filesystem::path& model : models)
    {
        const asg::ref_ptr<asg::Object> first = asg::read_gltf(asg::Path(model.string()));
        if (first == nullptr)
        {
            continue; // 已知拒读的资产由上面那条用例负责
        }
        const asg::ref_ptr<asg::Node> scene_a = first.cast<asg::Node>();
        REQUIRE(scene_a != nullptr);

        SceneFingerprint before;
        fingerprint(*scene_a, before);

        const std::filesystem::path out =
            std::filesystem::temp_directory_path() / ("asg_rt_" + model.stem().string() + ".gltf");
        std::filesystem::remove(out);
        std::filesystem::remove(out.string() + ".bin");
        INFO("资产: " << model.filename().string());
        REQUIRE(asg::write_gltf(first, out.string()));

        const asg::ref_ptr<asg::Object> second = asg::read_gltf(asg::Path(out.string()));
        REQUIRE(second != nullptr);
        const asg::ref_ptr<asg::Node> scene_b = second.cast<asg::Node>();
        REQUIRE(scene_b != nullptr);

        SceneFingerprint after;
        fingerprint(*scene_b, after);

        INFO("几何 " << before.geometries << "→" << after.geometries
                     << " 材质 " << before.materials << "→" << after.materials
                     << " 动画 " << before.animations << "→" << after.animations
                     << " 骨架 " << before.skeletons << "→" << after.skeletons
                     << " targets " << before.morph_targets << "→" << after.morph_targets);
        REQUIRE(before == after);
        ++checked;
    }
    REQUIRE(checked >= 3u);
}