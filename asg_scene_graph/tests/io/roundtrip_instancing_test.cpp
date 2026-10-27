// glTF 往返 **R4（实例化）**：`InstancingNode` ⇄ `EXT_mesh_gpu_instancing` 的无损往返。
//
// 为什么单独一条：写侧有一条**降级路径** —— 无单几何子 / accessor 建失败时会 warn 并"按普通组写出"。
// 那条路径能让用例看起来"没丢节点"，但**实例语义（一次提交画 N 个）已经没了**。
// 没有判据就分不清"写成功"和"悄悄降级"，所以这里同时断言：
//   ① 文件里**确实出现** `EXT_mesh_gpu_instancing`（不是降级后的普通 children）；
//   ② 回读后**仍是** `InstancingNode`（而不是被展开成 N 个 `MatrixTransform`）；
//   ③ 逐实例 T/R/S **逐元素相等**。

#include <asg/core/array.h>
#include <asg/io/gltf.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/nodes/instancing_node.h>
#include <asg/state/material.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{

std::string read_text(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

// 在树里找第一个 `InstancingNode`（回读后它应当仍在原位置）。
const asg::InstancingNode* find_instancing(const asg::Node& node)
{
    if (const auto* instancing = node.cast<const asg::InstancingNode>(); instancing != nullptr)
    {
        return instancing;
    }
    if (const auto* group = node.cast<const asg::Group>(); group != nullptr)
    {
        for (const auto& child : group->children())
        {
            if (child != nullptr)
            {
                if (const auto* found = find_instancing(*child); found != nullptr)
                {
                    return found;
                }
            }
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("io/往返 R4：实例化（EXT_mesh_gpu_instancing）无损", "[io][roundtrip][instancing]")
{
    auto geometry = asg::Geometry::create();
    geometry->vertex_array = asg::Vec3Array::create(
        {asg::vec3{0.0f, 0.0f, 0.0f}, asg::vec3{1.0f, 0.0f, 0.0f}, asg::vec3{0.0f, 1.0f, 0.0f}});
    geometry->indices = asg::UShortArray::create({0u, 1u, 2u});
    auto material = asg::Material::create();
    material->base_color_factor = asg::vec4{0.5f, 0.6f, 0.7f, 1.0f};
    geometry->material = material;

    auto instancing = asg::InstancingNode::create();
    instancing->add_child(geometry);

    // 逐实例 T/R/S **互不相同**（同一组值测不出索引错位）。
    instancing->translations = asg::Vec3Array::create({asg::vec3{0.0f, 0.0f, 0.0f},
                                                       asg::vec3{1.0f, 0.0f, 0.0f},
                                                       asg::vec3{0.0f, 2.0f, 0.0f}});
    instancing->rotations = asg::Vec4Array::create({asg::vec4{0.0f, 0.0f, 0.0f, 1.0f},
                                                    asg::vec4{0.0f, 0.3826834f, 0.0f, 0.9238795f},
                                                    asg::vec4{0.0f, 0.0f, 0.7071068f, 0.7071068f}});
    instancing->scales = asg::Vec3Array::create(
        {asg::vec3{1.0f, 1.0f, 1.0f}, asg::vec3{2.0f, 2.0f, 2.0f}, asg::vec3{0.5f, 1.5f, 1.0f}});

    REQUIRE(instancing->instance_count() == 3u);

    const auto out = std::filesystem::temp_directory_path() / "asg_rt_instancing.gltf";
    std::filesystem::remove(out);
    std::filesystem::remove(out.string() + ".bin");
    REQUIRE(asg::write_gltf(asg::ref_ptr<asg::Object>(instancing), out.string()));

    // ① 文件里必须真的出现扩展（否则是走了"降级成普通 children"的分支）。
    const std::string text = read_text(out);
    INFO("产物 JSON 片段：" << text.substr(0, std::min<std::size_t>(text.size(), 400)));
    REQUIRE(text.find("EXT_mesh_gpu_instancing") != std::string::npos);

    // ② 回读后仍是 InstancingNode。
    const asg::ref_ptr<asg::Object> reloaded = asg::read_gltf(asg::Path(out.string()));
    std::filesystem::remove(out);
    std::filesystem::remove(out.string() + ".bin");
    REQUIRE(reloaded != nullptr);
    const asg::ref_ptr<asg::Node> scene = reloaded.cast<asg::Node>();
    REQUIRE(scene != nullptr);
    const asg::InstancingNode* restored = find_instancing(*scene);
    INFO("回读后的节点类型：" << (restored != nullptr ? "InstancingNode" : "非 InstancingNode"));
    REQUIRE(restored != nullptr);

    // ③ 逐实例 T/R/S 相等 + 实例数相等。
    REQUIRE(restored->instance_count() == 3u);
    for (std::uint32_t i = 0; i < 3u; ++i)
    {
        INFO("instance " << i);
        REQUIRE(restored->translations != nullptr);
        REQUIRE(restored->rotations != nullptr);
        REQUIRE(restored->scales != nullptr);
        const asg::vec3 t0 = (*instancing->translations)[i];
        const asg::vec3 t1 = (*restored->translations)[i];
        REQUIRE(t1.x == Catch::Approx(t0.x).epsilon(1e-6));
        REQUIRE(t1.y == Catch::Approx(t0.y).epsilon(1e-6));
        REQUIRE(t1.z == Catch::Approx(t0.z).epsilon(1e-6));

        const asg::vec4 r0 = (*instancing->rotations)[i];
        const asg::vec4 r1 = (*restored->rotations)[i];
        REQUIRE(r1[0] == Catch::Approx(r0[0]).epsilon(1e-6));
        REQUIRE(r1[1] == Catch::Approx(r0[1]).epsilon(1e-6));
        REQUIRE(r1[2] == Catch::Approx(r0[2]).epsilon(1e-6));
        REQUIRE(r1[3] == Catch::Approx(r0[3]).epsilon(1e-6));

        const asg::vec3 s0 = (*instancing->scales)[i];
        const asg::vec3 s1 = (*restored->scales)[i];
        REQUIRE(s1.x == Catch::Approx(s0.x).epsilon(1e-6));
        REQUIRE(s1.y == Catch::Approx(s0.y).epsilon(1e-6));
        REQUIRE(s1.z == Catch::Approx(s0.z).epsilon(1e-6));
    }
}
