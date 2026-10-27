// glTF 往返 **R4**：材质扩展的**逐字段对等**（读 → 写 → 读）。
//
// 覆盖 `gltf_roundtrip.md` §3 的 R4：
//   · `KHR_texture_transform`：7 个通道各写一份**互不相同**的变换 ⇒ 回读必须逐字段相等；
//   · `KHR_materials_sheen`：sheen 颜色/粗糙度因子；
//   · `KHR_materials_emissive_strength`：自发光强度。
//
// 为什么用"互不相同"的值：若代码把 7 个通道串成了同一个字段（复制粘贴错误的典型形态），
// 用同一组值就**测不出来**；互不相同才能在回读时发现串位。

#include <asg/core/array.h>
#include <asg/core/array2d.h>
#include <asg/io/gltf.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/state/material.h>
#include <asg/state/sampler.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{

// 2×2 的 RGBA8 图：只为了"有贴图"（`apply_texture_transform` 只在有贴图时才写扩展）。
asg::ref_ptr<asg::Image> make_image()
{
    auto storage = asg::UBVec4Array2D::create(2u, 2u);
    for (auto& pixel : *storage)
    {
        pixel = asg::ubvec4{255u, 128u, 64u, 255u};
    }
    return asg::Image::create(storage);
}

bool same_transform(const asg::TextureTransform& a, const asg::TextureTransform& b)
{
    constexpr float eps = 1e-6f;
    return std::abs(a.offset.x - b.offset.x) < eps && std::abs(a.offset.y - b.offset.y) < eps &&
           std::abs(a.rotation - b.rotation) < eps && std::abs(a.scale.x - b.scale.x) < eps &&
           std::abs(a.scale.y - b.scale.y) < eps && a.tex_coord == b.tex_coord;
}

// 在场景树里找第一个带材质的 Geometry。
const asg::Material* find_material(const asg::Node& node)
{
    if (const auto* geometry = node.cast<const asg::Geometry>();
        geometry != nullptr && geometry->material != nullptr)
    {
        return geometry->material.get();
    }
    if (const auto* group = node.cast<const asg::Group>(); group != nullptr)
    {
        for (const auto& child : group->children())
        {
            if (child != nullptr)
            {
                if (const auto* found = find_material(*child); found != nullptr)
                {
                    return found;
                }
            }
        }
    }
    return nullptr;
}

std::string read_text(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

} // namespace

