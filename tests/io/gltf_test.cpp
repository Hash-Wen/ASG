// ---------------------------------------------------------------------------
// 测 include/pls/io/gltf.h（首期 = `{Compat, External}`：`.gltf` + `.bin`）。
//
// 覆盖：
//   1. 结构：`asset.version = "2.0"` / `scene`+`scenes` / `nodes`（`matrix` 列主序 16 数）
//      / `meshes`（POSITION/NORMAL?/TEXCOORD_0 + `indices` + `material`）/ `materials`
//      （`pbrMetallicRoughness` 因子 + `emissiveFactor` + `doubleSided`）；
//   2. **`extras`**：元数据经 D94 通道落到 `materials[0].extras`（含保留键 `_pls_kinds`）；
//   3. **几何**：POSITION accessor 的 `min`/`max` = 单位立方体边界；`bufferView` 4 字节对齐；
//      `.bin` 的 `byteLength` 与实际文件大小一致；
//   4. **确定性**：同一场景两次导出**逐字节一致**（`.gltf` 与 `.bin` 都比）；
//   5. `pretty_json` 开关：产出可解析且有缩进；
//   6. **未实现的组合**（`{Compat,Binary}` / `{Native,External}`）⇒ `false` + warn（不产半成品）。
//
// 产物去向（`PLS_TEST_OUTPUT_DIR`）：默认写系统临时目录、用例结束即删（单测本色：零残留）；
// 设该 env 为某目录 ⇒ 改写到那里且**不删**，供 **CTest 的 `gltf_external_validate`**（官方
// Khronos glTF-Validator 门禁，见 tests/CMakeLists.txt + cmake/validate_gltf.cmake）消费。
// 测试自身**不调用**校验器：那是"独立第三方实现"的集成验证，与零依赖纯逻辑单测是两类东西
//（tests/README.md §1）。
// ---------------------------------------------------------------------------

#include <pls/io/gltf.h>

#include <pls/core/metadata.h> // 场景里给资产挂元数据 ⇒ 需容器完整类型
#include <pls/nodes/geometry.h>
#include <pls/nodes/geometry_builder.h>
#include <pls/nodes/group.h>
#include <pls/nodes/matrix_transform.h>
#include <pls/state/material.h>

#include <rapidjson/document.h>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstdlib> // std::getenv（PLS_TEST_OUTPUT_DIR）
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace
{

// 产物保留开关（CTest 的 `gltf_external_validate` 依赖它）
bool keep_output()
{
    const char* dir = std::getenv("PLS_TEST_OUTPUT_DIR");
    return dir != nullptr && *dir != '\0';
}

std::filesystem::path temp_path(const char* name)
{
    if (!keep_output())
    {
        return std::filesystem::temp_directory_path() / name;
    }
    const std::filesystem::path dir = std::getenv("PLS_TEST_OUTPUT_DIR");
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir / name;
}

// 收尾清理：保留模式下**不删**（外部校验器还要读它）
void cleanup(const std::filesystem::path& path)
{
    if (!keep_output())
    {
        std::filesystem::remove(path);
    }
}

std::string read_text(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::vector<std::uint8_t> read_bytes(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in.good());
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// 场景：`MatrixTransform`（平移 4.0）→ `Group` → `Geometry`(create_box) + `Material`(带元数据)
pls::ref_ptr<pls::MatrixTransform> make_scene()
{
    auto transform = pls::MatrixTransform::create();
    // 列主序：平移量落在第 13/14/15 个 float（`mat4` 为连续 16 float）。
    reinterpret_cast<float*>(&transform->matrix)[12] = 4.0f;

    auto group = pls::Group::create();
    auto geometry = pls::create_box(); // 单位立方体 [-0.5,0.5]^3 + UV + 36 索引

    auto material = pls::Material::create();
    auto* base_color = reinterpret_cast<float*>(&material->base_color_factor);
    base_color[0] = 0.25f;
    base_color[1] = 0.5f;
    material->metallic_factor = 0.75f;
    material->roughness_factor = 0.125f;
    material->double_sided = true;
    // 元数据（D94 通道 ⇒ `materials[0].extras`）
    REQUIRE(material->get_or_create_metadata()->add_entry("author", "pls-test"));
    REQUIRE(material->get_or_create_metadata()->add_entry("revision", 3));
    geometry->material = material;
    REQUIRE(geometry->get_or_create_metadata()->add_entry("source", "create_box"));

    group->add_child(geometry);
    transform->add_child(group);
    return transform;
}

rapidjson::Document parse_file(const std::filesystem::path& path)
{
    const std::string text = read_text(path);
    rapidjson::Document doc;
    doc.Parse(text.c_str(), text.size());
    INFO("gltf 文本：" << text);
    REQUIRE_FALSE(doc.HasParseError());
    return doc;
}

} // namespace

TEST_CASE("io/gltf.h {Compat,External}：结构 / extras / 几何 / 确定性", "[io][gltf]")
{
    const auto gltf_path = temp_path("pls_gltf_test.gltf");
    const auto bin_path = temp_path("pls_gltf_test.bin");
    std::filesystem::remove(gltf_path);
    std::filesystem::remove(bin_path);

    const auto scene = make_scene();
    REQUIRE(pls::write_gltf(scene, gltf_path.string()));

    // --- 1. 结构 -------------------------------------------------------------
    const rapidjson::Document doc = parse_file(gltf_path);
    REQUIRE(doc.IsObject());
    REQUIRE(std::string(doc["asset"]["version"].GetString()) == "2.0");
    REQUIRE(doc["scene"].GetInt() == 0);
    REQUIRE(doc["scenes"][0]["nodes"][0].GetInt() == 0); // 根节点索引 0（先序）

    // nodes：MatrixTransform → Group → Geometry（三个）
    REQUIRE(doc["nodes"].Size() == 3u);
    // 根节点：列主序 16 个数，平移在 [12]
    const auto& root_matrix = doc["nodes"][0]["matrix"];
    REQUIRE(root_matrix.IsArray());
    REQUIRE(root_matrix.Size() == 16u);
    REQUIRE(root_matrix[12].GetDouble() == 4.0);
    // Group 节点：children = [2]（Geometry 节点）
    REQUIRE(doc["nodes"][1]["children"][0].GetInt() == 2);
    // Geometry 节点：mesh = 0
    REQUIRE(doc["nodes"][2]["mesh"].GetInt() == 0);

    // meshes / primitives
    const auto& primitive = doc["meshes"][0]["primitives"][0];
    REQUIRE(primitive["attributes"]["POSITION"].IsInt());
    REQUIRE(primitive["attributes"].HasMember("TEXCOORD_0")); // create_box 带 UV
    REQUIRE(primitive["indices"].IsInt());
    REQUIRE(primitive["material"].GetInt() == 0);

    // POSITION accessor：类型/分量/数量 + min/max = 单位立方体
    const auto& position = doc["accessors"][primitive["attributes"]["POSITION"].GetInt()];
    REQUIRE(std::string(position["type"].GetString()) == "VEC3");
    REQUIRE(position["componentType"].GetInt() == 5126); // FLOAT
    REQUIRE(position["count"].GetInt() == 24);           // create_box 24 顶点
    REQUIRE(position["min"][0].GetDouble() == -0.5);
    REQUIRE(position["max"][0].GetDouble() == 0.5);
    REQUIRE(position["max"][2].GetDouble() == 0.5);

    // 材质因子
    const auto& pbr = doc["materials"][0]["pbrMetallicRoughness"];
    REQUIRE(pbr["baseColorFactor"][0].GetDouble() == 0.25);
    REQUIRE(pbr["baseColorFactor"][1].GetDouble() == 0.5);
    REQUIRE(pbr["metallicFactor"].GetDouble() == 0.75);
    REQUIRE(pbr["roughnessFactor"].GetDouble() == 0.125);
    REQUIRE(doc["materials"][0]["doubleSided"].GetBool());

    // --- 2. extras（D94 通道：值 + 保留键 `_pls_kinds`）------------------------
    const auto& material_extras = doc["materials"][0]["extras"];
    REQUIRE(std::string(material_extras["author"].GetString()) == "pls-test");
    REQUIRE(material_extras["revision"].GetInt() == 3);
    REQUIRE(std::string(material_extras["_pls_kinds"]["author"].GetString()) == "STRING");
    REQUIRE(std::string(doc["meshes"][0]["extras"]["source"].GetString()) == "create_box");

    // --- 3. buffer / .bin ----------------------------------------------------
    REQUIRE(std::string(doc["buffers"][0]["uri"].GetString()) == "pls_gltf_test.bin");
    const std::uint64_t byte_length = doc["buffers"][0]["byteLength"].GetUint64();
    REQUIRE(byte_length == std::filesystem::file_size(bin_path));
    REQUIRE(byte_length % 4 == 0); // 整体 4 字节对齐（同 GLB 的 BIN chunk 要求）
    // 每个 bufferView 的 byteOffset 都 4 字节对齐
    for (rapidjson::SizeType i = 0; i < doc["bufferViews"].Size(); ++i)
    {
        REQUIRE(doc["bufferViews"][i]["byteOffset"].GetUint64() % 4 == 0);
    }

    // --- 4. 确定性：**同一路径**再导一次 ⇒ 两份字节一致 -----------------------
    // ⚠️ 必须同路径：`.gltf` 里含 `buffers[0].uri`（相对文件名）⇒ 换文件名后文本本就该不同
    //（那是**正确**行为，不是不确定性）。
    const std::vector<std::uint8_t> gltf_bytes = read_bytes(gltf_path);
    const std::vector<std::uint8_t> bin_bytes = read_bytes(bin_path);
    REQUIRE(pls::write_gltf(scene, gltf_path.string())); // 覆盖写
    REQUIRE(read_bytes(gltf_path) == gltf_bytes);
    REQUIRE(read_bytes(bin_path) == bin_bytes);

    cleanup(gltf_path);
    cleanup(bin_path);
}

TEST_CASE("io/gltf.h pretty_json / 未实现组合 / 非节点根", "[io][gltf]")
{
    const auto scene = make_scene();

    // pretty_json：产出可解析且有缩进
    const auto pretty_path = temp_path("pls_gltf_pretty.gltf");
    pls::GltfWriteOptions pretty;
    pretty.pretty_json = true;
    REQUIRE(pls::write_gltf(scene, pretty_path.string(), pretty));
    const std::string pretty_text = read_text(pretty_path);
    REQUIRE(pretty_text.find('\n') != std::string::npos);
    REQUIRE(parse_file(pretty_path).IsObject());

    // 未实现的组合：显式 false + warn（不产半成品）
    pls::GltfWriteOptions binary_mode;
    binary_mode.container = pls::GltfContainer::Binary;
    REQUIRE_FALSE(pls::write_gltf(scene, temp_path("pls_gltf_unused.glb").string(), binary_mode));

    pls::GltfWriteOptions native_mode;
    native_mode.profile = pls::GltfProfile::Native;
    REQUIRE_FALSE(pls::write_gltf(scene, temp_path("pls_gltf_unused21.gltf").string(), native_mode));

    // 根不是场景节点 ⇒ false + warn
    auto not_a_node = pls::Material::create();
    REQUIRE_FALSE(pls::write_gltf(not_a_node, temp_path("pls_gltf_unused2.gltf").string()));

    cleanup(pretty_path);
    cleanup(temp_path("pls_gltf_pretty.bin"));
}