TEST_CASE("io/往返 R4：材质扩展逐字段对等", "[io][roundtrip][material]")
{
    auto geometry = asg::Geometry::create();
    geometry->vertex_array = asg::Vec3Array::create(
        {asg::vec3{0.0f, 0.0f, 0.0f}, asg::vec3{1.0f, 0.0f, 0.0f}, asg::vec3{0.0f, 1.0f, 0.0f}});
    geometry->tex_coord_array = asg::Vec2Array::create(
        {asg::vec2{0.0f, 0.0f}, asg::vec2{1.0f, 0.0f}, asg::vec2{0.0f, 1.0f}});
    geometry->indices = asg::UShortArray::create({0u, 1u, 2u});

    auto material = asg::Material::create();
    const auto image = make_image();
    material->base_color_image = image;
    material->metallic_roughness_image = image;
    material->emissive_image = image;
    material->occlusion_image = image;
    material->normal_image = image;
    material->sheen_color_image = image;
    material->sheen_roughness_image = image;

    // 7 个通道**互不相同**（含 tex_coord 差异：0/1）⇒ 能发现串位。
    material->base_color_transform = asg::TextureTransform{
        .offset = asg::vec2{0.1f, 0.2f}, .rotation = 0.3f, .scale = asg::vec2{0.4f, 0.5f}, .tex_coord = 0u};
    material->metallic_roughness_transform = asg::TextureTransform{
        .offset = asg::vec2{0.2f, 0.1f}, .rotation = 0.6f, .scale = asg::vec2{0.7f, 0.8f}, .tex_coord = 1u};
    material->emissive_transform = asg::TextureTransform{
        .offset = asg::vec2{0.3f, 0.3f}, .rotation = 0.9f, .scale = asg::vec2{1.1f, 1.2f}, .tex_coord = 0u};
    material->occlusion_transform = asg::TextureTransform{
        .offset = asg::vec2{0.4f, 0.5f}, .rotation = 1.2f, .scale = asg::vec2{1.3f, 1.4f}, .tex_coord = 0u};
    material->normal_transform = asg::TextureTransform{
        .offset = asg::vec2{0.5f, 0.4f}, .rotation = 1.5f, .scale = asg::vec2{1.5f, 1.6f}, .tex_coord = 0u};
    material->sheen_color_transform = asg::TextureTransform{
        .offset = asg::vec2{0.6f, 0.7f}, .rotation = 1.8f, .scale = asg::vec2{1.7f, 1.8f}, .tex_coord = 0u};
    material->sheen_roughness_transform = asg::TextureTransform{
        .offset = asg::vec2{0.7f, 0.6f}, .rotation = 2.1f, .scale = asg::vec2{1.9f, 2.0f}, .tex_coord = 1u};

    // 另外两个扩展：sheen 因子 + 自发光强度。
    material->sheen_color_factor = asg::vec3{0.11f, 0.22f, 0.33f};
    material->sheen_roughness_factor = 0.44f;
    material->emissive_strength = 2.5f;

    material->sampler = asg::Sampler::create();
    geometry->material = material;

    const auto out = std::filesystem::temp_directory_path() / "asg_rt_material.gltf";
    std::filesystem::remove(out);
    std::filesystem::remove(out.string() + ".bin");
    REQUIRE(asg::write_gltf(asg::ref_ptr<asg::Object>(geometry), out.string()));

    // ① 文件里**确实出现**扩展名（否则"内存里有值、文件里没写"会被误判成通过）。
    const std::string text = read_text(out);
    REQUIRE(text.find("KHR_texture_transform") != std::string::npos);
    REQUIRE(text.find("KHR_materials_sheen") != std::string::npos);
    REQUIRE(text.find("KHR_materials_emissive_strength") != std::string::npos);

    // ② 回读后逐字段相等。
    const asg::ref_ptr<asg::Object> reloaded = asg::read_gltf(asg::Path(out.string()));
    std::filesystem::remove(out);
    std::filesystem::remove(out.string() + ".bin");
    REQUIRE(reloaded != nullptr);
    const asg::ref_ptr<asg::Node> scene = reloaded.cast<asg::Node>();
    REQUIRE(scene != nullptr);

    const asg::Material* restored = find_material(*scene);
    REQUIRE(restored != nullptr);

    INFO("base_color_transform");
    REQUIRE(same_transform(restored->base_color_transform, material->base_color_transform));
    INFO("metallic_roughness_transform");
    REQUIRE(same_transform(restored->metallic_roughness_transform, material->metallic_roughness_transform));
    INFO("emissive_transform");
    REQUIRE(same_transform(restored->emissive_transform, material->emissive_transform));
    INFO("occlusion_transform");
    REQUIRE(same_transform(restored->occlusion_transform, material->occlusion_transform));
    INFO("normal_transform");
    REQUIRE(same_transform(restored->normal_transform, material->normal_transform));
    INFO("sheen_color_transform");
    REQUIRE(same_transform(restored->sheen_color_transform, material->sheen_color_transform));
    INFO("sheen_roughness_transform");
    REQUIRE(same_transform(restored->sheen_roughness_transform, material->sheen_roughness_transform));

    INFO("sheen factors");
    REQUIRE(restored->sheen_color_factor.x == Catch::Approx(0.11f).epsilon(1e-5));
    REQUIRE(restored->sheen_color_factor.y == Catch::Approx(0.22f).epsilon(1e-5));
    REQUIRE(restored->sheen_color_factor.z == Catch::Approx(0.33f).epsilon(1e-5));
    REQUIRE(restored->sheen_roughness_factor == Catch::Approx(0.44f).epsilon(1e-5));

    INFO("emissive strength");
    REQUIRE(restored->emissive_strength == Catch::Approx(2.5f).epsilon(1e-5));
}
