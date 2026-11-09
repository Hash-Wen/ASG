// ---------------------------------------------------------------------------
// 测 include/asg/io/gltf.h（首期 = `{Compat, External}`：`.gltf` + `.bin`）。
//
// 覆盖：
//   1. 结构：`asset.version = "2.0"` / `scene`+`scenes` / `nodes`（`matrix` 列主序 16 数）
//      / `meshes`（POSITION/NORMAL?/TEXCOORD_0 + `indices` + `material`）/ `materials`
//      （`pbrMetallicRoughness` 因子 + `emissiveFactor` + `doubleSided`）；
//   2. **`extras`**：元数据经 D94 通道落到 `materials[0].extras`（含保留键 `_asg_kinds`）；
//   3. **几何**：POSITION accessor 的 `min`/`max` = 单位立方体边界；`bufferView` 4 字节对齐；
//      `.bin` 的 `byteLength` 与实际文件大小一致；
//   4. **确定性**：同一场景两次导出**逐字节一致**（`.gltf` 与 `.bin` 都比）；
//   5. `pretty_json` 开关：产出可解析且有缩进；
//   6. **未实现的组合**（`{Compat,Embedded}` ⇒ 本条；`{Native,Binary}` / `{Native,Packaged}`
//      ⇒ 第 8 条）**显式 `false` + warn**（不产半成品）。
//   7. **`{Compat,Binary}`（`.glb`）**：12 B 头（magic / 容器版本 2 / 总长 == 文件大小）+
//      JSON chunk（**空格**补齐、`buffers[0]` **无 `uri`**）+ BIN chunk（0 补齐；载荷与
//      `External` 侧的 `.bin` **逐字节一致**）；确定性；`GlbVersion::V3` 显式拒绝。
//   8. **`{Native,External}`（2.1 写侧首步）**：`asset.version == "2.1"`；稳定身份落
//      `extras._asg_uuid`（**22 字符 base64url**，只挂在**设了 uuid 的**实体上；无元数据也
//      会为该键建 `extras`）；`Compat` 档**不写**身份；`{Native,Binary}`（需 GLB v3）与
//      `{Native,Packaged}`（需 `files`/External Assets）显式拒绝；确定性（uuid 固定 ⇒ 可对拍）。
//
// 产物去向（`ASG_TEST_OUTPUT_DIR`）：默认写系统临时目录、用例结束即删（单测本色：零残留）；
// 设该 env 为某目录 ⇒ 改写到那里且**不删**，供 **CTest 的 `gltf_external_validate`**（官方
// Khronos glTF-Validator 门禁，见 tests/CMakeLists.txt + cmake/validate_gltf.cmake）消费。
// 测试自身**不调用**校验器：那是"独立第三方实现"的集成验证，与零依赖纯逻辑单测是两类东西
//（tests/README.md §1）。
// ---------------------------------------------------------------------------

#include <asg/io/gltf.h>

#include <asg/app/camera.h>    // 相机节点（`cameras[]` 用例）
#include <asg/core/array.h>    // 读侧顶点数组断言（`Vec3Array` / `Vec2Array` / `UShortArray`）
#include <asg/core/asset.h>    // 稳定身份 `uuid`（`{Native,External}` 用例）
#include <asg/core/metadata.h> // 场景里给资产挂元数据 ⇒ 需容器完整类型
#include <asg/nodes/geometry.h>
#include <asg/nodes/geometry_builder.h>
#include <asg/nodes/shape.h> // create_* 返回 Shape 派生（ref_ptr 析构需完整类型）
#include <asg/nodes/group.h>
#include <asg/nodes/mesh.h>
#include <asg/maths/transform.h> // `inverse(mat4)`：相机世界矩阵的判据
#include <asg/core/array2d.h> // 纹理测试：UBVec4Array2D（2×2 RGBA8 贴图）
#include <asg/nodes/instancing_node.h>
#include <asg/nodes/matrix_transform.h>
#include <asg/state/light.h> // 灯：`KHR_lights_punctual` 的落点类型
#include <asg/state/material.h>

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <catch2/catch_test_macros.hpp>

#include <cmath> // std::abs / std::sqrt（灯方向往返的容差比较）
#include <cstdint>
#include <cstdlib> // std::getenv（ASG_TEST_OUTPUT_DIR）
#include <cstring>  // std::memcmp（往返：矩阵逐位比较）
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace
{

// 产物保留开关（CTest 的 `gltf_external_validate` 依赖它）
bool keep_output()
{
    const char* dir = std::getenv("ASG_TEST_OUTPUT_DIR");
    return dir != nullptr && *dir != '\0';
}

std::filesystem::path temp_path(const char* name)
{
    if (!keep_output())
    {
        return std::filesystem::temp_directory_path() / name;
    }
    const std::filesystem::path dir = std::getenv("ASG_TEST_OUTPUT_DIR");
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

// GLB 容器是**小端** u32（头 12 B 与 chunk 头 8 B 都是）
std::uint32_t read_u32(const std::vector<std::uint8_t>& bytes, std::size_t offset)
{
    REQUIRE(offset + 4u <= bytes.size());
    return static_cast<std::uint32_t>(bytes[offset])
           | (static_cast<std::uint32_t>(bytes[offset + 1]) << 8)
           | (static_cast<std::uint32_t>(bytes[offset + 2]) << 16)
           | (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

// 场景：`MatrixTransform`（平移 4.0）→ `Group` → `Geometry`(create_box) + `Material`(带元数据)
asg::ref_ptr<asg::MatrixTransform> make_scene()
{
    auto transform = asg::MatrixTransform::create();
    // 列主序：平移量落在第 13/14/15 个 float（`mat4` 为连续 16 float）。
    reinterpret_cast<float*>(&transform->matrix)[12] = 4.0f;

    auto group = asg::Group::create();
    auto geometry = asg::create_box(); // 单位立方体 [-0.5,0.5]^3 + UV + 36 索引

    auto material = asg::Material::create();
    auto* base_color = reinterpret_cast<float*>(&material->base_color_factor);
    base_color[0] = 0.25f;
    base_color[1] = 0.5f;
    material->metallic_factor = 0.75f;
    material->roughness_factor = 0.125f;
    material->double_sided = true;
    // 元数据（D94 通道 ⇒ `materials[0].extras`）
    REQUIRE(material->get_or_create_metadata()->add_entry("author", "asg-test"));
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
    const auto gltf_path = temp_path("asg_gltf_test.gltf");
    const auto bin_path = temp_path("asg_gltf_test.bin");
    std::filesystem::remove(gltf_path);
    std::filesystem::remove(bin_path);

    const auto scene = make_scene();
    REQUIRE(asg::write_gltf(scene, gltf_path.string()));

    // --- 1. 结构 -------------------------------------------------------------
    const rapidjson::Document doc = parse_file(gltf_path);
    REQUIRE(doc.IsObject());
    REQUIRE(std::string(doc["asset"]["version"].GetString()) == "2.0");
    REQUIRE(doc["scene"].GetInt() == 0);
    REQUIRE(doc["scenes"][0]["nodes"][0].GetInt() == 0); // 根节点索引 0（先序）

    // nodes：MatrixTransform → Group → Geometry（三个）
    REQUIRE(doc["nodes"].Size() == 3u);
    // 根节点（v7 往返 R3 起）：矩阵能无损分解 ⇒ 写 **TRS**（可动画），不再写 `matrix`
    //（glTF：被动画通道引用的节点**不许**带 matrix；写出侧统一按 TRS 走）。
    REQUIRE(doc["nodes"][0].HasMember("translation"));
    REQUIRE_FALSE(doc["nodes"][0].HasMember("matrix"));
    const auto& root_translation = doc["nodes"][0]["translation"];
    REQUIRE(root_translation.IsArray());
    REQUIRE(root_translation.Size() == 3u);
    REQUIRE(root_translation[0].GetDouble() == 4.0);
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

    // --- 2. extras（D94 通道：值 + 保留键 `_asg_kinds`）------------------------
    const auto& material_extras = doc["materials"][0]["extras"];
    REQUIRE(std::string(material_extras["author"].GetString()) == "asg-test");
    REQUIRE(material_extras["revision"].GetInt() == 3);
    REQUIRE(std::string(material_extras["_asg_kinds"]["author"].GetString()) == "STRING");
    REQUIRE(std::string(doc["meshes"][0]["extras"]["source"].GetString()) == "create_box");

    // --- 3. buffer / .bin ----------------------------------------------------
    REQUIRE(std::string(doc["buffers"][0]["uri"].GetString()) == "asg_gltf_test.bin");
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
    REQUIRE(asg::write_gltf(scene, gltf_path.string())); // 覆盖写
    REQUIRE(read_bytes(gltf_path) == gltf_bytes);
    REQUIRE(read_bytes(bin_path) == bin_bytes);

    cleanup(gltf_path);
    cleanup(bin_path);
}

TEST_CASE("io/gltf.h pretty_json / 未实现组合 / 非节点根", "[io][gltf]")
{
    const auto scene = make_scene();

    // pretty_json：产出可解析且有缩进
    const auto pretty_path = temp_path("asg_gltf_pretty.gltf");
    asg::GltfWriteOptions pretty;
    pretty.pretty_json = true;
    REQUIRE(asg::write_gltf(scene, pretty_path.string(), pretty));
    const std::string pretty_text = read_text(pretty_path);
    REQUIRE(pretty_text.find('\n') != std::string::npos);
    REQUIRE(parse_file(pretty_path).IsObject());

    // 仍未实现的组合：显式 false + warn（不产半成品）
    // ⚠️ `{Compat, Binary}`（`.glb`）· `{Compat, Embedded}`（Data URI）· `{Native, External}`
    //    **均已实现** ⇒ 各自的容器布局 / 载荷断言见对应用例（同一事实不两处钉，避免又演变成
    //    "功能落地但旧断言还留着"）。本块只留仍未实现者。
    asg::GltfWriteOptions packaged;
    packaged.container = asg::GltfContainer::Packaged; // 2.1 Packaging（`files`）：TF13 未决
    REQUIRE_FALSE(asg::write_gltf(scene, temp_path("asg_gltf_unused.gltf").string(), packaged));

    // `{Native, Binary}` 已于 2026-09-28（C19）落地（GLB **v2** 容器 + 2.1 JSON：容器版本与 JSON
    // 版本无关）⇒ 相关断言移到专用用例（"同一事实不两处钉"）。此处只剩 `Packaged`。

    // 根不是场景节点 ⇒ false + warn
    auto not_a_node = asg::Material::create();
    REQUIRE_FALSE(asg::write_gltf(not_a_node, temp_path("asg_gltf_unused2.gltf").string()));

    cleanup(pretty_path);
    cleanup(temp_path("asg_gltf_pretty.bin"));
}

TEST_CASE("io/gltf.h {Compat,Binary}：GLB v2 容器布局 / 载荷一致 / 确定性", "[io][gltf]")
{
    const auto glb_path = temp_path("asg_gltf_test.glb");
    const auto ref_path = temp_path("asg_gltf_glbref.gltf");
    const auto ref_bin_path = temp_path("asg_gltf_glbref.bin");
    std::filesystem::remove(glb_path);
    std::filesystem::remove(ref_path);
    std::filesystem::remove(ref_bin_path);

    const auto scene = make_scene();

    // 同一场景同时导出 External（作载荷对照）与 Binary（GLB）
    REQUIRE(asg::write_gltf(scene, ref_path.string()));
    asg::GltfWriteOptions binary;
    binary.container = asg::GltfContainer::Binary;
    REQUIRE(asg::write_gltf(scene, glb_path.string(), binary));

    const std::vector<std::uint8_t> glb = read_bytes(glb_path);

    // --- 1. 头（12 B）：magic 'glTF' / **容器**版本 2 / 总长 == 实际文件大小 ---------
    REQUIRE(glb.size() > 20u);
    REQUIRE(glb[0] == 'g');
    REQUIRE(glb[1] == 'l');
    REQUIRE(glb[2] == 'T');
    REQUIRE(glb[3] == 'F');
    REQUIRE(read_u32(glb, 4) == 2u);         // GLB 容器版本（与 `asset.version` 无关）
    REQUIRE(read_u32(glb, 8) == glb.size()); // 头部总长 == 文件大小

    // --- 2. chunk 0 = JSON：类型 / 4 字节对齐 / `buffers[0]` **无 `uri`** -----------
    const std::uint32_t json_length = read_u32(glb, 12);
    REQUIRE(read_u32(glb, 16) == 0x4E4F534Au); // 'JSON'
    REQUIRE(json_length % 4u == 0u);
    const std::string json_text(reinterpret_cast<const char*>(glb.data()) + 20, json_length);
    rapidjson::Document doc;
    doc.Parse(json_text.c_str(), json_text.size());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(std::string(doc["asset"]["version"].GetString()) == "2.0");
    // 规范：`buffers[0]` 无 `uri` ⇒ GLB MUST 含 BIN chunk（载荷即该 chunk）
    REQUIRE_FALSE(doc["buffers"][0].HasMember("uri"));
    // 补齐必须用**空格**（用 0 补会让尾部出现 NUL ⇒ 本断言会先报警）
    REQUIRE(json_text.find('\0') == std::string::npos);

    // --- 3. chunk 1 = BIN：载荷与 External 侧的 `.bin` **逐字节一致** ---------------
    const std::size_t bin_offset = 20u + json_length;
    const std::uint32_t bin_length = read_u32(glb, bin_offset);
    REQUIRE(read_u32(glb, bin_offset + 4) == 0x004E4942u); // 'BIN\0'
    REQUIRE(bin_length % 4u == 0u);
    REQUIRE(bin_offset + 8u + bin_length == glb.size()); // 两 chunk 恰好覆盖到文件尾
    const std::vector<std::uint8_t> payload(glb.begin() + static_cast<std::ptrdiff_t>(bin_offset + 8u),
                                            glb.end());
    REQUIRE(payload == read_bytes(ref_bin_path)); // 一份载荷两处通用
    REQUIRE(doc["buffers"][0]["byteLength"].GetUint64() == payload.size());

    // --- 4. 确定性（同路径两次逐字节一致）+ V3 显式拒绝 ---------------------------
    REQUIRE(asg::write_gltf(scene, glb_path.string(), binary));
    REQUIRE(read_bytes(glb_path) == glb);

    asg::GltfWriteOptions v3 = binary;
    v3.glb_version = asg::GlbVersion::V3;
    REQUIRE_FALSE(asg::write_gltf(scene, glb_path.string(), v3)); // v3 属 2.1 形态 ⇒ 拒绝

    cleanup(glb_path);
    cleanup(ref_path);
    cleanup(ref_bin_path);
}

TEST_CASE("io/gltf.h {Native,External}：asset.version=2.1 + 身份落 extras / 2.0 不写", "[io][gltf]")
{
    const auto native_path = temp_path("asg_gltf_native.gltf");
    const auto compat_path = temp_path("asg_gltf_native_compat.gltf");
    std::filesystem::remove(native_path);
    std::filesystem::remove(compat_path);

    // 场景：MatrixTransform → Group → Geometry(create_box) + Material（**材质设固定 uuid**）。
    // ⚠️ 导出**绝不自动生成** uuid（自动生成 ⇒ 每次产物不同 ⇒ 逐字节对拍失效）⇒ 测试显式给值。
    auto transform = asg::MatrixTransform::create();
    auto group = asg::Group::create();
    auto geometry = asg::create_box();
    auto material = asg::Material::create();
    asg::block128 id{};
    for (int i = 0; i < 16; ++i)
    {
        id.value[i] = static_cast<std::uint8_t>(i + 1);
    }
    material->set_uuid(id);
    geometry->material = material;
    group->add_child(geometry);
    transform->add_child(group);

    // --- 1. Native（2.1）：版本 + 身份 ------------------------------------------
    asg::GltfWriteOptions native;
    native.profile = asg::GltfProfile::Native;
    REQUIRE(asg::write_gltf(transform, native_path.string(), native));

    const rapidjson::Document doc = parse_file(native_path);
    REQUIRE(std::string(doc["asset"]["version"].GetString()) == "2.1");
    // 身份只挂在**设了的**实体上：`materials[0].extras._asg_uuid`（保留键 = 22 字符 base64url）
    const auto& extras = doc["materials"][0]["extras"];
    REQUIRE(extras.IsObject());
    REQUIRE(std::string(extras["_asg_uuid"].GetString()) == material->uuid_text());
    REQUIRE(material->uuid_text().size() == 22u);
    // 未设 uuid 且无元数据的实体 ⇒ **连 `extras` 键都不出现**
    REQUIRE_FALSE(doc["meshes"][0].HasMember("extras"));
    REQUIRE_FALSE(doc["nodes"][0].HasMember("extras"));

    // --- 1.5 `shapes[]` + 几何叶子的 `node.boundingVolume`（2.1 写侧第二块）----------
    // ⚠️ 2.1 的 `boundingVolume` **不含几何** —— 它是 `shape` 索引 + TRS（**节点本地空间**），
    //    几何在顶层 `shapes[]`（`shape.box.schema.json`：轴对齐、**居中原点**、`size` = 整边长 > 0）。
    // `create_box` = [-0.5,0.5]³ ⇒ 尺寸 [1,1,1]、盒心 = 原点 ⇒ 只需 `shape`（无 `translation`）。
    REQUIRE(doc["shapes"].Size() == 1u);
    REQUIRE(std::string(doc["shapes"][0]["type"].GetString()) == "box");
    const auto& box_size = doc["shapes"][0]["box"]["size"];
    REQUIRE(box_size.Size() == 3u);
    REQUIRE(box_size[0].GetDouble() == 1.0);
    REQUIRE(box_size[1].GetDouble() == 1.0);
    REQUIRE(box_size[2].GetDouble() == 1.0);
    // 节点 2 = Geometry（0 = MatrixTransform → 1 = Group → 2 = Geometry）
    const auto& volume = doc["nodes"][2]["boundingVolume"];
    REQUIRE(volume.IsObject());
    REQUIRE(volume["shape"].GetInt() == 0);
    REQUIRE_FALSE(volume.HasMember("translation")); // 单位立方体居中 ⇒ 省略（恒等 TRS）
    REQUIRE_FALSE(volume.HasMember("rotation"));
    REQUIRE_FALSE(volume.HasMember("scale"));
    // **组节点也出**（子树盒 = 子节点盒的并集 ⇒ "父包住后代"由构造保证）
    REQUIRE(doc["nodes"][1]["boundingVolume"]["shape"].GetInt() == 0);
    REQUIRE_FALSE(doc["nodes"][1]["boundingVolume"].HasMember("translation"));
    // 根 `MatrixTransform`（含 4.0 平移）：盒在**它自己的局部空间**里 ⇒ 盒心仍是原点
    //（这也正是"局部空间"口径的判据：平移**不**体现在该节点自己的盒心，而体现在**父**盒）
    REQUIRE(doc["nodes"][0]["boundingVolume"]["shape"].GetInt() == 0);
    REQUIRE_FALSE(doc["nodes"][0]["boundingVolume"].HasMember("translation"));
    REQUIRE(doc["shapes"].Size() == 1u); // 三个节点同尺寸 ⇒ **共享同一个 shape**（去重）

    // --- 2. Compat（2.0）：同一场景**不写**身份（D95 §7.1：2.0 不需要）------------
    REQUIRE(asg::write_gltf(transform, compat_path.string())); // 默认 Compat
    const rapidjson::Document compat_doc = parse_file(compat_path);
    REQUIRE(std::string(compat_doc["asset"]["version"].GetString()) == "2.0");
    REQUIRE_FALSE(compat_doc["materials"][0].HasMember("extras"));
    // 2.1 专属字段在 2.0 里**一个都不出**（`shapes` / `boundingVolume` 都是 2.1 新增）
    REQUIRE_FALSE(compat_doc.HasMember("shapes"));
    REQUIRE_FALSE(compat_doc["nodes"][2].HasMember("boundingVolume"));

    // --- 3. Native 的其余容器组合：`Packaged` 仍显式 false + warn（不产半成品）----
    //（`{Native, Binary}` 已于 C19 落地 ⇒ 断言在专用用例里，见 {Native,Binary} 用例 ✓）
    asg::GltfWriteOptions native_packaged = native;
    native_packaged.container = asg::GltfContainer::Packaged; // 需 `files` + External Assets（TF13）
    REQUIRE_FALSE(asg::write_gltf(transform, temp_path("asg_gltf_unused_pkg.gltf").string(), native_packaged));

    // --- 4. 确定性（同路径两次逐字节一致；uuid 固定 ⇒ 可对拍）--------------------
    const std::vector<std::uint8_t> bytes = read_bytes(native_path);
    REQUIRE(asg::write_gltf(transform, native_path.string(), native));
    REQUIRE(read_bytes(native_path) == bytes);

    cleanup(native_path);
    cleanup(temp_path("asg_gltf_native.bin"));
    cleanup(compat_path);
    cleanup(temp_path("asg_gltf_native_compat.bin"));
}

TEST_CASE("io/gltf.h {Native,External}：Shape 叶子落精确 boundingVolume（sphere/capsule/cylinder/plane）", "[io][gltf][shape]")
{
    // L1（roadmap_v8 B.1）：`create_*` 产出 `Shape` 派生 ⇒ 写 2.1 时 boundingVolume 落**对应** shape，
    // 而非一律 AABB→box。关键判据：`plane` 无体积（AABB 某轴尺寸 0，box 会拒绝），却能用 plane shape 表达。
    const auto path = temp_path("asg_gltf_shapes.gltf");
    std::filesystem::remove(path);

    auto scene = asg::Group::create();
    scene->add_child(asg::create_sphere(1.0f));          // radius=1
    scene->add_child(asg::create_capsule(0.5f, 1.0f));   // height=1, radiusBottom/Top=0.5
    scene->add_child(asg::create_cylinder(0.5f, 2.0f));  // height=2, radiusBottom/Top=0.5
    scene->add_child(asg::create_plane(2.0f, 3.0f));     // sizeX=2, sizeZ=3（法线 +Y，无体积）

    asg::GltfWriteOptions options;
    options.profile = asg::GltfProfile::Native;
    REQUIRE(asg::write_gltf(scene, path.string(), options));

    const rapidjson::Document doc = parse_file(path);
    // 4 个 Shape 叶子各一个 shape + 根 Group 的 AABB→box 一个 = 5。
    REQUIRE(doc["shapes"].Size() == 5u);

    // --- 1. 四种 shape 资源（字段名对齐 glTF 2.1 shape schema）----------------
    REQUIRE(std::string(doc["shapes"][0]["type"].GetString()) == "sphere");
    REQUIRE(doc["shapes"][0]["sphere"]["radius"].GetDouble() == 1.0);

    REQUIRE(std::string(doc["shapes"][1]["type"].GetString()) == "capsule");
    REQUIRE(doc["shapes"][1]["capsule"]["height"].GetDouble() == 1.0);
    REQUIRE(doc["shapes"][1]["capsule"]["radiusBottom"].GetDouble() == 0.5);
    REQUIRE(doc["shapes"][1]["capsule"]["radiusTop"].GetDouble() == 0.5);

    REQUIRE(std::string(doc["shapes"][2]["type"].GetString()) == "cylinder");
    REQUIRE(doc["shapes"][2]["cylinder"]["height"].GetDouble() == 2.0);
    REQUIRE(doc["shapes"][2]["cylinder"]["radiusBottom"].GetDouble() == 0.5);
    REQUIRE(doc["shapes"][2]["cylinder"]["radiusTop"].GetDouble() == 0.5);

    REQUIRE(std::string(doc["shapes"][3]["type"].GetString()) == "plane");
    REQUIRE(doc["shapes"][3]["plane"]["sizeX"].GetDouble() == 2.0);
    REQUIRE(doc["shapes"][3]["plane"]["sizeZ"].GetDouble() == 3.0);

    // 根 Group 的 boundingVolume 仍是 AABB→box（非 Shape 路径，沿用旧逻辑）。
    REQUIRE(std::string(doc["shapes"][4]["type"].GetString()) == "box");

    // --- 2. 四个几何叶子的 boundingVolume 各引用对应 shape（居中 ⇒ 无 translation）---
    // nodes[0]=根 Group；nodes[1..4]=sphere/capsule/cylinder/plane。
    const rapidjson::SizeType leaf_shape[4] = {0u, 1u, 2u, 3u};
    for (rapidjson::SizeType i = 0; i < 4u; ++i)
    {
        const auto& volume = doc["nodes"][i + 1]["boundingVolume"];
        REQUIRE(volume.IsObject());
        REQUIRE(volume["shape"].GetInt() == static_cast<int>(leaf_shape[i]));
        REQUIRE_FALSE(volume.HasMember("translation"));
    }
    // 根 Group 引用 box（shapes[4]）。
    REQUIRE(doc["nodes"][0]["boundingVolume"]["shape"].GetInt() == 4);

    cleanup(path);
    cleanup(temp_path("asg_gltf_shapes.bin"));
}

TEST_CASE("io/gltf.h {Native}：boundingVolume 读回重建 Geometry::shape（round-trip 保真）", "[io][gltf][shape]")
{
    const auto path = temp_path("asg_gltf_shape_roundtrip.gltf");
    std::filesystem::remove(path);

    auto scene = asg::Group::create();
    scene->add_child(asg::create_sphere(2.0f)); // radius=2

    asg::GltfWriteOptions options;
    options.profile = asg::GltfProfile::Native;
    REQUIRE(asg::write_gltf(scene, path.string(), options));

    // 读回：sphere 的 boundingVolume.shape → geometry->shape = SphereShape{radius=2}。
    const auto root = asg::read_gltf(path.string()).cast<asg::Group>();
    REQUIRE(root != nullptr);
    REQUIRE(root->children().size() == 1u);
    const auto geom = root->children()[0].cast<asg::Geometry>();
    REQUIRE(geom != nullptr);
    REQUIRE(geom->shape != nullptr);
    REQUIRE(geom->shape->shape_type() == asg::ShapeType::Sphere);
    const auto* sphere = dynamic_cast<const asg::SphereShape*>(geom->shape.get());
    REQUIRE(sphere != nullptr);
    REQUIRE(sphere->radius == 2.0f);

    cleanup(path);
    cleanup(temp_path("asg_gltf_shape_roundtrip.bin"));
}

TEST_CASE("io/gltf.h {Native}：Mesh 写多 primitive mesh（一个 mesh 含多个 primitive）", "[io][gltf][mesh]")
{
    const auto path = temp_path("asg_gltf_mesh.gltf");
    std::filesystem::remove(path);

    auto scene = asg::Group::create();
    auto mesh = asg::Mesh::create();
    mesh->add_primitive(asg::create_sphere(1.0f)); // radius=1
    mesh->add_primitive(asg::create_box());        // 默认 [-0.5,0.5]^3
    scene->add_child(mesh);

    asg::GltfWriteOptions options;
    options.profile = asg::GltfProfile::Native;
    REQUIRE(asg::write_gltf(scene, path.string(), options));

    const rapidjson::Document doc = parse_file(path);
    // 一个 Mesh → 一个 mesh（含 2 个 primitive），而非拆成 2 个单 primitive mesh。
    REQUIRE(doc["meshes"].Size() == 1u);
    REQUIRE(doc["meshes"][0]["primitives"].Size() == 2u);

    cleanup(path);
    cleanup(temp_path("asg_gltf_mesh.bin"));
}

TEST_CASE("io/gltf.h {Native,Binary}：GLB v2 容器 + 2.1 JSON / 往返 / 确定性", "[io][gltf]")
{
    // 为什么 v2 容器能装 2.1 JSON：**GLB 头的版本号只表示"容器版本"**，与 `asset.version`（JSON 版本）
    // **无关**（`docs/planning/gltf_export_modes.md` 文首的规范核对原文 ⭐）⇒ `{Native, Binary}` 无需
    // GLB v3（v3 = 64 位容器，只在 >4 GiB 才有意义，且规范 GLB 章至今未核 ✗）。
    // 本用例只钉"容器层与 JSON 版本可组合"这一事实；2.1 的字段级断言（shapes / boundingVolume / uuid）
    // 留在各自的专用用例里（"同一事实不两处钉"）。
    const auto path = temp_path("asg_gltf_native_binary.glb");
    std::filesystem::remove(path);

    const auto scene = make_scene();

    asg::GltfWriteOptions options;
    options.profile = asg::GltfProfile::Native;
    options.container = asg::GltfContainer::Binary;

    REQUIRE(asg::write_gltf(scene, path.string(), options));

    // --- 1. 容器头：magic 'glTF' / **容器版本 = 2**（不是 3）/ 总长 == 文件大小 --------
    const std::vector<std::uint8_t> glb = read_bytes(path);
    REQUIRE(glb.size() > 20u);
    REQUIRE(glb[0] == 'g');
    REQUIRE(glb[1] == 'l');
    REQUIRE(glb[2] == 'T');
    REQUIRE(glb[3] == 'F');
    REQUIRE(read_u32(glb, 4) == 2u); // ← 关键：容器版本仍是 v2
    REQUIRE(read_u32(glb, 8) == glb.size());

    // --- 2. JSON chunk：`asset.version == "2.1"`（容器版本与 JSON 版本互不影响）-------
    const std::uint32_t json_length = read_u32(glb, 12);
    REQUIRE(read_u32(glb, 16) == 0x4E4F534Au); // 'JSON'
    REQUIRE(json_length % 4u == 0u);
    const std::string json_text(reinterpret_cast<const char*>(glb.data()) + 20, json_length);
    rapidjson::Document doc;
    doc.Parse(json_text.c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(std::string(doc["asset"]["version"].GetString()) == "2.1");

    // --- 3. BIN chunk：类型 / 4 字节对齐 / 尾部对齐到文件末 ------------------------
    const std::uint32_t bin_off = 20u + json_length;
    const std::uint32_t bin_length = read_u32(glb, bin_off);
    REQUIRE(read_u32(glb, bin_off + 4u) == 0x004E4942u); // 'BIN\0'
    REQUIRE(bin_length % 4u == 0u);
    REQUIRE(bin_off + 8u + bin_length == glb.size());

    // --- 4. 往返：读回再写（同路径）⇒ 逐字节一致（2.1 的判据 = 自身往返）-----------
    const auto reread = asg::read_gltf(path.string());
    REQUIRE(reread != nullptr);
    REQUIRE(asg::write_gltf(reread, path.string(), options));
    REQUIRE(read_bytes(path) == glb);

    // --- 5. GLB v3（64 位容器）仍显式拒绝（未实现；规范 GLB 章未核）----------------
    asg::GltfWriteOptions v3 = options;
    v3.glb_version = asg::GlbVersion::V3;
    REQUIRE_FALSE(asg::write_gltf(scene, temp_path("asg_gltf_unused_v3_native.glb").string(), v3));

    cleanup(path);
}

TEST_CASE("io/gltf.h {Native,External}：组节点盒 = 子盒并集（translation 即盒心）", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_native_nested.gltf");
    std::filesystem::remove(path);

    // 组(0) → MatrixTransform(1，平移 (4,0,0)) → 几何(2，单位立方体)
    // ⇒ 在**组**的局部空间里几何被推到 x∈[3.5,4.5] ⇒ 组盒 = 盒心 (4,0,0)、尺寸 (1,1,1)
    //   （= "父包住后代"：`M_子 * 子盒 ⊆ 父盒`，此处恰好相等）
    auto root = asg::Group::create();
    auto transform = asg::MatrixTransform::create();
    reinterpret_cast<float*>(&transform->matrix)[12] = 4.0f;
    auto geometry = asg::create_box();
    transform->add_child(geometry);
    root->add_child(transform);

    asg::GltfWriteOptions native;
    native.profile = asg::GltfProfile::Native;
    REQUIRE(asg::write_gltf(root, path.string(), native));

    const rapidjson::Document doc = parse_file(path);

    // 组(0)：盒心 (4,0,0) ⇒ **出** `translation`（尺寸仍是 1³ ⇒ 复用同一个 shape）
    const auto& root_volume = doc["nodes"][0]["boundingVolume"];
    REQUIRE(root_volume["shape"].GetInt() == 0);
    REQUIRE(root_volume["translation"].Size() == 3u);
    REQUIRE(root_volume["translation"][0].GetDouble() == 4.0);
    REQUIRE(root_volume["translation"][1].GetDouble() == 0.0);
    REQUIRE(root_volume["translation"][2].GetDouble() == 0.0);

    // 变换节点(1) 与 几何节点(2)：盒在**各自局部空间**里都以原点为中心 ⇒ 无 `translation`
    //（"平移体现在父盒、不体现在自己" —— 这条就是"盒在节点本地空间"的判据）
    REQUIRE(doc["nodes"][1]["boundingVolume"]["shape"].GetInt() == 0);
    REQUIRE_FALSE(doc["nodes"][1]["boundingVolume"].HasMember("translation"));
    REQUIRE(doc["nodes"][2]["boundingVolume"]["shape"].GetInt() == 0);
    REQUIRE_FALSE(doc["nodes"][2]["boundingVolume"].HasMember("translation"));

    REQUIRE(doc["shapes"].Size() == 1u); // 三个盒同尺寸 ⇒ 一个 shape（去重）

    cleanup(path);
    cleanup(temp_path("asg_gltf_native_nested.bin"));
}

TEST_CASE("io/gltf.h 自身往返：结构与元数据一致 + 同路径重写逐字节一致", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_rt.gltf");
    const auto bin_path = temp_path("asg_gltf_rt.bin");
    std::filesystem::remove(path);
    std::filesystem::remove(bin_path);

    // 场景：MatrixTransform(平移 (4,0,0)) → Group → Geometry(create_box) + Material（因子 + 元数据 + 身份）
    auto transform = asg::MatrixTransform::create();
    reinterpret_cast<float*>(&transform->matrix)[12] = 4.0f;
    auto group = asg::Group::create();
    auto geometry = asg::create_box();
    auto material = asg::Material::create();
    material->metallic_factor = 0.75f;
    material->roughness_factor = 0.125f;
    material->double_sided = true;
    REQUIRE(material->get_or_create_metadata()->add_entry("author", "asg-round-trip"));
    REQUIRE(material->get_or_create_metadata()->add_entry("revision", 7));
    asg::block128 id{};
    for (int i = 0; i < 16; ++i)
    {
        id.value[i] = static_cast<std::uint8_t>(0x10 + i);
    }
    material->set_uuid(id);
    geometry->material = material;
    group->add_child(geometry);
    transform->add_child(group);

    asg::GltfWriteOptions options; // 默认 `{Compat, External}`
    REQUIRE(asg::write_gltf(transform, path.string(), options));
    const std::vector<std::uint8_t> json_bytes = read_bytes(path);
    const std::vector<std::uint8_t> payload_bytes = read_bytes(bin_path);

    // --- 读回 ---------------------------------------------------------------
    const auto reread = asg::read_gltf(path.string());
    REQUIRE(reread != nullptr);
    const auto root = reread.cast<asg::MatrixTransform>();
    REQUIRE(root != nullptr);
    REQUIRE(std::memcmp(&root->matrix, &transform->matrix, sizeof(asg::mat4)) == 0);
    REQUIRE(root->children().size() == 1u);
    const auto read_group = root->children()[0].cast<asg::Group>();
    REQUIRE(read_group != nullptr);
    REQUIRE(read_group->children().size() == 1u);
    const auto read_geometry = read_group->children()[0].cast<asg::Geometry>();
    REQUIRE(read_geometry != nullptr);

    // 几何：**真正的结构相等**（`Geometry::compare` 会递归比较四个数组的内容）
    REQUIRE(read_geometry->compare(*geometry) == 0);

    // 材质：因子 + 元数据（`extras` 往返）+ **稳定身份**（`_asg_uuid` 往返）
    REQUIRE(read_geometry->material != nullptr);
    REQUIRE(read_geometry->material->double_sided);
    REQUIRE(read_geometry->material->metallic_factor == 0.75f);
    REQUIRE(read_geometry->material->roughness_factor == 0.125f);
    REQUIRE(read_geometry->material->metadata() != nullptr);
    REQUIRE(read_geometry->material->metadata()->compare(*material->metadata()) == 0);
    // 身份：**Compat（2.0）档不写**（D95 §7.1：2.0 不需要身份）⇒ 读回**没有**身份才是正确行为
    REQUIRE_FALSE(read_geometry->material->has_uuid());

    // --- 再写一遍（**同路径**）⇒ 逐字节一致（往返稳定性的最强形式）-----------
    REQUIRE(asg::write_gltf(reread, path.string(), options));
    REQUIRE(read_bytes(path) == json_bytes);
    REQUIRE(read_bytes(bin_path) == payload_bytes);

    // --- fail-closed：文件不存在 ⇒ nullptr（而非"空场景"）------------------
    REQUIRE(asg::read_gltf(temp_path("asg_gltf_rt_missing.gltf").string()) == nullptr);

    // --- `Native`（2.1）档：身份**才**落盘（`extras._asg_uuid`）-----------------
    asg::GltfWriteOptions native;
    native.profile = asg::GltfProfile::Native;
    const auto native_path = temp_path("asg_gltf_rt_native.gltf");
    std::filesystem::remove(native_path);
    REQUIRE(asg::write_gltf(transform, native_path.string(), native));
    const std::vector<std::uint8_t> native_bytes = read_bytes(native_path);

    const auto native_reread = asg::read_gltf(native_path.string());
    REQUIRE(native_reread != nullptr);
    const auto native_root = native_reread.cast<asg::MatrixTransform>();
    REQUIRE(native_root != nullptr);
    const auto native_group = native_root->children()[0].cast<asg::Group>();
    REQUIRE(native_group != nullptr);
    const auto native_geometry = native_group->children()[0].cast<asg::Geometry>();
    REQUIRE(native_geometry != nullptr);
    REQUIRE(native_geometry->material != nullptr);
    REQUIRE(native_geometry->material->has_uuid());
    REQUIRE(native_geometry->material->uuid_text() == material->uuid_text());
    // ⚠️ 保留键**不混进元数据**：读侧取出 `_asg_uuid` 后必须移除，否则这里会多一个键、比较失败
    REQUIRE(native_geometry->material->metadata() != nullptr);
    REQUIRE(native_geometry->material->metadata()->compare(*material->metadata()) == 0);

    REQUIRE(asg::write_gltf(native_reread, native_path.string(), native));
    REQUIRE(read_bytes(native_path) == native_bytes);

    cleanup(native_path);
    cleanup(temp_path("asg_gltf_rt_native.bin"));

    cleanup(path);
    cleanup(bin_path);
}

namespace
{

// 逐元素比较（容差）：`decompose` → 重组必然带 ~1e-7 的浮点往返误差，不能逐位比
bool matrices_close(const asg::mat4& lhs, const asg::mat4& rhs, float epsilon = 1.0e-5f)
{
    const auto* a = reinterpret_cast<const float*>(&lhs);
    const auto* b = reinterpret_cast<const float*>(&rhs);
    for (int i = 0; i < 16; ++i)
    {
        if (std::abs(a[i] - b[i]) > epsilon)
        {
            return false;
        }
    }
    return true;
}

// 「实例组」：N 个 `MatrixTransform`（各带自己的 TRS）**共享同一份** `mesh`
asg::ref_ptr<asg::Group> make_instance_group(const asg::ref_ptr<asg::Geometry>& mesh)
{
    auto group = asg::Group::create();
    const asg::vec3 offsets[3] = {asg::vec3(0.0f, 0.0f, 0.0f),
                                  asg::vec3(1.0f, 0.0f, 0.0f),
                                  asg::vec3(0.0f, 2.0f, 0.0f)};
    const asg::vec3 scales[3] = {
        asg::vec3(1.0f, 1.0f, 1.0f), asg::vec3(2.0f, 1.0f, 1.0f), asg::vec3(1.0f, 1.0f, 0.5f)};
    const asg::quat rotations[3] = {asg::quat(0.0f, asg::vec3(0.0f, 0.0f, 1.0f)),      // 单位（angle = 0）
                                    asg::quat(1.5707964f, asg::vec3(0.0f, 0.0f, 1.0f)), // 绕 Z 90°
                                    asg::quat(0.0f, asg::vec3(1.0f, 0.0f, 0.0f))};
    for (std::size_t i = 0; i < 3u; ++i)
    {
        auto instance = asg::MatrixTransform::create();
        instance->matrix = asg::translate(offsets[i]) * asg::rotate(rotations[i]) * asg::scale(scales[i]);
        instance->add_child(mesh);
        group->add_child(instance);
    }
    return group;
}

bool declares_extension(const rapidjson::Document& doc, const char* name)
{
    if (!doc.HasMember("extensionsUsed") || !doc["extensionsUsed"].IsArray())
    {
        return false;
    }
    for (const auto& entry : doc["extensionsUsed"].GetArray())
    {
        if (entry.IsString() && std::string(entry.GetString()) == name)
        {
            return true;
        }
    }
    return false;
}

} // namespace

// ---------------------------------------------------------------------------
// 实例化（`EXT_mesh_gpu_instancing`，v6 `V6.5` 步 1 = 路线 C）：
//   读侧 = 把逐实例 TRS **展开**成 N 个 `MatrixTransform`（共享同一份 mesh，零渲染改动）；
//   写侧 = **反向折叠**回扩展（+ 根级 `extensionsUsed` 声明）。
// 判据（`planning/instancing.md` §7-④ / §7-5）：
//   ① 产物结构（单节点 + `mesh` + `attributes` 三件套 + `extensionsUsed`，**不进** `extensionsRequired`）；
//   ② 往返（读回实例数与逐实例矩阵一致）+ 折叠对"读回的树"同样成立（稳定）；
//   ③ 真实资产的写法（`extensionsRequired` 含该扩展 = DamagedHelmetGpuInstancing.gltf 的形态）
//      **不再整份拒读**；④ 零扰动（不同几何 / 单子节点都**不得**被误折）。
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf.h 实例化（EXT_mesh_gpu_instancing）：读展开 / 写折叠 / 往返", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_instancing.gltf");
    const auto bin_path = temp_path("asg_gltf_instancing.bin");
    std::filesystem::remove(path);
    std::filesystem::remove(bin_path);

    const auto group = make_instance_group(asg::create_box());

    asg::GltfWriteOptions options; // 默认 `{Compat, External}`
    REQUIRE(asg::write_gltf(group, path.string(), options));
    const rapidjson::Document doc = parse_file(path);

    // --- ① 结构：N 个实例 = **一个** node（没有被展开成 N 个）-------------------
    REQUIRE(declares_extension(doc, "EXT_mesh_gpu_instancing"));
    REQUIRE_FALSE(doc.HasMember("extensionsRequired")); // 降级友好（口径待重拍，见 planning/instancing.md §14.4）
    REQUIRE(doc["nodes"].Size() == 1u);
    REQUIRE(doc["meshes"].Size() == 1u);
    const rapidjson::Value& node = doc["nodes"][0];
    REQUIRE(node.HasMember("mesh"));
    REQUIRE(node.HasMember("extensions"));
    const rapidjson::Value& attributes = node["extensions"]["EXT_mesh_gpu_instancing"]["attributes"];
    REQUIRE(attributes.HasMember("TRANSLATION"));
    REQUIRE(attributes.HasMember("ROTATION"));
    REQUIRE(attributes.HasMember("SCALE"));
    REQUIRE(std::string(doc["accessors"][attributes["TRANSLATION"].GetUint()]["type"].GetString()) == "VEC3");
    REQUIRE(std::string(doc["accessors"][attributes["ROTATION"].GetUint()]["type"].GetString()) == "VEC4");
    REQUIRE(std::string(doc["accessors"][attributes["SCALE"].GetUint()]["type"].GetString()) == "VEC3");
    REQUIRE(doc["accessors"][attributes["TRANSLATION"].GetUint()]["count"].GetUint() == 3u);
    REQUIRE(doc["accessors"][attributes["ROTATION"].GetUint()]["count"].GetUint() == 3u);

    // --- ② 读回：**一个 `InstancingNode`**（双轨：单几何 + 无自定义 shader ⇒ 拿"一次提交"收益）---
    //     逐实例 T/R/S 与源一致；唯一子节点是共享的同一份几何。
    const auto reread = asg::read_gltf(path.string());
    REQUIRE(reread != nullptr);
    const auto read_instancing = reread.cast<asg::InstancingNode>();
    REQUIRE(read_instancing != nullptr);
    REQUIRE(read_instancing->instance_count() == 3u);
    REQUIRE(read_instancing->children().size() == 1u);
    REQUIRE(read_instancing->children()[0].cast<asg::Geometry>() != nullptr);
    REQUIRE(read_instancing->translations != nullptr);
    REQUIRE(read_instancing->rotations != nullptr);
    REQUIRE(read_instancing->scales != nullptr);
    for (std::uint32_t i = 0; i < 3u; ++i)
    {
        const auto source = group->children()[i].cast<asg::MatrixTransform>();
        REQUIRE(source != nullptr);
        // 合成 `T_i · R_i · S_i` 再与源矩阵比 ⇒ 对四元数符号（q / −q 表示同一旋转）不敏感。
        const asg::vec3 t = (*read_instancing->translations)[i];
        const asg::vec4 q = (*read_instancing->rotations)[i];
        const asg::vec3 s = (*read_instancing->scales)[i];
        const asg::mat4 composed =
            asg::translate(t) * asg::rotate(asg::quat(q.x, q.y, q.z, q.w)) * asg::scale(s);
        REQUIRE(matrices_close(composed, source->matrix));
    }

    // --- ③ 折叠稳定 + 确定性：对**读回的树**再写一次 ⇒ 仍是一个节点，且逐字节可重复 ------
    REQUIRE(asg::write_gltf(reread, path.string(), options));
    const rapidjson::Document rewritten = parse_file(path);
    REQUIRE(declares_extension(rewritten, "EXT_mesh_gpu_instancing"));
    REQUIRE(rewritten["nodes"].Size() == 1u);
    const std::vector<std::uint8_t> second = read_bytes(path);
    REQUIRE(asg::write_gltf(reread, path.string(), options));
    REQUIRE(read_bytes(path) == second);

    // --- ④ `extensionsRequired` 形态（真实资产的写法）**不再拒读** ------------------
    // 修复前：`EXT_mesh_gpu_instancing` 不在允许列表 ⇒ 此文件被 `return nullptr` **整份拒掉**。
    std::string text = read_text(path);
    const std::string key = "\"extensionsUsed\"";
    const std::size_t pos = text.find(key);
    REQUIRE(pos != std::string::npos);
    text.insert(pos, "\"extensionsRequired\":[\"EXT_mesh_gpu_instancing\"],");
    const auto required_path = temp_path("asg_gltf_instancing_required.gltf");
    std::filesystem::remove(required_path);
    {
        // 同目录另存 ⇒ `buffers[0].uri`（相对名）仍指向同一份 `.bin`
        std::ofstream out(required_path, std::ios::binary);
        REQUIRE(out.good());
        out << text;
    }
    const auto required_read = asg::read_gltf(required_path.string());
    REQUIRE(required_read != nullptr);
    REQUIRE(required_read.cast<asg::InstancingNode>() != nullptr);
    cleanup(required_path);

    // --- ⑤ 零扰动：**不得**把普通节点误折成实例化 ------------------------------------
    const auto guard_path = temp_path("asg_gltf_instancing_guard.gltf");
    std::filesystem::remove(guard_path);
    auto plain = asg::Group::create();
    auto first = asg::MatrixTransform::create();
    first->add_child(asg::create_box());
    auto second_transform = asg::MatrixTransform::create();
    second_transform->add_child(asg::create_box()); // 另一份几何：内容相同但**对象不同** ⇒ 不折
    plain->add_child(first);
    plain->add_child(second_transform);
    REQUIRE(asg::write_gltf(plain, guard_path.string(), options));
    const rapidjson::Document guard = parse_file(guard_path);
    REQUIRE_FALSE(guard.HasMember("extensionsUsed")); // 未折叠 ⇒ 不声明该扩展
    // 未折叠 ⇒ 每个 asg 节点各出一个 glTF node（父 + 2 变换 + 2 几何叶子 = 5）；
    // 对照折叠档（同一个场景只需 **1** 个 node + `mesh` 引用）
    REQUIRE(guard["nodes"].Size() == 5u);
    cleanup(guard_path);
    cleanup(temp_path("asg_gltf_instancing_guard.bin"));

    // 单子节点（即便共享几何）同样不折 —— 概率性判据：「一个实例」不是实例化
    const auto single_path = temp_path("asg_gltf_instancing_single.gltf");
    std::filesystem::remove(single_path);
    auto single = asg::Group::create();
    auto only = asg::MatrixTransform::create();
    auto shared_mesh = asg::create_box();
    only->add_child(shared_mesh);
    single->add_child(only);
    REQUIRE(asg::write_gltf(single, single_path.string(), options));
    REQUIRE_FALSE(parse_file(single_path).HasMember("extensionsUsed"));
    cleanup(single_path);
    cleanup(temp_path("asg_gltf_instancing_single.bin"));

    cleanup(path);
    cleanup(bin_path);
}

// `KHR_texture_transform`（`C110`，`TT1` = A 路线）：**一致**的单通道变换折进几何 UV。
// 造一个"带 baseColorTexture + 单通道变换（scale (2,1)、rotation 0、offset 0)"的资产，
// 读回断言 UV == scale ⊙ 原 UV（精确乘法）。
TEST_CASE("io/gltf.h KHR_texture_transform：一致变换折进 UV", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_uv_transform.gltf");
    const auto bin_path = temp_path("asg_gltf_uv_transform.bin");
    std::filesystem::remove(path);
    std::filesystem::remove(bin_path);

    auto box = asg::create_box();
    auto material = asg::Material::create();
    auto pixels = asg::UBVec4Array2D::create(2u, 2u);
    {
        auto* bytes = reinterpret_cast<std::uint8_t*>(pixels->data());
        for (std::size_t i = 0; i < 16u; ++i)
        {
            bytes[i] = static_cast<std::uint8_t>(64u);
        }
    }
    pixels->properties.format = 37u; // RGBA8_UNORM（同 checker_texture 的 k_rgba8_unorm）
    material->base_color_image = asg::Image::create(pixels);
    box->material = material;

    const auto source_uv = box->tex_coord_array.cast<asg::Vec2Array>();
    REQUIRE(source_uv != nullptr);

    asg::GltfWriteOptions options;
    REQUIRE(asg::write_gltf(box, path.string(), options));

    // 给 `materials[0].pbrMetallicRoughness.baseColorTexture` 加 `KHR_texture_transform`（scale 2,1）。
    rapidjson::Document doc = parse_file(path);
    rapidjson::Document::AllocatorType& alloc = doc.GetAllocator();
    rapidjson::Value& info = doc["materials"][0]["pbrMetallicRoughness"]["baseColorTexture"];
    REQUIRE(info.IsObject());
    rapidjson::Value scale(rapidjson::kArrayType);
    scale.PushBack(2.0, alloc);
    scale.PushBack(1.0, alloc);
    rapidjson::Value transform(rapidjson::kObjectType);
    transform.AddMember("scale", scale, alloc);
    rapidjson::Value extensions(rapidjson::kObjectType);
    extensions.AddMember("KHR_texture_transform", transform, alloc);
    info.AddMember("extensions", extensions, alloc);
    {
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        doc.Accept(writer);
        std::ofstream out(path, std::ios::binary);
        REQUIRE(out.good());
        out.write(buffer.GetString(), static_cast<std::streamsize>(buffer.GetSize()));
    }

    const auto reread = asg::read_gltf(path.string());
    REQUIRE(reread != nullptr);
    const asg::ref_ptr<asg::Geometry> geometry = reread.cast<asg::Geometry>();
    REQUIRE(geometry != nullptr);
    const auto uv = geometry->tex_coord_array.cast<asg::Vec2Array>();
    REQUIRE(uv != nullptr);
    REQUIRE(uv->value_count() == source_uv->value_count());
    for (std::size_t i = 0; i < uv->value_count(); ++i)
    {
        const asg::vec2 expected{(*source_uv)[i].x * 2.0f, (*source_uv)[i].y};
        REQUIRE((*uv)[i].x == expected.x); // ×2 精确
        REQUIRE((*uv)[i].y == expected.y);
    }

    cleanup(path);
    cleanup(bin_path);
    cleanup(temp_path("asg_gltf_uv_transform_tex0.png"));
}

TEST_CASE("io/gltf.h 纹理：images/samplers/textures（三形态 + 去重）+ 外部校验判据", "[io][gltf]")
{
    // 带贴图样本：写 `{Compat, External}` ⇒ `.gltf` + `.bin` + `<name>_tex0.png` 三件同目录落盘。
    // 外部判据 = `tests/CMakeLists.txt` 的 `gltf_external_validate_textures`（官方校验器）。
    const auto path = temp_path("asg_gltf_tex.gltf");
    const auto bin_path = temp_path("asg_gltf_tex.bin");
    const auto png_path = temp_path("asg_gltf_tex_tex0.png");
    cleanup(path);
    cleanup(bin_path);
    cleanup(png_path);

    // 2×2 RGBA8：用**裸字节**填充（不依赖 ubvec4 的成员名 —— 与 io/image_codec.cpp 同一手法）。
    auto pixels = asg::UBVec4Array2D::create(2u, 2u);
    {
        auto* bytes = reinterpret_cast<std::uint8_t*>(pixels->data());
        for (std::size_t i = 0; i < 4u; ++i)
        {
            bytes[i * 4u + 0] = static_cast<std::uint8_t>(i * 60u); // R
            bytes[i * 4u + 1] = 0u;                                 // G
            bytes[i * 4u + 2] = 0u;                                 // B
            bytes[i * 4u + 3] = 255u;                               // A
        }
    }
    pixels->properties.format = 37u; // VK_FORMAT_R8G8B8A8_UNORM（与桥仓 / io 的约定一致）
    auto image = asg::Image::create(pixels);

    auto material = asg::Material::create();
    material->base_color_image = image;
    material->emissive_image = image; // 同一张 ⇒ `images` / `textures` 应**去重**
    auto sampler = asg::Sampler::create();
    sampler->mag_filter = asg::Filter::Nearest;              // → glTF 9728
    sampler->min_filter = asg::Filter::Linear;               // → glTF 9729
    sampler->address_mode_u = asg::AddressMode::ClampToEdge; // → glTF 33071
    material->sampler = sampler;                             // v 未设 ⇒ Repeat(10497)

    auto box = asg::create_box();
    box->material = material;
    auto root = asg::Group::create();
    root->add_child(box);

    REQUIRE(asg::write_gltf(root, path.string()));

    const auto doc = parse_file(path);

    // --- 纹理三件套（去重 + 枚举映射）---------------------------------------
    REQUIRE(doc.HasMember("images"));
    REQUIRE(doc["images"].Size() == 1u); // 两个材质槽引用同一 `Image*` ⇒ 去重
    REQUIRE(std::string(doc["images"][0]["uri"].GetString()) == "asg_gltf_tex_tex0.png");
    REQUIRE(doc.HasMember("samplers"));
    REQUIRE(doc["samplers"].Size() == 1u);
    // ⚠️ 必须写 glTF 数值（引擎枚举是 0/1/2，而实测**校验器不校验这些枚举** ⇒ 写错无人发现）
    REQUIRE(doc["samplers"][0]["magFilter"].GetInt() == 9728);
    REQUIRE(doc["samplers"][0]["minFilter"].GetInt() == 9729);
    REQUIRE(doc["samplers"][0]["wrapS"].GetInt() == 33071);
    REQUIRE(doc["samplers"][0]["wrapT"].GetInt() == 10497);
    REQUIRE(doc.HasMember("textures"));
    REQUIRE(doc["textures"].Size() == 1u); // {source, sampler} 相同 ⇒ 去重
    REQUIRE(doc["textures"][0]["source"].GetInt() == 0);
    REQUIRE(doc["textures"][0]["sampler"].GetInt() == 0);

    // --- 材质引用 -----------------------------------------------------------
    REQUIRE(doc["materials"].Size() == 1u);
    REQUIRE(doc["materials"][0]["pbrMetallicRoughness"]["baseColorTexture"]["index"].GetInt() == 0);
    REQUIRE(doc["materials"][0]["emissiveTexture"]["index"].GetInt() == 0);

    // --- 旁路 PNG 真落盘 + 真 PNG（魔数）------------------------------------
    REQUIRE(std::filesystem::exists(png_path));
    REQUIRE(std::filesystem::file_size(png_path) > 0u);
    {
        std::ifstream in(png_path, std::ios::binary);
        REQUIRE(in.good());
        std::uint8_t magic[4] = {};
        in.read(reinterpret_cast<char*>(magic), 4);
        // PNG 签名首 4 字节：\x89 'P' 'N' 'G' ⇒ 证明写出的是真图片（实测校验器会**真解码**）
        REQUIRE(magic[0] == 0x89u);
        REQUIRE(magic[1] == 'P');
        REQUIRE(magic[2] == 'N');
        REQUIRE(magic[3] == 'G');
    }

    // --- 往返（读侧判据）：三容器各走一条 `image_at` 分支 ---------------------
    // 公共断言：材质三处贴图 / 采样器枚举 / 像素逐点（写侧填充 R=0,60,120,180，A=255）
    const auto check_reread = [](const asg::ref_ptr<asg::Group>& root, const char* what) {
        INFO(what);
        REQUIRE(root != nullptr);
        REQUIRE(root->children().size() == 1u);
        const auto read_geometry = root->children()[0].cast<asg::Geometry>();
        REQUIRE(read_geometry != nullptr);
        const asg::ref_ptr<asg::Material>& read_material = read_geometry->material;
        REQUIRE(read_material != nullptr);
        REQUIRE(read_material->base_color_image != nullptr);
        const asg::ref_ptr<asg::Data>& read_data = read_material->base_color_image->data;
        REQUIRE(read_data != nullptr); // ⚠️ 守卫：先前直接链式解引用 `->data->...`（空则崩）
        REQUIRE(read_material->base_color_image->width() == 2u);
        REQUIRE(read_material->base_color_image->height() == 2u);
        REQUIRE(read_material->base_color_image->format == 37u); // RGBA8（与写侧约定一致）
        const auto* bytes = static_cast<const std::uint8_t*>(read_data->data_pointer());
        REQUIRE(bytes != nullptr);
        for (std::size_t i = 0; i < 4u; ++i)
        {
            REQUIRE(bytes[i * 4u + 0] == static_cast<std::uint8_t>(i * 60u));
            REQUIRE(bytes[i * 4u + 3] == 255u);
        }
        REQUIRE(read_material->emissive_image != nullptr); // 与 base 同一 `Image` ⇒ 读侧也应非空
        REQUIRE(read_material->sampler != nullptr);
        REQUIRE(read_material->sampler->mag_filter == asg::Filter::Nearest);
        REQUIRE(read_material->sampler->min_filter == asg::Filter::Linear);
        REQUIRE(read_material->sampler->address_mode_u == asg::AddressMode::ClampToEdge);
        REQUIRE(read_material->sampler->address_mode_v == asg::AddressMode::Repeat);
        // glTF 无 `wrapR` ⇒ W 轴按 U（与写出器对称）
        REQUIRE(read_material->sampler->address_mode_w == asg::AddressMode::ClampToEdge);
    };

    // ① External：走 `read_file_bytes`（外部 PNG 文件）
    check_reread(asg::read_gltf(path.string()).cast<asg::Group>(), "External（外部 PNG）");

    // ② Embedded：走图片**自己的** data URI（且不产旁路 PNG）
    {
        const auto emb_path = temp_path("asg_gltf_tex_emb.gltf");
        cleanup(emb_path);
        asg::GltfWriteOptions embedded;
        embedded.container = asg::GltfContainer::Embedded;
        REQUIRE(asg::write_gltf(root, emb_path.string(), embedded));
        check_reread(asg::read_gltf(emb_path.string()).cast<asg::Group>(), "Embedded（图片 data URI）");
        cleanup(emb_path);
    }

    // ③ Binary（GLB）：走 `bufferView` + `mimeType`（`bin_` 切片）
    {
        const auto glb_path = temp_path("asg_gltf_tex.glb");
        cleanup(glb_path);
        asg::GltfWriteOptions binary;
        binary.container = asg::GltfContainer::Binary;
        REQUIRE(asg::write_gltf(root, glb_path.string(), binary));
        check_reread(asg::read_gltf(glb_path.string()).cast<asg::Group>(), "Binary（bufferView）");
        cleanup(glb_path);
    }

    cleanup(path);
    cleanup(bin_path);
    cleanup(png_path);
}

TEST_CASE("io/gltf.h 贴图编码：EXT_texture_webp（同图双出 + 只进 extensionsUsed + 往返）", "[io][gltf]")
{
    // 归属依据 = `decisions.md` **D102**（判据 = 本体能否承载，2026-10-16 修订；该扩展归库本体）。
    // 外部判据 = `tests/CMakeLists.txt` 的 `gltf_external_validate_texture_webp`：官方校验器**真解码**
    // 图片字节 ⇒ 本用例是"我们写出的 WebP 是合法图片"的常驻证据（半截字节必然报错）。
    // ⚠️ 本用例只写**一个**档（WebP 档）—— 不依赖 SECTION 的声明序，产物稳定供外部门禁消费。
    const auto path = temp_path("asg_gltf_texwebp.gltf");
    const auto bin_path = temp_path("asg_gltf_texwebp.bin");
    const auto png_path = temp_path("asg_gltf_texwebp_tex0.png");
    const auto webp_path = temp_path("asg_gltf_texwebp_tex0.webp");
    cleanup(path);
    cleanup(bin_path);
    cleanup(png_path);
    cleanup(webp_path);

    // 2×2 RGBA8（R = 0/60/120/180，A = 255）——与上面的纹理用例同一填充 ⇒ 断言可**逐位**比。
    auto pixels = asg::UBVec4Array2D::create(2u, 2u);
    {
        auto* bytes = reinterpret_cast<std::uint8_t*>(pixels->data());
        for (std::size_t i = 0; i < 4u; ++i)
        {
            bytes[i * 4u + 0] = static_cast<std::uint8_t>(i * 60u); // R
            bytes[i * 4u + 1] = 0u;
            bytes[i * 4u + 2] = 0u;
            bytes[i * 4u + 3] = 255u;
        }
    }
    pixels->properties.format = 37u; // RGBA8（与 io 的约定一致）
    auto image = asg::Image::create(pixels);

    auto material = asg::Material::create();
    material->base_color_image = image;
    material->emissive_image = image; // 同一张 ⇒ WebP 侧应同样按 `Image*` 去重
    auto box = asg::create_box();
    box->material = material;
    auto root = asg::Group::create();
    root->add_child(box);

    asg::GltfWriteOptions options;
    options.image_codec = asg::GltfImageCodec::WebP;
    REQUIRE(asg::write_gltf(root, path.string(), options));

    const auto doc = parse_file(path);

    // --- 同图双出：`images` = PNG 一条 + WebP 一条（各按 `Image*` 去重）-------------------
    REQUIRE(doc["images"].Size() == 2u);
    REQUIRE(std::string(doc["images"][0]["uri"].GetString()) == "asg_gltf_texwebp_tex0.png");
    // 旁路文件按**各编码各自的序号**命名 ⇒ 同一张图的 PNG / WebP **共享 stem**（`tex0` 双份），
    // 与 `images[]` 的数组下标**无关**（那是 `{0, 1}`）。
    REQUIRE(std::string(doc["images"][1]["uri"].GetString()) == "asg_gltf_texwebp_tex0.webp");

    // --- 纹理仍是**一条**（去重键 = {source, webp_source, sampler}）------------------------
    // 核心 `source` = PNG（**回退**，必须留着）；第二源 = `extensions.EXT_texture_webp.source`。
    REQUIRE(doc["textures"].Size() == 1u);
    REQUIRE(doc["textures"][0]["source"].GetInt() == 0);
    REQUIRE(doc["textures"][0]["extensions"]["EXT_texture_webp"]["source"].GetInt() == 1);
    // ⚠️ 不设采样器 ⇒ `sampler` 键**整体不存在**（默认值不写纪律）。rapidjson 对**缺失键**取
    // `operator[]` 会 assert/abort ⇒ 这里只能 `HasMember` 判，不能直接 `GetInt()`（实测踩到）。
    REQUIRE(!doc["textures"][0].HasMember("sampler"));

    // --- 带回退 ⇒ **只进 `extensionsUsed`**，绝不进 `extensionsRequired` -------------------
    // 注册表明写该扩展 "should not be present in extensionsRequired"；写进 required 会让不认它的
    // 加载器**整文件被拒** —— 而那正是"带 PNG 回退"要防的唯一一件事。
    REQUIRE(doc.HasMember("extensionsUsed"));
    REQUIRE(doc["extensionsUsed"].Size() == 1u);
    REQUIRE(std::string(doc["extensionsUsed"][0].GetString()) == "EXT_texture_webp");
    REQUIRE(!doc.HasMember("extensionsRequired"));

    // --- 旁路 WebP 真落盘 + **真** WebP（魔数 `RIFF????WEBP`）----------------------------
    REQUIRE(std::filesystem::exists(webp_path));
    REQUIRE(std::filesystem::file_size(webp_path) > 0u);
    {
        std::ifstream in(webp_path, std::ios::binary);
        REQUIRE(in.good());
        std::uint8_t magic[12] = {};
        in.read(reinterpret_cast<char*>(magic), 12);
        REQUIRE(std::memcmp(magic, "RIFF", 4) == 0);
        REQUIRE(std::memcmp(magic + 8, "WEBP", 4) == 0);
    }

    // --- 往返（读侧判据）：WebP 是**无损**档 ⇒ 与 PNG 档**同强度**判据（逐位，不退化成 PSNR）----
    const asg::ref_ptr<asg::Object> reread_object = asg::read_gltf(path.string());
    const asg::ref_ptr<asg::Group> reread = reread_object.cast<asg::Group>();
    REQUIRE(reread != nullptr);
    REQUIRE(reread->children().size() == 1u);
    const auto read_geometry = reread->children()[0].cast<asg::Geometry>();
    REQUIRE(read_geometry != nullptr);
    REQUIRE(read_geometry->material != nullptr);
    REQUIRE(read_geometry->material->base_color_image != nullptr);
    const asg::ref_ptr<asg::Data>& read_data = read_geometry->material->base_color_image->data;
    REQUIRE(read_data != nullptr);
    REQUIRE(read_geometry->material->base_color_image->width() == 2u);
    REQUIRE(read_geometry->material->base_color_image->height() == 2u);
    REQUIRE(read_geometry->material->base_color_image->format == 37u);
    const auto* read_bytes = static_cast<const std::uint8_t*>(read_data->data_pointer());
    REQUIRE(read_bytes != nullptr);
    for (std::size_t i = 0; i < 4u; ++i)
    {
        REQUIRE(read_bytes[i * 4u + 0] == static_cast<std::uint8_t>(i * 60u));
        REQUIRE(read_bytes[i * 4u + 3] == 255u);
    }

    cleanup(path);
    cleanup(bin_path);
    cleanup(png_path);
    cleanup(webp_path);
}

TEST_CASE("io/gltf.h 贴图编码：EXT_texture_webp 读侧优先 / 坏字节回退 / 默认档零扰动", "[io][gltf]")
{
    // 三条**可机器判定**的读侧判据（用"破坏其中一条源"来反证读侧真的按期望选源）：
    //   ① 偏好：把**回退**（PNG）换成垃圾 ⇒ 结果不受影响 ⇔ 读的确实是 WebP 第二源；
    //   ② 回退：把**第二源**（WebP）换成垃圾 ⇒ 结果仍是正确像素 ⇔ 真的退回了核心 PNG；
    //   ③ 默认档：不开选项 ⇒ 产物与本次改动前**同形**（不产 WebP、不带该扩展）⇒ 零扰动。
    // ⚠️ 本用例**不复用** `asg_gltf_texwebp.gltf`（它留给外部门禁，必须保持干净）⇒ 另起文件名。
    const auto path = temp_path("asg_gltf_texwebp_rb.gltf");
    const auto bin_path = temp_path("asg_gltf_texwebp_rb.bin");
    const auto png_path = temp_path("asg_gltf_texwebp_rb_tex0.png");
    const auto webp_path = temp_path("asg_gltf_texwebp_rb_tex0.webp");
    cleanup(path);
    cleanup(bin_path);
    cleanup(png_path);
    cleanup(webp_path);

    auto pixels = asg::UBVec4Array2D::create(2u, 2u);
    {
        auto* bytes = reinterpret_cast<std::uint8_t*>(pixels->data());
        for (std::size_t i = 0; i < 4u; ++i)
        {
            bytes[i * 4u + 0] = static_cast<std::uint8_t>(i * 60u);
            bytes[i * 4u + 1] = 0u;
            bytes[i * 4u + 2] = 0u;
            bytes[i * 4u + 3] = 255u;
        }
    }
    pixels->properties.format = 37u;
    auto material = asg::Material::create();
    material->base_color_image = asg::Image::create(pixels);
    auto box = asg::create_box();
    box->material = material;
    auto root = asg::Group::create();
    root->add_child(box);

    const auto overwrite_with_garbage = [](const std::filesystem::path& file) {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        REQUIRE(out.good());
        out << "this is definitely not a valid image payload";
    };
    const auto check_pixels = [](const std::filesystem::path& file, const char* what) {
        INFO(what);
        const asg::ref_ptr<asg::Object> object = asg::read_gltf(file.string());
        const asg::ref_ptr<asg::Group> group = object.cast<asg::Group>();
        REQUIRE(group != nullptr);
        REQUIRE(group->children().size() == 1u);
        const auto geometry = group->children()[0].cast<asg::Geometry>();
        REQUIRE(geometry != nullptr);
        REQUIRE(geometry->material != nullptr);
        REQUIRE(geometry->material->base_color_image != nullptr);
        const asg::ref_ptr<asg::Data>& data = geometry->material->base_color_image->data;
        REQUIRE(data != nullptr);
        const auto* bytes = static_cast<const std::uint8_t*>(data->data_pointer());
        REQUIRE(bytes != nullptr);
        for (std::size_t i = 0; i < 4u; ++i)
        {
            REQUIRE(bytes[i * 4u + 0] == static_cast<std::uint8_t>(i * 60u));
            REQUIRE(bytes[i * 4u + 3] == 255u);
        }
    };

    asg::GltfWriteOptions webp_options;
    webp_options.image_codec = asg::GltfImageCodec::WebP;

    SECTION("默认档（不设 image_codec）= 零扰动")
    {
        REQUIRE(asg::write_gltf(root, path.string()));
        const auto doc = parse_file(path);
        REQUIRE(doc["images"].Size() == 1u); // 只 PNG 一条
        REQUIRE(!doc["textures"][0].HasMember("extensions"));
        REQUIRE(!doc.HasMember("extensionsUsed"));
        REQUIRE(!std::filesystem::exists(webp_path)); // 不产旁路 `.webp`
    }

    SECTION("读侧偏好：回退被破坏 ⇒ 结果不变（证明确实读了 WebP 第二源）")
    {
        REQUIRE(asg::write_gltf(root, path.string(), webp_options));
        REQUIRE(std::filesystem::exists(webp_path));
        overwrite_with_garbage(png_path);
        check_pixels(path, "PNG 回退被破坏 ⇒ 仍应读到 WebP 第二源");
    }

    SECTION("读侧回退：第二源被破坏 ⇒ 退回核心 PNG（不丢贴图）")
    {
        REQUIRE(asg::write_gltf(root, path.string(), webp_options));
        REQUIRE(std::filesystem::exists(webp_path));
        overwrite_with_garbage(webp_path);
        // 若无回退逻辑 ⇒ WebP 解码失败会让该贴图整体为空 ⇒ 这里必然 REQUIRE 失败。
        check_pixels(path, "WebP 坏字节 ⇒ 应回退到核心 PNG");
    }

    cleanup(path);
    cleanup(bin_path);
    cleanup(png_path);
    cleanup(webp_path);
}

TEST_CASE("io/gltf.h 贴图编码：KHR_texture_basisu（同图双出 + 只进 extensionsUsed + 往返容差）", "[io][gltf]")
{
    // 归属依据 = `decisions.md` **D102**（判据 = 本体能否承载，2026-10-16 修订；该扩展归库本体）。
    // ⚠️ 本档**不进** `external` 门禁：官方校验器对该扩展只报 1 条 Info（"not supported by the
    // validator"）、Errors 保持 0 ⇒ 它**不真解码** KTX2 载荷，拿不到"载荷合法"的外部证据。
    // 自断言的合规代理 = **本仓读侧的 `decode_ktx2`**：它用 libktx 的
    // `KTX_TEXTURE_CREATE_CHECK_GLTF_BASISU_BIT` 按**该扩展的规则**校验后加载（规则来自 libktx，
    // 不是我们自编）⇒ 下面的"往返读得进来"即"写出的 KTX2 满足扩展约束"（4 倍数宽高 / DFD 色彩
    // 空间 / orientation / swizzle）。⚠️ 编码档 = **UASTC + Zstd（有损）** ⇒ 往返判据只能是**容差**，
    // 不能像 PNG / 无损 WebP 那样断言逐字节（实测逐通道最大偏差 1/255，这里留到 ≤ 2 的余量）。
    const auto path = temp_path("asg_gltf_texbasisu.gltf");
    const auto bin_path = temp_path("asg_gltf_texbasisu.bin");
    const auto png_path = temp_path("asg_gltf_texbasisu_tex0.png");
    const auto ktx2_path = temp_path("asg_gltf_texbasisu_tex0.ktx2");
    const auto ktx2_path_b = temp_path("asg_gltf_texbasisu_tex1.ktx2");
    // 无条件 `remove`（不用 `cleanup`）：外部门禁设 `ASG_TEST_OUTPUT_DIR` 时 `cleanup` 是空操作，
    // 残留产物会让"存在 / 不存在"这类断言失真（见下面 rb 用例里的同一处说明）。
    for (const auto& stale : {path, bin_path, png_path, ktx2_path, ktx2_path_b})
    {
        std::filesystem::remove(stale);
    }

    // 4×4 RGBA8（**宽高必须是 4 的倍数** —— 该扩展的硬约束）：R = x*60 / G = y*60 / B = 128 / A = 255
    // ⇒ 16 个互不相同的颜色，恰好落进一个 UASTC 块（`= 4 的倍数`这条判据也用这张图才成立）。
    auto pixels = asg::UBVec4Array2D::create(4u, 4u);
    {
        auto* bytes = reinterpret_cast<std::uint8_t*>(pixels->data());
        for (std::size_t y = 0; y < 4u; ++y)
        {
            for (std::size_t x = 0; x < 4u; ++x)
            {
                const std::size_t i = y * 4u + x;
                bytes[i * 4u + 0] = static_cast<std::uint8_t>(x * 60u);
                bytes[i * 4u + 1] = static_cast<std::uint8_t>(y * 60u);
                bytes[i * 4u + 2] = 128u;
                bytes[i * 4u + 3] = 255u;
            }
        }
    }
    pixels->properties.format = 37u; // RGBA8（与 io 的约定一致）
    auto image = asg::Image::create(pixels);

    auto material = asg::Material::create();
    material->base_color_image = image;          // **色彩数据** ⇒ DFD 须记 `BT709 + SRGB`
    material->metallic_roughness_image = image;  // 同一张、但作**非色彩数据** ⇒ DFD 须记 `UNSPECIFIED + LINEAR`
    auto box = asg::create_box();
    box->material = material;
    auto root = asg::Group::create();
    root->add_child(box);

    asg::GltfWriteOptions options;
    options.image_codec = asg::GltfImageCodec::Ktx2;
    REQUIRE(asg::write_gltf(root, path.string(), options));

    const auto doc = parse_file(path);

    // --- 同图双出；且**色彩用途不同 ⇒ KTX2 侧两条**（去重键含"是否色彩数据"，否则第二张会复用
    // 第一张的 DFD、与用途不符）----------------------------------------------------------
    // images[] = [PNG(baseColor)，KTX2(色彩)，KTX2(非色彩)]：PNG 侧按 `Image*` 去重 ⇒ 只一条。
    REQUIRE(doc["images"].Size() == 3u);
    REQUIRE(std::string(doc["images"][0]["uri"].GetString()) == "asg_gltf_texbasisu_tex0.png");
    // 旁路文件按**各编码各自的序号**命名 ⇒ KTX2 侧两条依次是 `tex0.ktx2` / `tex1.ktx2`。
    REQUIRE(std::string(doc["images"][1]["uri"].GetString()) == "asg_gltf_texbasisu_tex0.ktx2");
    REQUIRE(std::string(doc["images"][2]["uri"].GetString()) == "asg_gltf_texbasisu_tex1.ktx2");

    // --- 纹理两条：核心 `source` 都是 PNG（**回退**），第二源指向各自的 KTX2 -----------------
    REQUIRE(doc["textures"].Size() == 2u);
    REQUIRE(doc["textures"][0]["source"].GetInt() == 0);
    REQUIRE(doc["textures"][0]["extensions"]["KHR_texture_basisu"]["source"].GetInt() == 1);
    REQUIRE(doc["textures"][1]["source"].GetInt() == 0);
    REQUIRE(doc["textures"][1]["extensions"]["KHR_texture_basisu"]["source"].GetInt() == 2);
    REQUIRE(!doc["textures"][0].HasMember("sampler"));

    // --- 带回退 ⇒ **只进 `extensionsUsed`**，绝不进 `extensionsRequired` -------------------
    // 与 WebP 同口径：写进 required 会让不认该扩展的加载器**必须拒绝整个文件**，而那正是"带 PNG
    // 回退"要防的唯一一件事（本写出器只产带回退形态，见 `gltf.cpp::build_texture`）。
    REQUIRE(doc.HasMember("extensionsUsed"));
    REQUIRE(doc["extensionsUsed"].Size() == 1u);
    REQUIRE(std::string(doc["extensionsUsed"][0].GetString()) == "KHR_texture_basisu");
    REQUIRE(!doc.HasMember("extensionsRequired"));

    // --- 旁路文件真落盘 + 两个 `.ktx2` 都是**真** KTX v2（12 字节标识）----------------------
    REQUIRE(std::filesystem::exists(png_path));
    REQUIRE(std::filesystem::exists(ktx2_path));
    REQUIRE(std::filesystem::exists(ktx2_path_b));
    static const std::uint8_t kKtx2Identifier[12] = {0xABu, 'K', 'T', 'X', ' ', '2',
                                                     '0',   0xBBu, '\r', '\n', 0x1Au, '\n'};
    for (const auto& ktx2_file : {ktx2_path, ktx2_path_b})
    {
        REQUIRE(std::filesystem::file_size(ktx2_file) > 0u);
        std::ifstream in(ktx2_file, std::ios::binary);
        REQUIRE(in.good());
        std::uint8_t magic[12] = {};
        in.read(reinterpret_cast<char*>(magic), 12);
        REQUIRE(std::memcmp(magic, kKtx2Identifier, 12) == 0);
    }

    // --- 往返（读侧判据）：KTX2 有损 ⇒ 尺寸 + **逐通道容差** -------------------------------
    // 读侧第二源**优先** ⇒ 这里读到的就是 UASTC 解出来的像素（同时也验证了读侧 basisu 分支）。
    const asg::ref_ptr<asg::Object> reread_object = asg::read_gltf(path.string());
    const asg::ref_ptr<asg::Group> reread = reread_object.cast<asg::Group>();
    REQUIRE(reread != nullptr);
    REQUIRE(reread->children().size() == 1u);
    const auto read_geometry = reread->children()[0].cast<asg::Geometry>();
    REQUIRE(read_geometry != nullptr);
    REQUIRE(read_geometry->material != nullptr);
    REQUIRE(read_geometry->material->base_color_image != nullptr);
    const asg::ref_ptr<asg::Data>& read_data = read_geometry->material->base_color_image->data;
    REQUIRE(read_data != nullptr);
    REQUIRE(read_geometry->material->base_color_image->width() == 4u);
    REQUIRE(read_geometry->material->base_color_image->height() == 4u);
    REQUIRE(read_geometry->material->base_color_image->format == 37u);
    const auto* read_bytes = static_cast<const std::uint8_t*>(read_data->data_pointer());
    REQUIRE(read_bytes != nullptr);
    for (std::size_t y = 0; y < 4u; ++y)
    {
        for (std::size_t x = 0; x < 4u; ++x)
        {
            const std::size_t i = y * 4u + x;
            const std::uint8_t expected[4] = {static_cast<std::uint8_t>(x * 60u),
                                              static_cast<std::uint8_t>(y * 60u), 128u, 255u};
            for (std::size_t c = 0; c < 4u; ++c)
            {
                INFO("y=" << y << " x=" << x << " c=" << c);
                const int delta = static_cast<int>(read_bytes[i * 4u + c]) - static_cast<int>(expected[c]);
                REQUIRE(delta >= -2);
                REQUIRE(delta <= 2);
            }
        }
    }

    cleanup(path);
    cleanup(bin_path);
    cleanup(png_path);
    cleanup(ktx2_path);
    cleanup(ktx2_path_b);
}

TEST_CASE("io/gltf.h 贴图编码：KHR_texture_basisu 读侧优先 / 坏字节回退 / 尺寸硬约束 / 默认档零扰动",
          "[io][gltf]")
{
    // 四条**可机器判定**的判据：
    //   ① 偏好：把**回退**（PNG）换成垃圾 ⇒ 结果不受影响 ⇔ 读的确实是 KTX2 第二源；
    //   ② 回退：把**第二源**（KTX2）换成垃圾 ⇒ 结果仍是**精确**像素 ⇔ 真的退回了核心 PNG；
    //   ③ 尺寸硬约束：宽高非 4 倍数 ⇒ 该档**自动退回只留 PNG**（不产 `.ktx2`、不带该扩展）；
    //   ④ 默认档：不开选项 ⇒ 产物与改动前**同形**（不产 `.ktx2`、不带该扩展）⇒ 零扰动。
    const auto path = temp_path("asg_gltf_texbasisu_rb.gltf");
    const auto bin_path = temp_path("asg_gltf_texbasisu_rb.bin");
    const auto png_path = temp_path("asg_gltf_texbasisu_rb_tex0.png");
    const auto ktx2_path = temp_path("asg_gltf_texbasisu_rb_tex0.ktx2");
    // ⚠️ 这里必须用**无条件 `remove`**、不能用 `cleanup`：外部门禁跑本用例时会设
    // `ASG_TEST_OUTPUT_DIR`（保留产物给校验器）⇒ `cleanup` 退化为**空操作**，于是同一 TEST_CASE
    // 里**前一个 SECTION** 写的 `.ktx2` 会留在磁盘上 ⇒ "本档不产 `.ktx2`"那条断言被**残留文件**
    // 打脸（实测踩到：门禁里 12 条全红、同样代码手动跑却全绿 —— 差别就只在这个环境变量）。
    for (const auto& stale : {path, bin_path, png_path, ktx2_path})
    {
        std::filesystem::remove(stale);
    }

    // 4×4 图（合法档）与 2×2 图（**非法**档：2 不是 4 的倍数）各备一份。
    // 填充与上面那个用例**同一图样**（R = x*60 / G = y*60 / B = 128 / A = 255）⇒ 容差沿用实测值。
    const auto make_image = [](std::uint32_t width, std::uint32_t height) {
        auto pixels = asg::UBVec4Array2D::create(width, height);
        auto* bytes = reinterpret_cast<std::uint8_t*>(pixels->data());
        for (std::uint32_t y = 0; y < height; ++y)
        {
            for (std::uint32_t x = 0; x < width; ++x)
            {
                const std::size_t i = static_cast<std::size_t>(y) * width + x;
                bytes[i * 4u + 0] = static_cast<std::uint8_t>(x * 60u);
                bytes[i * 4u + 1] = static_cast<std::uint8_t>(y * 60u);
                bytes[i * 4u + 2] = 128u;
                bytes[i * 4u + 3] = 255u;
            }
        }
        pixels->properties.format = 37u;
        return asg::Image::create(pixels);
    };
    const auto make_root = [](const asg::ref_ptr<asg::Image>& image) {
        auto material = asg::Material::create();
        material->base_color_image = image;
        auto box = asg::create_box();
        box->material = material;
        auto root = asg::Group::create();
        root->add_child(box);
        return root;
    };

    const auto overwrite_with_garbage = [](const std::filesystem::path& file) {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        REQUIRE(out.good());
        out << "this is definitely not a valid image payload";
    };
    // `tolerant = false`：期望**精确**像素（走 PNG 回退时成立）；`true`：容差（走 UASTC 时成立）。
    const auto check_pixels = [](const std::filesystem::path& file, bool tolerant) {
        const asg::ref_ptr<asg::Object> object = asg::read_gltf(file.string());
        const asg::ref_ptr<asg::Group> group = object.cast<asg::Group>();
        REQUIRE(group != nullptr);
        REQUIRE(group->children().size() == 1u);
        const auto geometry = group->children()[0].cast<asg::Geometry>();
        REQUIRE(geometry != nullptr);
        REQUIRE(geometry->material != nullptr);
        REQUIRE(geometry->material->base_color_image != nullptr);
        const asg::ref_ptr<asg::Data>& data = geometry->material->base_color_image->data;
        REQUIRE(data != nullptr);
        REQUIRE(geometry->material->base_color_image->width() == 4u);
        REQUIRE(geometry->material->base_color_image->height() == 4u);
        const auto* bytes = static_cast<const std::uint8_t*>(data->data_pointer());
        REQUIRE(bytes != nullptr);
        for (std::uint32_t y = 0; y < 4u; ++y)
        {
            for (std::uint32_t x = 0; x < 4u; ++x)
            {
                const std::size_t i = static_cast<std::size_t>(y) * 4u + x;
                const int limit = tolerant ? 2 : 0; // 容差实测值 1（见上面用例），留到 2 的余量
                const int red = static_cast<int>(bytes[i * 4u + 0]) - static_cast<int>(x * 60u);
                const int green = static_cast<int>(bytes[i * 4u + 1]) - static_cast<int>(y * 60u);
                const int blue = static_cast<int>(bytes[i * 4u + 2]) - 128;
                INFO("y=" << y << " x=" << x);
                REQUIRE(red >= -limit);
                REQUIRE(red <= limit);
                REQUIRE(green >= -limit);
                REQUIRE(green <= limit);
                REQUIRE(blue >= -limit);
                REQUIRE(blue <= limit);
                REQUIRE(bytes[i * 4u + 3] == 255u);
            }
        }
    };

    asg::GltfWriteOptions ktx2_options;
    ktx2_options.image_codec = asg::GltfImageCodec::Ktx2;

    SECTION("默认档（不设 image_codec）= 零扰动")
    {
        REQUIRE(asg::write_gltf(make_root(make_image(4u, 4u)), path.string()));
        const auto doc = parse_file(path);
        REQUIRE(doc["images"].Size() == 1u); // 只 PNG 一条
        REQUIRE(!doc["textures"][0].HasMember("extensions"));
        REQUIRE(!doc.HasMember("extensionsUsed"));
        REQUIRE(!std::filesystem::exists(ktx2_path)); // 不产旁路 `.ktx2`
    }

    SECTION("读侧偏好：回退被破坏 ⇒ 结果不变（证明确实读了 KTX2 第二源）")
    {
        REQUIRE(asg::write_gltf(make_root(make_image(4u, 4u)), path.string(), ktx2_options));
        REQUIRE(std::filesystem::exists(ktx2_path));
        overwrite_with_garbage(png_path);
        check_pixels(path, /*tolerant=*/true); // PNG 已坏 ⇒ 只能来自 UASTC 解码
    }

    SECTION("读侧回退：第二源被破坏 ⇒ 退回核心 PNG（不丢贴图，且像素精确）")
    {
        REQUIRE(asg::write_gltf(make_root(make_image(4u, 4u)), path.string(), ktx2_options));
        REQUIRE(std::filesystem::exists(ktx2_path));
        overwrite_with_garbage(ktx2_path);
        // 若无回退逻辑 ⇒ KTX2 解码失败会让该贴图整体为空 ⇒ 这里必然 REQUIRE 失败。
        check_pixels(path, /*tolerant=*/false);
    }

    SECTION("尺寸硬约束：宽高非 4 倍数 ⇒ fail-closed，只留 PNG 回退")
    {
        // 实测（2026-10-13）：libktx **编得出** 2×2 的 KTX2，但按扩展规则校验的读器读回即拒
        // ⇒ 写侧必须自己拦，绝不产"写得出、合规读器读不进"的非法文件。
        REQUIRE(asg::write_gltf(make_root(make_image(2u, 2u)), path.string(), ktx2_options));
        const auto doc = parse_file(path);
        REQUIRE(doc["images"].Size() == 1u);                       // 只剩 PNG
        REQUIRE(!doc["textures"][0].HasMember("extensions"));       // 无第二源
        REQUIRE(!doc.HasMember("extensionsUsed"));                  // 也没声明该扩展
        REQUIRE(!std::filesystem::exists(ktx2_path));
    }

    cleanup(path);
    cleanup(bin_path);
    cleanup(png_path);
    cleanup(ktx2_path);
}

TEST_CASE("io/gltf.h 灯：KHR_lights_punctual（资源 + 节点 TRS + extensionsUsed）+ 往返", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_lights.gltf");
    const auto bin_path = temp_path("asg_gltf_lights.bin");
    std::filesystem::remove(path);
    std::filesystem::remove(bin_path);

    // 场景：MatrixTransform → Group → [几何 + 平行光 + 点光 + 聚光 + 环境光 + 嵌套变换[第二盏平行光]]
    // ⇒ 节点先序：0=transform 1=group 2=几何 3=平行光 4=点光 5=聚光 6=嵌套 7=第二盏平行光
    //   （环境光**无落点** ⇒ 跳过 ⇒ 不占节点索引、不产资源）
    auto transform = asg::MatrixTransform::create();
    reinterpret_cast<float*>(&transform->matrix)[12] = 4.0f;
    auto group = asg::Group::create();

    auto sun = asg::DirectionalLight::create();
    sun->color = asg::vec3(1.0f, 0.9f, 0.8f);
    sun->intensity = 2.0f;
    sun->direction = asg::normalize(asg::vec3(-0.5f, -1.0f, -0.25f));

    auto lamp = asg::PointLight::create();
    lamp->color = asg::vec3(0.2f, 0.4f, 1.0f);
    lamp->intensity = 3.0f;
    lamp->position = asg::vec3(1.5f, 2.5f, -3.5f);

    auto spot = asg::SpotLight::create();
    spot->intensity = 1.25f;
    spot->position = asg::vec3(0.0f, 4.0f, 0.0f);
    spot->direction = asg::vec3(0.0f, -1.0f, 0.0f);
    spot->inner_angle = 0.3f;
    spot->outer_angle = 0.6f;

    auto ambient = asg::AmbientLight::create(); // `KHR_lights_punctual` 无环境光类型 ⇒ 跳过 + warn

    auto nested = asg::MatrixTransform::create();
    // ⚠️ 用**非单位**变换：恒等矩阵写出器不写（`is_identity` 门）⇒ 读回会退化成普通 `Group`
    //    （这是既有约定：契约里 `matrix` 缺省即恒等）。
    reinterpret_cast<float*>(&nested->matrix)[12] = -2.0f;
    auto sun2 = asg::DirectionalLight::create(); // 与 sun **同参数** ⇒ 灯资源应去重（位置/朝向属节点）
    sun2->color = sun->color;
    sun2->intensity = sun->intensity;
    sun2->direction = sun->direction;
    nested->add_child(sun2);

    group->add_child(asg::create_box());
    group->add_child(sun);
    group->add_child(lamp);
    group->add_child(spot);
    group->add_child(ambient);
    group->add_child(nested);
    transform->add_child(group);

    asg::GltfWriteOptions options; // 默认 `{Compat, External}`
    REQUIRE(asg::write_gltf(transform, path.string(), options));

    const auto doc = parse_file(path);

    // --- 扩展声明 -----------------------------------------------------------
    // 用到扩展 ⇒ `extensionsUsed` **必须**声明（实测：缺声明 ⇒ 官方校验器报 2 个 error）
    REQUIRE(doc.HasMember("extensionsUsed"));
    REQUIRE(doc["extensionsUsed"].Size() == 1u);
    REQUIRE(std::string(doc["extensionsUsed"][0].GetString()) == "KHR_lights_punctual");
    // ⚠️ 灯是"可忽略扩展" ⇒ **不**进 `extensionsRequired`（否则不支持它的 viewer 必须拒绝整个文件）
    REQUIRE_FALSE(doc.HasMember("extensionsRequired"));
    // 灯资源落在**根级扩展对象**里（不是根级 `lights` 键 —— 实测形态如此）
    REQUIRE_FALSE(doc.HasMember("lights"));
    REQUIRE(doc.HasMember("extensions"));
    REQUIRE(doc["extensions"].HasMember("KHR_lights_punctual"));
    const rapidjson::Value& lights = doc["extensions"]["KHR_lights_punctual"]["lights"];
    REQUIRE(lights.IsArray());
    REQUIRE(lights.Size() == 3u); // 环境光无落点 + 第二盏平行光去重 ⇒ 恰好 3 条资源
    REQUIRE(lights[0].IsObject());
    REQUIRE(std::string(lights[0]["type"].GetString()) == "directional");
    // ⚠️ 比较基准写 `0.9f`（**float** 字面量）：仓库里 `color` 是 float，落盘时 double(0.9f)
    //    = 0.899999976158142089 ≠ double(0.9) ⇒ 用 double 字面量会假红。
    REQUIRE(lights[0]["color"][0].GetDouble() == 1.0f);
    REQUIRE(lights[0]["color"][1].GetDouble() == 0.9f);
    REQUIRE(lights[0]["color"][2].GetDouble() == 0.8f);
    REQUIRE(lights[0]["intensity"].GetDouble() == 2.0f);
    REQUIRE(std::string(lights[1]["type"].GetString()) == "point");
    REQUIRE(std::string(lights[2]["type"].GetString()) == "spot");
    // 锥角就是**半角**（与 `SpotLight::inner_angle` / `outer_angle` 同语义 ⇒ 无换算）
    REQUIRE(lights[2]["spot"]["innerConeAngle"].GetDouble() == 0.3f);
    REQUIRE(lights[2]["spot"]["outerConeAngle"].GetDouble() == 0.6f);

    // --- 节点侧：扩展引用 + 由灯参数反解的 TRS ---------------------------------
    REQUIRE(doc["nodes"].Size() == 8u); // 环境光不占索引
    auto light_ref = [&doc](rapidjson::SizeType index) -> unsigned {
        const rapidjson::Value& node = doc["nodes"][index];
        if (!node.HasMember("extensions"))
        {
            return 999u;
        }
        const rapidjson::Value& extensions = node["extensions"];
        if (!extensions.HasMember("KHR_lights_punctual"))
        {
            return 999u;
        }
        const rapidjson::Value& extension = extensions["KHR_lights_punctual"];
        return extension.HasMember("light") && extension["light"].IsUint() ? extension["light"].GetUint()
                                                                          : 999u;
    };
    REQUIRE(light_ref(3) == 0u); // 平行光 ⇒ 资源 0
    REQUIRE(light_ref(4) == 1u); // 点光
    REQUIRE(light_ref(5) == 2u); // 聚光
    REQUIRE(light_ref(7) == 0u); // 第二盏平行光 ⇒ **同一条资源**（去重：位置/朝向属节点）

    // 平行光：无位置 ⇒ **只出 `rotation`**（本地 −Z → 方向），且是**单位**四元数
    REQUIRE_FALSE(doc["nodes"][3].HasMember("translation"));
    REQUIRE(doc["nodes"][3].HasMember("rotation"));
    REQUIRE(doc["nodes"][3]["rotation"].Size() == 4u);
    double norm = 0.0;
    for (rapidjson::SizeType c = 0; c < 4u; ++c)
    {
        const double q = doc["nodes"][3]["rotation"][c].GetDouble();
        norm += q * q;
    }
    // 容差按 **float** 定（四元数分量是 float ⇒ 单位性只在 float 精度内成立；实测偏差 ~3e-9）
    REQUIRE(std::abs(std::sqrt(norm) - 1.0) < 1e-6);

    // 点光：位置 ⇒ `translation`；**无** `rotation`（点光没有朝向）
    REQUIRE(doc["nodes"][4].HasMember("translation"));
    REQUIRE_FALSE(doc["nodes"][4].HasMember("rotation"));
    REQUIRE(doc["nodes"][4]["translation"][0].GetDouble() == 1.5);
    REQUIRE(doc["nodes"][4]["translation"][1].GetDouble() == 2.5);
    REQUIRE(doc["nodes"][4]["translation"][2].GetDouble() == -3.5);

    // 聚光：位置 + 朝向都要
    REQUIRE(doc["nodes"][5].HasMember("translation"));
    REQUIRE(doc["nodes"][5].HasMember("rotation"));
    REQUIRE(doc["nodes"][5]["translation"][1].GetDouble() == 4.0);

    // --- 读回（往返）--------------------------------------------------------
    const auto reread = asg::read_gltf(path.string());
    REQUIRE(reread != nullptr);
    const auto root = reread.cast<asg::MatrixTransform>();
    REQUIRE(root != nullptr);
    REQUIRE(root->children().size() == 1u);
    const auto read_group = root->children()[0].cast<asg::Group>();
    REQUIRE(read_group != nullptr);
    // 环境光未写出 ⇒ 读回少一个子节点（几何 + 3 灯 + 嵌套 = 5）
    REQUIRE(read_group->children().size() == 5u);
    REQUIRE(read_group->children()[0].cast<asg::Geometry>() != nullptr);

    const auto read_sun = read_group->children()[1].cast<asg::DirectionalLight>();
    REQUIRE(read_sun != nullptr);
    REQUIRE(read_sun->color.x == 1.0f);
    REQUIRE(read_sun->color.y == 0.9f);
    REQUIRE(read_sun->color.z == 0.8f);
    REQUIRE(read_sun->intensity == 2.0f);
    // 方向经"方向 ⇄ 节点旋转"双程 ⇒ 按**浮点容差**比较（旋转构造必然引入舍入）
    REQUIRE(std::abs(read_sun->direction.x - sun->direction.x) < 1e-6f);
    REQUIRE(std::abs(read_sun->direction.y - sun->direction.y) < 1e-6f);
    REQUIRE(std::abs(read_sun->direction.z - sun->direction.z) < 1e-6f);

    // 点光：位置只走 `translation`（double 数组）⇒ **精确**往返 ⇒ 可直接用 `compare`
    const auto read_lamp = read_group->children()[2].cast<asg::PointLight>();
    REQUIRE(read_lamp != nullptr);
    REQUIRE(read_lamp->compare(*lamp) == 0);

    const auto read_spot = read_group->children()[3].cast<asg::SpotLight>();
    REQUIRE(read_spot != nullptr);
    REQUIRE(read_spot->inner_angle == 0.3f);
    REQUIRE(read_spot->outer_angle == 0.6f);
    REQUIRE(read_spot->position.y == 4.0f);
    REQUIRE(std::abs(read_spot->direction.y + 1.0f) < 1e-6f);
    REQUIRE(std::abs(read_spot->direction.x) < 1e-6f);
    REQUIRE(std::abs(read_spot->direction.z) < 1e-6f);

    const auto read_nested = read_group->children()[4].cast<asg::MatrixTransform>();
    REQUIRE(read_nested != nullptr);
    REQUIRE(read_nested->children().size() == 1u);
    const auto read_sun2 = read_nested->children()[0].cast<asg::DirectionalLight>();
    REQUIRE(read_sun2 != nullptr);
    REQUIRE(read_sun2->intensity == 2.0f);

    // --- fail-closed：`extensionsRequired` 含不支持的扩展 ⇒ **拒绝读取**（规范语义）----
    // ⚠️ 反面例子**不能选已支持的扩展**：`KHR_materials_clearcoat` 于 2026-11-05 进了白名单
    //    （v8 主线二），此前的用例正是用它 ⇒ 已改成仍未实现的 `KHR_materials_transmission`。
    //    **换例子时先确认它不在 `kSupportedExtensions` 里**（否则同样会静默变成恒假）。
    const auto required_path = temp_path("asg_gltf_required.gltf");
    {
        std::ofstream out(required_path, std::ios::binary | std::ios::trunc);
        REQUIRE(out.good());
        out << R"({"asset":{"version":"2.0"},)"
               R"("extensionsUsed":["KHR_materials_transmission"],)"
               R"("extensionsRequired":["KHR_materials_transmission"],)"
               R"("scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"Empty"}]})";
    }
    REQUIRE(asg::read_gltf(required_path.string()) == nullptr);
    cleanup(required_path);

    // --- 白名单（2026-10-13 素材库兼容性审计后补齐的几何侧扩展）：语义读侧**已实现** ⇒ 声明进
    //     `extensionsRequired` 不得再被拒。逐个断言，防将来再出现"实现了却漏登记"：
    //       KHR_mesh_quantization       —— 量化 accessor ⇒ 反量化（ShaderBall.glb 曾被误拒）
    //       KHR_draco_mesh_compression  —— 属性 / 拓扑在 Draco 流里（duck.glb 等 15 个曾被误拒）
    //       EXT_meshopt_compression     —— 视图字节整体压缩（coffeemat.glb 等曾被误拒）
    //     ⚠️ 本用例只验"声明本身不再触发拒绝"。**解码正确性**由真资产取证承担（`.ai_scratch`
    //     的 P1 专项脚本：duck / ferrari / gears / tennyson-bust 等实测读出合理 AABB）；
    //     合成一条 Draco 流需要编码器，不适合塞进单元测试。
    const char* const newly_supported_extensions[] = {"KHR_mesh_quantization",
                                                      "KHR_draco_mesh_compression",
                                                      "EXT_meshopt_compression",
                                                      "KHR_materials_unlit",
                                                      "KHR_texture_transform",
                                                      "KHR_materials_sheen"};
    for (const char* const extension : newly_supported_extensions)
    {
        // `temp_path` 只吃 `const char*` ⇒ 具名 `std::string` 保活后取 `c_str()`（不能传临时对象）
        const std::string file_name = std::string("asg_gltf_supported_") + extension + ".gltf";
        const auto path = temp_path(file_name.c_str());
        {
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            REQUIRE(out.good());
            out << R"({"asset":{"version":"2.0"},)"
                   R"("extensionsUsed":[")"
                << extension << R"("],)"
                   R"("extensionsRequired":[")"
                << extension << R"("],)"
                   R"("scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"Empty"}]})";
        }
        REQUIRE(asg::read_gltf(path.string()) != nullptr);
        cleanup(path);
    }

    // 对照：同文件**只**在 `extensionsUsed` 里出现（非必需）⇒ 可读（几何照读、扩展语义丢失 + warn）
    const auto used_path = temp_path("asg_gltf_used_only.gltf");
    {
        std::ofstream out(used_path, std::ios::binary | std::ios::trunc);
        REQUIRE(out.good());
        out << R"({"asset":{"version":"2.0"},)"
               R"("extensionsUsed":["KHR_materials_clearcoat"],)"
               R"("scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"Empty"}]})";
    }
    REQUIRE(asg::read_gltf(used_path.string()) != nullptr);
    cleanup(used_path);

    cleanup(path);
    cleanup(bin_path);
}

TEST_CASE("io/gltf.h {Compat,Embedded}：Data URI 自足单文件（无旁路 .bin）+ 确定性 + 往返", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_embedded.gltf");
    const auto bin_path = temp_path("asg_gltf_embedded.bin");

    auto transform = asg::MatrixTransform::create();
    reinterpret_cast<float*>(&transform->matrix)[12] = 4.0f;
    auto group = asg::Group::create();
    auto geometry = asg::create_box();
    auto material = asg::Material::create();
    material->metallic_factor = 0.75f;
    material->roughness_factor = 0.125f;
    geometry->material = material;
    group->add_child(geometry);
    transform->add_child(group);

    asg::GltfWriteOptions options;
    options.container = asg::GltfContainer::Embedded;
    REQUIRE(asg::write_gltf(transform, path.string(), options));

    // **不产旁路 `.bin`** —— 单文件自足正是 Embedded 的意义
    REQUIRE_FALSE(std::filesystem::exists(bin_path));

    const auto doc = parse_file(path);
    REQUIRE(doc.HasMember("buffers"));
    REQUIRE(doc["buffers"].Size() == 1u);
    const rapidjson::Value& buffer = doc["buffers"][0];
    REQUIRE(buffer.HasMember("uri"));
    REQUIRE(buffer["uri"].IsString());
    const std::string uri = buffer["uri"].GetString();
    const std::string prefix = "data:application/octet-stream;base64,";
    REQUIRE(uri.rfind(prefix, 0) == 0); // Data URI（媒体类型实测两种都可 ⇒ 取规范推荐写法）
    // 编码侧自洽：载荷字符数 = 4·ceil(byteLength/3)（实测：`byteLength` 必须等于**解码**字节数，
    // 否则官方校验器 1 error ⇒ 这里先钉编码侧，解码侧由往返与门禁覆盖）
    const std::uint64_t byte_length = buffer["byteLength"].GetUint64();
    REQUIRE(byte_length > 0u);
    REQUIRE(byte_length % 4u == 0u); // 载荷 4 字节对齐（既有约定）
    REQUIRE(uri.size() - prefix.size() == 4u * ((byte_length + 2u) / 3u));

    // 确定性：同场景两次导出**逐字节一致**
    const std::vector<std::uint8_t> bytes = read_bytes(path);
    REQUIRE(asg::write_gltf(transform, path.string(), options));
    REQUIRE(read_bytes(path) == bytes);
    REQUIRE_FALSE(std::filesystem::exists(bin_path));

    // 往返：读回（Data URI 解码）⇒ 结构一致 + 同路径重写逐字节一致
    const auto reread = asg::read_gltf(path.string());
    REQUIRE(reread != nullptr);
    const auto root = reread.cast<asg::MatrixTransform>();
    REQUIRE(root != nullptr);
    const auto read_group = root->children()[0].cast<asg::Group>();
    REQUIRE(read_group != nullptr);
    const auto read_geometry = read_group->children()[0].cast<asg::Geometry>();
    REQUIRE(read_geometry != nullptr);
    REQUIRE(read_geometry->compare(*geometry) == 0);
    REQUIRE(asg::write_gltf(reread, path.string(), options));
    REQUIRE(read_bytes(path) == bytes);

    // 档 × 容器**正交**：`{Native, Embedded}` 同样落盘 + 读回（2.1 无第三方校验器 ⇒ 判据 = 自身往返）
    asg::GltfWriteOptions native;
    native.profile = asg::GltfProfile::Native;
    native.container = asg::GltfContainer::Embedded;
    const auto native_path = temp_path("asg_gltf_native_embedded.gltf");
    REQUIRE(asg::write_gltf(transform, native_path.string(), native));
    REQUIRE(asg::read_gltf(native_path.string()) != nullptr);
    cleanup(native_path);

    cleanup(path);
}

TEST_CASE("io/gltf.h 相机：`cameras[]` 投影反解 + 节点位姿（含祖先变换）+ 往返", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_camera.gltf");
    const auto bin_path = temp_path("asg_gltf_camera.bin");

    // 场景：MatrixTransform(平移 4) → Group → [几何, 相机]
    // ⚠️ 相机刻意挂在**变换之下**：引擎的视图矩阵是**世界空间**的、而 glTF 节点矩阵要的是**局部**的
    // ⇒ 写出器必须除去祖先变换（否则祖先被施加两次 = 静默错位）。
    auto transform = asg::MatrixTransform::create();
    reinterpret_cast<float*>(&transform->matrix)[12] = 4.0f;
    auto group = asg::Group::create();

    auto camera = asg::Camera::create();
    camera->set_perspective(0.9f, 1.5f, 0.1f, 100.0f);
    camera->set_look_at(asg::vec3(2.0f, 3.0f, 4.0f), asg::vec3(0.0f, 1.0f, 0.0f), asg::vec3(0.0f, 1.0f, 0.0f));

    group->add_child(asg::create_box());
    group->add_child(camera);
    transform->add_child(group);

    asg::GltfWriteOptions options;
    REQUIRE(asg::write_gltf(transform, path.string(), options));

    const auto doc = parse_file(path);
    REQUIRE(doc.HasMember("cameras"));
    REQUIRE(doc["cameras"].Size() == 1u);
    const rapidjson::Value& entry = doc["cameras"][0];
    REQUIRE(std::string(entry["type"].GetString()) == "perspective");
    const rapidjson::Value& p = entry["perspective"];
    // 反解出的四个参数应回到 `set_perspective` 的**输入**（float 精度内）
    REQUIRE(std::abs(p["yfov"].GetDouble() - 0.9f) < 1e-5);
    REQUIRE(std::abs(p["aspectRatio"].GetDouble() - 1.5f) < 1e-5);
    REQUIRE(std::abs(p["znear"].GetDouble() - 0.1f) < 1e-4);
    REQUIRE(std::abs(p["zfar"].GetDouble() - 100.0f) < 1e-2);
    // glTF 取值域（`znear` > 0、`zfar` > `znear`、`yfov`/`aspectRatio` > 0）
    REQUIRE(p["znear"].GetDouble() > 0.0);
    REQUIRE(p["zfar"].GetDouble() > p["znear"].GetDouble());
    REQUIRE(p["yfov"].GetDouble() > 0.0);
    REQUIRE(p["aspectRatio"].GetDouble() > 0.0);

    // 节点：先序 0=transform 1=group 2=几何 3=相机
    REQUIRE(doc["nodes"].Size() == 4u);
    REQUIRE(doc["nodes"][3]["camera"].GetUint() == 0u);
    REQUIRE(doc["nodes"][3].HasMember("matrix"));

    // **语义核对**（这一步才是真判据）：文件里 [祖先变换] × [相机局部矩阵] 必须等于
    // `inverse(视图矩阵)` —— 即"相机在世界里的位姿"（glTF 相机看本地 −Z）
    asg::mat4 file_local;
    for (int i = 0; i < 16; ++i)
    {
        reinterpret_cast<float*>(&file_local)[i] =
            static_cast<float>(doc["nodes"][3]["matrix"][i].GetDouble());
    }
    const asg::mat4 file_world = transform->matrix * file_local;
    const asg::mat4 expected_world = inverse(camera->view_transform());
    for (int i = 0; i < 16; ++i)
    {
        INFO("相机世界矩阵元素 " << i);
        REQUIRE(std::abs(reinterpret_cast<const float*>(&file_world)[i]
                         - reinterpret_cast<const float*>(&expected_world)[i]) < 1e-5f);
    }

    // --- 读回：投影矩阵与视图矩阵都要回到原值（float 精度内）------------------
    const auto reread = asg::read_gltf(path.string());
    REQUIRE(reread != nullptr);
    const auto root = reread.cast<asg::MatrixTransform>();
    REQUIRE(root != nullptr);
    const auto read_group = root->children()[0].cast<asg::Group>();
    REQUIRE(read_group != nullptr);
    REQUIRE(read_group->children().size() == 2u);
    const auto read_camera = read_group->children()[1].cast<asg::Camera>();
    REQUIRE(read_camera != nullptr);
    for (int i = 0; i < 16; ++i)
    {
        INFO("投影矩阵元素 " << i);
        REQUIRE(std::abs(reinterpret_cast<const float*>(&read_camera->projection_matrix())[i]
                         - reinterpret_cast<const float*>(&camera->projection_matrix())[i]) < 1e-5f);
    }
    const asg::mat4 read_view = read_camera->view_transform();
    const asg::mat4 view = camera->view_transform();
    for (int i = 0; i < 16; ++i)
    {
        INFO("视图矩阵元素 " << i);
        REQUIRE(std::abs(reinterpret_cast<const float*>(&read_view)[i]
                         - reinterpret_cast<const float*>(&view)[i]) < 1e-5f);
    }

    // 确定性：**同一场景**两次导出逐字节一致（相机参数由矩阵反解 ⇒ 只有同源输入才谈得上逐字节）
    const std::vector<std::uint8_t> bytes = read_bytes(path);
    REQUIRE(asg::write_gltf(transform, path.string(), options));
    REQUIRE(read_bytes(path) == bytes);

    // 往返**闭环**：把读回的结果再写出、再读一次 ⇒ 投影与视图矩阵仍在容差内。
    // ⚠️ 这里**不**主张逐字节一致：投影参数是**反解**来的（`tan/atan` + 矩阵求逆），末位漂移是
    //    float 的本性、不是往返缺陷 —— 判据只能是"数值等价"；"同一场景重写逐字节一致"已由上行守住。
    REQUIRE(asg::write_gltf(reread, path.string(), options));
    const auto reread2 = asg::read_gltf(path.string());
    REQUIRE(reread2 != nullptr);
    const auto root2 = reread2.cast<asg::MatrixTransform>();
    REQUIRE(root2 != nullptr);
    const auto group2 = root2->children()[0].cast<asg::Group>();
    REQUIRE(group2 != nullptr);
    const auto camera2 = group2->children()[1].cast<asg::Camera>();
    REQUIRE(camera2 != nullptr);
    for (int i = 0; i < 16; ++i)
    {
        INFO("投影矩阵（二代）元素 " << i);
        REQUIRE(std::abs(reinterpret_cast<const float*>(&camera2->projection_matrix())[i]
                         - reinterpret_cast<const float*>(&camera->projection_matrix())[i]) < 1e-5f);
    }
    const asg::mat4 view2 = camera2->view_transform();
    for (int i = 0; i < 16; ++i)
    {
        INFO("视图矩阵（二代）元素 " << i);
        REQUIRE(std::abs(reinterpret_cast<const float*>(&view2)[i]
                         - reinterpret_cast<const float*>(&view)[i]) < 1e-5f);
    }

    // --- fail-closed：偏心投影（glTF 相机表达不了）⇒ 该相机跳过（不产"看着对"的错相机）--------
    auto off_center = asg::Camera::create();
    off_center->set_projection_matrix(asg::perspective(-0.1f, 1.1f, -0.5f, 0.5f, 0.1f, 100.0f));
    auto scene2 = asg::Group::create();
    scene2->add_child(off_center);
    REQUIRE(asg::write_gltf(scene2, temp_path("asg_gltf_offcenter.gltf").string(), options));
    const auto off_doc = parse_file(temp_path("asg_gltf_offcenter.gltf"));
    REQUIRE_FALSE(off_doc.HasMember("cameras")); // 相机被跳过 ⇒ 不产 `cameras[]`
    cleanup(temp_path("asg_gltf_offcenter.gltf"));
    cleanup(temp_path("asg_gltf_offcenter.bin"));

    cleanup(path);
    cleanup(bin_path);
}

TEST_CASE("io/gltf.h 自身往返（GLB）：读回一致 + 同路径重写逐字节一致", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_rt.glb");
    std::filesystem::remove(path);

    auto group = asg::Group::create();
    auto geometry = asg::create_box();
    auto material = asg::Material::create();
    material->double_sided = true;
    REQUIRE(material->get_or_create_metadata()->add_entry("kind", "glb-round-trip"));
    geometry->material = material;
    group->add_child(geometry);

    asg::GltfWriteOptions options;
    options.container = asg::GltfContainer::Binary;
    REQUIRE(asg::write_gltf(group, path.string(), options));
    const std::vector<std::uint8_t> bytes = read_bytes(path);

    const auto reread = asg::read_gltf(path.string());
    REQUIRE(reread != nullptr);
    const auto read_group = reread.cast<asg::Group>();
    REQUIRE(read_group != nullptr);
    REQUIRE(read_group->children().size() == 1u);
    const auto read_geometry = read_group->children()[0].cast<asg::Geometry>();
    REQUIRE(read_geometry != nullptr);
    REQUIRE(read_geometry->compare(*geometry) == 0); // GLB 的 BIN chunk 载荷读回一致
    REQUIRE(read_geometry->material != nullptr);
    REQUIRE(read_geometry->material->metadata() != nullptr);
    REQUIRE(read_geometry->material->metadata()->compare(*material->metadata()) == 0);

    REQUIRE(asg::write_gltf(reread, path.string(), options));
    REQUIRE(read_bytes(path) == bytes);

    cleanup(path);
}

// ---------------------------------------------------------------------------
// 节点可见性（`KHR_node_visibility`，v5 C42/C43 的落盘面）
//
// 映射：asg `Node::mask` **不含 `mask_visible` 位** ⇔ 写 `visible: false`；`true` 是规范
// 默认值 ⇒ **不写**。语义两侧同义：`false` 隐藏该节点**及其整棵子树**（子树自己的 `true`
// 不会翻回来，与 asg 的递归前剪枝一致）。
//
// 覆盖：
//   ① 扩展声明：用到 ⇒ `extensionsUsed` 必须含它（**缺声明官方校验器报 2 个 error**）；
//      ⚠️ **不进** `extensionsRequired`（写了会让"不认识该扩展的 viewer 必须拒绝整个文件"）；
//   ② 只有隐藏节点带扩展，且**默认值 `visible: true` 不出现**在产物里；
//   ③ 写出 → 读回：`visible: false` ⇒ 掩码清位；可见节点保持 `mask_all`；
//      隐藏组**之下的几何**仍全可见（隐藏由**祖先剪枝**实现，不靠子树各自标位）；
//   ④ 确定性：同一场景两次导出**逐字节一致**（`extensionsUsed` 的成员顺序固定）；
//   ⑤ 外部文件（只读侧，手写 JSON）：显式 `visible: true` **不改**掩码、`false` 清位。
//
// 产物 `asg_gltf_visibility.gltf` 由 CTest 的 `gltf_external_validate_visibility` 交给
// **官方 Khronos glTF-Validator** 判卷（第三方判据；见 tests/CMakeLists.txt）。
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf.h 节点可见性：KHR_node_visibility（默认值不写 + extensionsUsed + 往返）", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_visibility.gltf");
    const auto bin_path = temp_path("asg_gltf_visibility.bin");
    std::filesystem::remove(path);
    std::filesystem::remove(bin_path);

    // 场景先序：0=root 1=隐藏组（清掉 `mask_visible`）2=其几何 3=可见组 4=其几何
    auto hidden = asg::Group::create();
    hidden->set_mask(asg::mask_all & ~asg::mask_visible);
    hidden->add_child(asg::create_box());

    auto visible = asg::Group::create();
    visible->add_child(asg::create_box());

    auto root = asg::Group::create();
    root->add_child(hidden);
    root->add_child(visible);

    asg::GltfWriteOptions options; // 默认 `{Compat, External}`
    REQUIRE(asg::write_gltf(root, path.string(), options));

    const auto doc = parse_file(path);

    // --- ① 扩展声明 ---------------------------------------------------------
    REQUIRE(doc.HasMember("extensionsUsed"));
    REQUIRE(doc["extensionsUsed"].Size() == 1u);
    const std::string used_name = doc["extensionsUsed"][0].GetString();
    REQUIRE(used_name == "KHR_node_visibility");
    // 可忽略扩展 ⇒ 不写 `extensionsRequired`
    REQUIRE_FALSE(doc.HasMember("extensionsRequired"));

    // --- ② 只有隐藏节点带扩展；默认值 `true` 不写 ----------------------------
    REQUIRE(doc["nodes"].Size() == 5u);
    REQUIRE(doc["nodes"][1].HasMember("extensions"));
    REQUIRE(doc["nodes"][1]["extensions"].HasMember("KHR_node_visibility"));
    const rapidjson::Value& vis = doc["nodes"][1]["extensions"]["KHR_node_visibility"];
    REQUIRE(vis.IsObject());
    REQUIRE(vis.HasMember("visible"));
    REQUIRE(vis["visible"].IsBool());
    REQUIRE(vis["visible"].GetBool() == false);

    for (const rapidjson::SizeType i : {0u, 2u, 3u, 4u})
    {
        const bool has_visibility = doc["nodes"][i].HasMember("extensions")
                                    && doc["nodes"][i]["extensions"].HasMember("KHR_node_visibility");
        REQUIRE_FALSE(has_visibility); // 可见节点**不写**（规范默认值）
    }

    // --- ③ 往返：可见位读回 -------------------------------------------------
    const auto reread = asg::read_gltf(path.string()).cast<asg::Group>();
    REQUIRE(reread != nullptr);
    REQUIRE(reread->children().size() == 2u);
    const asg::ref_ptr<asg::Node> hidden_back = reread->children()[0];
    const asg::ref_ptr<asg::Node> visible_back = reread->children()[1];
    REQUIRE((hidden_back->mask() & asg::mask_visible) == asg::mask_off);
    REQUIRE(visible_back->mask() == asg::mask_all);
    // 隐藏组**之下**的几何仍全可见：隐藏由祖先剪枝实现，子树不各自标位
    const auto hidden_group_back = hidden_back.cast<asg::Group>();
    REQUIRE(hidden_group_back != nullptr);
    REQUIRE(hidden_group_back->children().size() == 1u);
    REQUIRE(hidden_group_back->children()[0]->mask() == asg::mask_all);

    // --- ④ 确定性：同场景两次导出逐字节一致 ---------------------------------
    // ⚠️ 必须**同路径**重写：`.gltf` 里的 `buffers[0].uri` 含文件名 ⇒ 换文件名比文本会假红
    //    （真实差异是 uri，不是导出器的非确定性）。
    const std::string first = read_text(path);
    REQUIRE(asg::write_gltf(root, path.string(), options));
    REQUIRE(read_text(path) == first);

    cleanup(path);
    cleanup(bin_path);
}

TEST_CASE("io/gltf.h 节点可见性：外部文件只读（显式 `true` 不改掩码）", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_visibility_foreign.gltf");
    {
        std::ofstream out(path, std::ios::binary);
        REQUIRE(out.good());
        // 只用手写 JSON（无 mesh / buffer）：0=根组，1=显式 `visible: true`，2=显式 `false`
        out << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
               R"("nodes":[{"children":[1,2]},)"
               R"({"extensions":{"KHR_node_visibility":{"visible":true}}},)"
               R"({"extensions":{"KHR_node_visibility":{"visible":false}}}]})";
    }

    const auto group = asg::read_gltf(path.string()).cast<asg::Group>();
    REQUIRE(group != nullptr);
    REQUIRE(group->children().size() == 2u);
    REQUIRE(group->children()[0]->mask() == asg::mask_all); // 显式 true = 默认值
    REQUIRE((group->children()[1]->mask() & asg::mask_visible) == asg::mask_off);

    cleanup(path);
}

// v6 批次 1「半透明 · MASK 档」的 **glTF 面**判据：
//   ① 默认值不写（`OPAQUE` 不落 `alphaMode`、`0.5` 不落 `alphaCutoff`）——守"产物简洁 + 逐字节确定"；
//   ② 非默认值如实写 + 读回灌（往返保真，含 `BLEND`）；
//   ③ 未知 `alphaMode` 串 **不静默**（按 OPAQUE 处理，与读侧告警一致）。
TEST_CASE("io/gltf.h 材质半透明：`alphaMode`/`alphaCutoff` 默认值不写 + 往返", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_alpha.gltf");
    cleanup(path);

    // --- ① 默认（OPAQUE / 0.5）⇒ 两个键**都不应**出现在产物里 -------------------
    {
        auto material = asg::Material::create();
        auto box = asg::create_box();
        box->material = material;
        auto root = asg::Group::create();
        root->add_child(box);
        REQUIRE(asg::write_gltf(root, path.string()));

        const auto doc = parse_file(path);
        REQUIRE(doc.HasMember("materials"));
        REQUIRE(doc["materials"].Size() == 1u);
        const auto& written = doc["materials"][0];
        REQUIRE_FALSE(written.HasMember("alphaMode"));
        REQUIRE_FALSE(written.HasMember("alphaCutoff"));
    }

    // --- ② MASK + 0.25 ⇒ `alphaMode` 与 `alphaCutoff` 都写，且读回一致 ----------
    {
        auto material = asg::Material::create();
        material->alpha_mode = asg::AlphaMode::Mask;
        material->alpha_cutoff = 0.25f;
        auto box = asg::create_box();
        box->material = material;
        auto root = asg::Group::create();
        root->add_child(box);
        REQUIRE(asg::write_gltf(root, path.string()));

        const auto doc = parse_file(path);
        const auto& written = doc["materials"][0];
        REQUIRE(written.HasMember("alphaMode"));
        REQUIRE(std::string(written["alphaMode"].GetString()) == "MASK");
        REQUIRE(written.HasMember("alphaCutoff"));
        REQUIRE(written["alphaCutoff"].GetDouble() == 0.25); // 0.25 二进制精确，可直接等值比

        const auto reread = asg::read_gltf(path.string()).cast<asg::Group>();
        REQUIRE(reread != nullptr);
        REQUIRE(reread->children().size() == 1u);
        const auto read_geometry = reread->children()[0].cast<asg::Geometry>();
        REQUIRE(read_geometry != nullptr);
        REQUIRE(read_geometry->material != nullptr);
        REQUIRE(read_geometry->material->alpha_mode == asg::AlphaMode::Mask);
        REQUIRE(read_geometry->material->alpha_cutoff == 0.25f);
    }

    // --- ②' MASK + **0.5（规范默认）** ⇒ 只写 `alphaMode`，`alphaCutoff` 省略 ----
    {
        auto material = asg::Material::create();
        material->alpha_mode = asg::AlphaMode::Mask; // cutoff 保持 0.5
        auto box = asg::create_box();
        box->material = material;
        auto root = asg::Group::create();
        root->add_child(box);
        REQUIRE(asg::write_gltf(root, path.string()));

        const auto doc = parse_file(path);
        const auto& written = doc["materials"][0];
        REQUIRE(std::string(written["alphaMode"].GetString()) == "MASK");
        REQUIRE_FALSE(written.HasMember("alphaCutoff"));
    }

    // --- ②'' `BLEND`（本期渲染按不透明处理，但**文件层必须保真**）--------------
    {
        auto material = asg::Material::create();
        material->alpha_mode = asg::AlphaMode::Blend;
        material->alpha_cutoff = 0.1f;
        auto box = asg::create_box();
        box->material = material;
        auto root = asg::Group::create();
        root->add_child(box);
        REQUIRE(asg::write_gltf(root, path.string()));

        const auto doc = parse_file(path);
        REQUIRE(std::string(doc["materials"][0]["alphaMode"].GetString()) == "BLEND");

        const auto reread = asg::read_gltf(path.string()).cast<asg::Group>();
        const auto read_geometry = reread->children()[0].cast<asg::Geometry>();
        REQUIRE(read_geometry->material->alpha_mode == asg::AlphaMode::Blend);
        // `alphaCutoff` 对 BLEND 无渲染意义，但读侧如实回灌（写侧不写 ⇒ 读回为默认 0.5）
        REQUIRE(read_geometry->material->alpha_cutoff == 0.5f);
    }

    cleanup(path);
}

// v6 批次 2 步骤 1「自发光强度」的 **glTF 面**判据（glTF **2.1 合规必需**扩展）：
//   ① 默认值不写（强度 1.0 = 规范默认 ⇒ 不落 `extensions`、也不进 `extensionsUsed`）；
//   ② 非默认值如实写 + 读回灌（往返保真，且 `emissiveFactor` **不被强度污染**——两者必须分开存）；
//   ③ 越界值（规范 `minimum: 0`）**不写**（宁可丢倍率也不产非法文件，与灯的域校验同款）。
//
// 产物 `asg_gltf_emissive.gltf` 由 CTest 的 `gltf_external_validate_emissive` 交给
// **官方 Khronos glTF-Validator** 判卷（第三方判据；见 tests/CMakeLists.txt）。
TEST_CASE("io/gltf.h 材质自发光强度：KHR_materials_emissive_strength（默认值不写 + 往返）", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_emissive.gltf");
    cleanup(path);

    // --- ① 默认（1.0）⇒ 不该出现任何扩展痕迹 ---------------------------------
    {
        auto material = asg::Material::create();
        material->emissive_factor = asg::vec4{0.2f, 0.4f, 0.6f, 1.0f}; // 有自发光，但强度是默认
        auto box = asg::create_box();
        box->material = material;
        auto root = asg::Group::create();
        root->add_child(box);
        REQUIRE(asg::write_gltf(root, path.string()));

        const auto doc = parse_file(path);
        REQUIRE(doc["materials"].Size() == 1u);
        REQUIRE_FALSE(doc["materials"][0].HasMember("extensions"));
        REQUIRE_FALSE(doc.HasMember("extensionsUsed"));
    }

    // --- ② 越界（负值）⇒ 扩展不写（保产物合法，按规范默认 1.0 落盘）------------
    {
        auto material = asg::Material::create();
        material->emissive_strength = -1.0f;
        auto box = asg::create_box();
        box->material = material;
        auto root = asg::Group::create();
        root->add_child(box);
        REQUIRE(asg::write_gltf(root, path.string()));

        const auto doc = parse_file(path);
        REQUIRE_FALSE(doc["materials"][0].HasMember("extensions"));
        REQUIRE_FALSE(doc.HasMember("extensionsUsed"));
    }

    // --- ③ 强度 2.5 ⇒ 写扩展 + 进 `extensionsUsed`，且往返保真 ------------------
    // ⚠️ 本段**必须是最后一次写出**：CTest 的校验器用例判的就是落盘产物。
    {
        auto material = asg::Material::create();
        material->emissive_factor = asg::vec4{0.2f, 0.4f, 0.6f, 1.0f};
        material->emissive_strength = 2.5f;
        auto box = asg::create_box();
        box->material = material;
        auto root = asg::Group::create();
        root->add_child(box);
        REQUIRE(asg::write_gltf(root, path.string()));

        const auto doc = parse_file(path);

        // 声明：可忽略扩展 ⇒ 进 `extensionsUsed`、**不进** `extensionsRequired`
        REQUIRE(doc.HasMember("extensionsUsed"));
        REQUIRE(doc["extensionsUsed"].Size() == 1u);
        REQUIRE(std::string(doc["extensionsUsed"][0].GetString()) == "KHR_materials_emissive_strength");
        REQUIRE_FALSE(doc.HasMember("extensionsRequired"));

        // 形态：材质级 `extensions.<扩展名>.emissiveStrength`
        const auto& written = doc["materials"][0];
        REQUIRE(written.HasMember("extensions"));
        REQUIRE(written["extensions"].HasMember("KHR_materials_emissive_strength"));
        const auto& strength = written["extensions"]["KHR_materials_emissive_strength"];
        REQUIRE(strength.HasMember("emissiveStrength"));
        REQUIRE(strength["emissiveStrength"].GetDouble() == 2.5); // 二进制精确
        // 强度**不折进** `emissiveFactor`（两字段必须分开 ⇒ 否则无法无损往返）
        // ⚠️ 先转回 float 再比：`0.4f` 不是二进制精确值，写成 double 是 0.4000000059604645
        //    ⇒ 直接 `== 0.4` 必红（与 `alphaCutoff` 用 0.25 那种精确值不同）。
        REQUIRE(static_cast<float>(written["emissiveFactor"][1].GetDouble()) == 0.4f);

        // 往返
        const auto reread = asg::read_gltf(path.string()).cast<asg::Group>();
        REQUIRE(reread != nullptr);
        REQUIRE(reread->children().size() == 1u);
        const auto read_geometry = reread->children()[0].cast<asg::Geometry>();
        REQUIRE(read_geometry != nullptr);
        REQUIRE(read_geometry->material != nullptr);
        REQUIRE(read_geometry->material->emissive_strength == 2.5f);
        REQUIRE(read_geometry->material->emissive_factor.g == 0.4f); // 系数未被污染
    }

    cleanup(path);
}

// v6 批次 3 步 1「遮蔽贴图」的 **glTF 面**判据（`occlusionTexture` = glTF **核心键**、**非扩展**）：
//   ① 无贴图 ⇒ 不写 `occlusionTexture`（强度**只能随贴图落盘** ⇒ 无贴图时无处声明，不产空键）；
//   ② 非法强度（规范 `minimum: 0`）⇒ 写 `index` 但**不写** `strength`（宁可丢倍率也不产非法文件）；
//   ③ 贴图 + 非默认强度 ⇒ `occlusionTexture.{index,strength}` 如实写 + 读回灌（往返保真）。
//
// 产物 `asg_gltf_occlusion.gltf` 由 CTest 的 `gltf_external_validate_occlusion` 交给
// **官方 Khronos glTF-Validator** 判卷（第三方判据；见 tests/CMakeLists.txt）。
TEST_CASE("io/gltf.h 材质遮蔽贴图：occlusionTexture（无贴图不写 + 越界不写 strength + 往返）", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_occlusion.gltf");
    const auto bin_path = temp_path("asg_gltf_occlusion.bin");
    const auto png_path = temp_path("asg_gltf_occlusion_tex0.png");
    cleanup(path);
    cleanup(bin_path);
    cleanup(png_path);

    // 2×2 RGBA8 遮蔽贴图（R 通道 = 遮蔽因子；与上面纹理用例同款裸字节填充）。
    auto pixels = asg::UBVec4Array2D::create(2u, 2u);
    {
        auto* bytes = reinterpret_cast<std::uint8_t*>(pixels->data());
        for (std::size_t i = 0; i < 4u; ++i)
        {
            bytes[i * 4u + 0] = 128u; // R = 遮蔽
            bytes[i * 4u + 1] = 255u;
            bytes[i * 4u + 2] = 255u;
            bytes[i * 4u + 3] = 255u;
        }
    }
    pixels->properties.format = 37u; // VK_FORMAT_R8G8B8A8_UNORM
    auto image = asg::Image::create(pixels);

    // --- ① 无贴图 ⇒ 不写 `occlusionTexture` -----------------------------------
    {
        auto material = asg::Material::create();
        material->occlusion_strength = 0.5f; // 无贴图 ⇒ 该强度无落点（不写键、也不造空对象）
        auto box = asg::create_box();
        box->material = material;
        auto root = asg::Group::create();
        root->add_child(box);
        REQUIRE(asg::write_gltf(root, path.string()));

        const auto doc = parse_file(path);
        REQUIRE_FALSE(doc["materials"][0].HasMember("occlusionTexture"));
    }

    // --- ② 非法强度（负值）⇒ 写 `index`、不写 `strength` ------------------------
    {
        auto material = asg::Material::create();
        material->occlusion_image = image;
        material->occlusion_strength = -1.0f;
        auto box = asg::create_box();
        box->material = material;
        auto root = asg::Group::create();
        root->add_child(box);
        REQUIRE(asg::write_gltf(root, path.string()));

        const auto doc = parse_file(path);
        REQUIRE(doc["materials"][0].HasMember("occlusionTexture"));
        REQUIRE(doc["materials"][0]["occlusionTexture"].HasMember("index"));
        REQUIRE_FALSE(doc["materials"][0]["occlusionTexture"].HasMember("strength"));
    }

    // --- ③ 贴图 + 强度 0.25 ⇒ 如实写 + 往返保真 --------------------------------
    // ⚠️ 本段**必须是最后一次写出**：CTest 的校验器用例判的就是落盘产物。
    {
        auto material = asg::Material::create();
        material->occlusion_image = image;
        material->occlusion_strength = 0.25f; // 二进制精确 ⇒ 可直接比
        auto box = asg::create_box();
        box->material = material;
        auto root = asg::Group::create();
        root->add_child(box);
        REQUIRE(asg::write_gltf(root, path.string()));

        const auto doc = parse_file(path);
        const auto& occlusion = doc["materials"][0]["occlusionTexture"];
        REQUIRE(occlusion.HasMember("index"));
        REQUIRE(occlusion["index"].GetInt() == 0);
        REQUIRE(occlusion.HasMember("strength"));
        REQUIRE(occlusion["strength"].GetDouble() == 0.25); // 二进制精确

        // 往返
        const auto reread = asg::read_gltf(path.string()).cast<asg::Group>();
        REQUIRE(reread != nullptr);
        REQUIRE(reread->children().size() == 1u);
        const auto read_geometry = reread->children()[0].cast<asg::Geometry>();
        REQUIRE(read_geometry != nullptr);
        REQUIRE(read_geometry->material != nullptr);
        REQUIRE(read_geometry->material->occlusion_image != nullptr);
        REQUIRE(read_geometry->material->occlusion_strength == 0.25f);
    }

    cleanup(path);
    cleanup(bin_path);
    cleanup(png_path);
}

// v6 批次 3 步 2「法线贴图」的 **glTF 面**判据（`normalTexture` = glTF **核心键**、**非扩展**）：
//   ① 无贴图 ⇒ 不写 `normalTexture`（`scale` **只能随贴图落盘** ⇒ 无贴图时无处声明，不产空键）；
//   ② 贴图 + **默认强度 1.0** ⇒ 写 `index`、**不写** `scale`（默认值不写 = 确定性纪律）；
//   ③ 贴图 + **负**强度 ⇒ **如实写出**（规范对 `normalTexture.scale` **未设下限** ⇒ 负值合法，
//      等价于翻转扰动方向 —— 这一点与 `occlusionTexture.strength` 的 `minimum: 0` **不同**）；
//   ④ 贴图 + 0.25 ⇒ `normalTexture.{index,scale}` 如实写 + 读回灌（往返保真）。
//
// 产物 `asg_gltf_normal.gltf` 由 CTest 的 `gltf_external_validate_normal` 交给
// **官方 Khronos glTF-Validator** 判卷（第三方判据；见 tests/CMakeLists.txt）。
TEST_CASE("io/gltf.h 材质法线贴图：normalTexture（无贴图不写 + 默认不写 scale + 负值合法 + 往返）", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_normal.gltf");
    const auto bin_path = temp_path("asg_gltf_normal.bin");
    const auto png_path = temp_path("asg_gltf_normal_tex0.png");
    cleanup(path);
    cleanup(bin_path);
    cleanup(png_path);

    // 2×2 RGBA8 法线贴图（RGB = 切线空间扰动法线；与上面纹理用例同款裸字节填充）。
    auto pixels = asg::UBVec4Array2D::create(2u, 2u);
    {
        auto* bytes = reinterpret_cast<std::uint8_t*>(pixels->data());
        for (std::size_t i = 0; i < 4u; ++i)
        {
            bytes[i * 4u + 0] = 128u; // 切平面扰动 ≈ 0
            bytes[i * 4u + 1] = 128u;
            bytes[i * 4u + 2] = 255u; // z ≈ 1（正法线）
            bytes[i * 4u + 3] = 255u;
        }
    }
    pixels->properties.format = 37u; // VK_FORMAT_R8G8B8A8_UNORM（线性数据贴图）
    auto image = asg::Image::create(pixels);

    // --- ① 无贴图 ⇒ 不写 `normalTexture` --------------------------------------
    {
        auto material = asg::Material::create();
        material->normal_scale = 0.5f; // 无贴图 ⇒ 该强度无落点（不写键、也不造空对象）
        auto box = asg::create_box();
        box->material = material;
        auto root = asg::Group::create();
        root->add_child(box);
        REQUIRE(asg::write_gltf(root, path.string()));

        const auto doc = parse_file(path);
        REQUIRE_FALSE(doc["materials"][0].HasMember("normalTexture"));
    }

    // --- ② 贴图 + **默认强度 1.0** ⇒ 写 `index`、不写 `scale` -------------------
    {
        auto material = asg::Material::create();
        material->normal_image = image;
        auto box = asg::create_box();
        box->material = material;
        auto root = asg::Group::create();
        root->add_child(box);
        REQUIRE(asg::write_gltf(root, path.string()));

        const auto doc = parse_file(path);
        REQUIRE(doc["materials"][0].HasMember("normalTexture"));
        REQUIRE(doc["materials"][0]["normalTexture"].HasMember("index"));
        REQUIRE_FALSE(doc["materials"][0]["normalTexture"].HasMember("scale"));
    }

    // --- ③ 负强度（**合法**：翻转扰动方向）⇒ 如实写出 ---------------------------
    {
        auto material = asg::Material::create();
        material->normal_image = image;
        material->normal_scale = -0.5f; // 规范无下限 ⇒ 不得像遮蔽那样被丢弃
        auto box = asg::create_box();
        box->material = material;
        auto root = asg::Group::create();
        root->add_child(box);
        REQUIRE(asg::write_gltf(root, path.string()));

        const auto doc = parse_file(path);
        const auto& normal = doc["materials"][0]["normalTexture"];
        REQUIRE(normal.HasMember("scale"));
        REQUIRE(normal["scale"].GetDouble() == -0.5); // 二进制精确
    }

    // --- ④ 贴图 + 强度 0.25 ⇒ 如实写 + 往返保真 --------------------------------
    // ⚠️ 本段**必须是最后一次写出**：CTest 的校验器用例判的就是落盘产物。
    {
        auto material = asg::Material::create();
        material->normal_image = image;
        material->normal_scale = 0.25f; // 二进制精确 ⇒ 可直接比
        auto box = asg::create_box();
        box->material = material;
        auto root = asg::Group::create();
        root->add_child(box);
        REQUIRE(asg::write_gltf(root, path.string()));

        const auto doc = parse_file(path);
        const auto& normal = doc["materials"][0]["normalTexture"];
        REQUIRE(normal.HasMember("index"));
        REQUIRE(normal["index"].GetInt() == 0);
        REQUIRE(normal.HasMember("scale"));
        REQUIRE(normal["scale"].GetDouble() == 0.25); // 二进制精确

        // 往返
        const auto reread = asg::read_gltf(path.string()).cast<asg::Group>();
        REQUIRE(reread != nullptr);
        REQUIRE(reread->children().size() == 1u);
        const auto read_geometry = reread->children()[0].cast<asg::Geometry>();
        REQUIRE(read_geometry != nullptr);
        REQUIRE(read_geometry->material != nullptr);
        REQUIRE(read_geometry->material->normal_image != nullptr);
        REQUIRE(read_geometry->material->normal_scale == 0.25f);
    }

    cleanup(path);
    cleanup(bin_path);
    cleanup(png_path);
}

// 读侧：**负** `normalTexture.scale` 必须被接受（规范无下限）——与遮蔽的 `minimum: 0` 相反。
// 手法：写一份正强度产物 → 把落盘串的 `scale` 值改成负数 → 读回必须原样保留（不被域校验吞掉）。
TEST_CASE("io/gltf.h 材质法线：读侧负 `normalTexture.scale` 被接受（规范无下限）", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_normal_negative.gltf");
    cleanup(path);

    auto pixels = asg::UBVec4Array2D::create(1u, 1u);
    {
        auto* bytes = reinterpret_cast<std::uint8_t*>(pixels->data());
        bytes[0] = 128u;
        bytes[1] = 128u;
        bytes[2] = 255u;
        bytes[3] = 255u;
    }
    pixels->properties.format = 37u;
    auto material = asg::Material::create();
    material->normal_image = asg::Image::create(pixels);
    material->normal_scale = 0.5f;
    auto box = asg::create_box();
    box->material = material;
    auto root = asg::Group::create();
    root->add_child(box);
    REQUIRE(asg::write_gltf(root, path.string()));

    std::string text = read_text(path);
    const std::string positive = "\"scale\":0.5";
    const std::string negative = "\"scale\":-0.5";
    const std::size_t pos = text.find(positive);
    REQUIRE(pos != std::string::npos);
    text.replace(pos, positive.size(), negative);
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        REQUIRE(out.good());
        out << text;
    }

    const auto reread = asg::read_gltf(path.string()).cast<asg::Group>();
    REQUIRE(reread != nullptr);
    const auto read_geometry = reread->children()[0].cast<asg::Geometry>();
    REQUIRE(read_geometry != nullptr);
    REQUIRE(read_geometry->material != nullptr);
    REQUIRE(read_geometry->material->normal_scale == -0.5f); // 未被"必须 >= 0"吞掉

    cleanup(path);
}

// 读侧的非规范取值：借**自家产物改一个串**（不手写 glTF 结构，避免与几何/缓冲约定耦合）。
TEST_CASE("io/gltf.h 材质半透明：读侧未知 `alphaMode` 按 OPAQUE（不静默）", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_alpha_foreign.gltf");
    cleanup(path);

    auto material = asg::Material::create();
    material->alpha_mode = asg::AlphaMode::Mask;
    material->alpha_cutoff = 0.75f;
    auto box = asg::create_box();
    box->material = material;
    auto root = asg::Group::create();
    root->add_child(box);
    REQUIRE(asg::write_gltf(root, path.string()));

    // 把 `"alphaMode":"MASK"` 改成规范外的 `"FADE"`（其余结构不动 ⇒ 仍是可读的合法 glTF）
    std::string text = read_text(path);
    const std::size_t pos = text.find("\"MASK\"");
    REQUIRE(pos != std::string::npos);
    text.replace(pos, 6, "\"FADE\"");
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        REQUIRE(out.good());
        out << text;
    }

    const auto reread = asg::read_gltf(path.string()).cast<asg::Group>();
    REQUIRE(reread != nullptr);
    REQUIRE(reread->children().size() == 1u);
    const auto read_geometry = reread->children()[0].cast<asg::Geometry>();
    REQUIRE(read_geometry != nullptr);
    REQUIRE(read_geometry->material != nullptr);
    REQUIRE(read_geometry->material->alpha_mode == asg::AlphaMode::Opaque);
    // `alphaCutoff` 与模式**解耦**读（不因模式未知而丢值）
    REQUIRE(read_geometry->material->alpha_cutoff == 0.75f);

    cleanup(path);
}

// ---------------------------------------------------------------------------
// 原生读器（桥出局后，见 `.ai_scratch/gltf_native/red_list.md`）的三条真实缺口：
//   G1 `byteStride`：**顶点属性**视图规范要求显式给元素间距（ToyCar 给的就是紧凑 12 / 8）
//      ⇒ 既认"恰等于元素大小"，也认**交错**（间距 > 元素大小）；越界按"末元素 + 元素大小"判。
//   G2 非灯节点 TRS：`translation` / `rotation` / `scale` 合成 M = T · R · S（列主序）。
//   G6 `primitive.mode`：非 4（TRIANGLES）⇒ **fail-closed**（绝不按三角形错连几何）。
// 缓冲用**外部 `.bin`**（不手写 base64）：字节布局按偏移显式写出，判据才可逐条核对。
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf.h 读侧缺口：byteStride（紧凑 + 交错）/ 非灯 TRS / primitive.mode", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_stride.gltf");
    const auto bin_path = temp_path("asg_gltf_stride.bin");
    cleanup(path);
    cleanup(bin_path);

    // 缓冲布局（128 B）：
    //   [ 0, 36) POSITION   3 × VEC3 float，视图 `byteStride` = 12（紧凑 + 显式间距）
    //   [36, 60) TEXCOORD_0 3 × VEC2 float，视图 `byteStride` = 8
    //   [60, 66) indices    3 × UNSIGNED_SHORT
    //   [68,128) 交错       3 × 20 B（pos 12 + uv 8），视图 `byteStride` = 20
    std::vector<std::uint8_t> bin(128u, 0u);
    const auto put_floats = [&bin](std::size_t offset, const std::vector<float>& values) {
        for (std::size_t i = 0u; i < values.size(); ++i)
        {
            std::memcpy(bin.data() + offset + i * sizeof(float), &values[i], sizeof(float));
        }
    };
    put_floats(0u, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f}); // 三角形
    put_floats(36u, {0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f});
    const std::uint16_t index_values[3] = {0u, 1u, 2u};
    std::memcpy(bin.data() + 60u, index_values, sizeof(index_values));
    put_floats(68u, {10.0f, 0.0f, 0.0f, 0.1f, 0.2f,   // 交错顶点 0
                     11.0f, 0.0f, 0.0f, 0.3f, 0.4f,   // 交错顶点 1
                     10.0f, 1.0f, 0.0f, 0.5f, 0.6f}); // 交错顶点 2
    {
        std::ofstream out(bin_path, std::ios::binary);
        REQUIRE(out.good());
        out.write(reinterpret_cast<const char*>(bin.data()), static_cast<std::streamsize>(bin.size()));
    }

    // mesh0 = 紧凑（12 / 8）+ 节点 TRS；mesh1 = 交错（20）
    {
        std::ofstream out(path, std::ios::binary);
        REQUIRE(out.good());
        out << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1]}],)"
               R"("nodes":[)"
               R"({"mesh":0,"translation":[1,2,3],)"
               R"("rotation":[0,0,0.70710678118654752,0.70710678118654752],"scale":[2,2,2]},)"
               R"({"mesh":1}],)"
               R"("buffers":[{"uri":"asg_gltf_stride.bin","byteLength":128}],)"
               R"("bufferViews":[)"
               R"({"buffer":0,"byteOffset":0,"byteLength":36,"byteStride":12},)"
               R"({"buffer":0,"byteOffset":36,"byteLength":24,"byteStride":8},)"
               R"({"buffer":0,"byteOffset":60,"byteLength":6},)"
               R"({"buffer":0,"byteOffset":68,"byteLength":60,"byteStride":20}],)"
               R"("accessors":[)"
               R"({"bufferView":0,"componentType":5126,"type":"VEC3","count":3},)"
               R"({"bufferView":1,"componentType":5126,"type":"VEC2","count":3},)"
               R"({"bufferView":2,"componentType":5123,"type":"SCALAR","count":3},)"
               R"({"bufferView":3,"byteOffset":0,"componentType":5126,"type":"VEC3","count":3},)"
               R"({"bufferView":3,"byteOffset":12,"componentType":5126,"type":"VEC2","count":3}],)"
               R"("meshes":[)"
               R"({"primitives":[{"attributes":{"POSITION":0,"TEXCOORD_0":1},"indices":2,"mode":4}]},)"
               R"({"primitives":[{"attributes":{"POSITION":3,"TEXCOORD_0":4},"indices":2}]}]})";
    }

    const auto root = asg::read_gltf(path.string()).cast<asg::Group>();
    REQUIRE(root != nullptr);
    REQUIRE(root->children().size() == 2u);

    // G2：T=(1,2,3) · R=绕 Z 90° · S=2 ⇒ M 的三列 = R·S 的列，平移在第 4 列（列主序）
    const auto transform = root->children()[0].cast<asg::MatrixTransform>();
    REQUIRE(transform != nullptr);
    const auto* m = reinterpret_cast<const float*>(&transform->matrix);
    REQUIRE(std::abs(m[0] - 0.0f) < 1e-5f);  // R·S·e_x = 2·(0,1,0)
    REQUIRE(std::abs(m[1] - 2.0f) < 1e-5f);
    REQUIRE(std::abs(m[4] + 2.0f) < 1e-5f);  // R·S·e_y = 2·(-1,0,0)
    REQUIRE(std::abs(m[5] - 0.0f) < 1e-5f);
    REQUIRE(std::abs(m[10] - 2.0f) < 1e-5f); // R·S·e_z = (0,0,2)
    REQUIRE(std::abs(m[12] - 1.0f) < 1e-5f); // 平移
    REQUIRE(std::abs(m[13] - 2.0f) < 1e-5f);
    REQUIRE(std::abs(m[14] - 3.0f) < 1e-5f);

    // G1 ①：紧凑 + 显式 byteStride（12 / 8）—— 间距恰等于元素大小
    REQUIRE(transform->children().size() == 1u);
    const auto compact = transform->children()[0].cast<asg::Geometry>();
    REQUIRE(compact != nullptr);
    const auto positions = compact->vertex_array.cast<asg::Vec3Array>();
    REQUIRE(positions != nullptr);
    REQUIRE(positions->size() == 3u);
    REQUIRE((*positions)[1].x == 1.0f);
    REQUIRE((*positions)[2].y == 1.0f);
    const auto uvs = compact->tex_coord_array.cast<asg::Vec2Array>();
    REQUIRE(uvs != nullptr);
    REQUIRE((*uvs)[2].y == 1.0f);
    const auto indices = compact->indices.cast<asg::UShortArray>();
    REQUIRE(indices != nullptr);
    REQUIRE((*indices)[2] == 2u);

    // G1 ②：交错（byteStride 20 > 元素大小 12 / 8）—— 逐元素按 stride 递进、按 accessor 偏移取
    const auto interleaved = root->children()[1].cast<asg::Geometry>();
    REQUIRE(interleaved != nullptr);
    const auto stride_positions = interleaved->vertex_array.cast<asg::Vec3Array>();
    REQUIRE(stride_positions != nullptr);
    REQUIRE(stride_positions->size() == 3u);
    REQUIRE((*stride_positions)[0].x == 10.0f);
    REQUIRE((*stride_positions)[1].x == 11.0f); // 第 2 个元素 = 基址 + 1 × stride
    REQUIRE((*stride_positions)[2].y == 1.0f);
    const auto stride_uvs = interleaved->tex_coord_array.cast<asg::Vec2Array>();
    REQUIRE(stride_uvs != nullptr);
    REQUIRE(std::abs((*stride_uvs)[2].x - 0.5f) < 1e-6f); // accessor.byteOffset = 12 起
    REQUIRE(std::abs((*stride_uvs)[2].y - 0.6f) < 1e-6f);

    cleanup(path);
    cleanup(bin_path);

    // G6：`mode` = 1（LINES）**不是三角拓扑** ⇒ 该 mesh 跳过 ⇒ 唯一根节点建不出 ⇒ nullptr
    //     （对照：`mode` = 5/6（STRIP/FAN）会被**精确三角面片化** —— 见下面「三角面片化」用例）
    const auto mode_path = temp_path("asg_gltf_mode.gltf");
    cleanup(mode_path);
    {
        std::ofstream out(mode_path, std::ios::binary);
        REQUIRE(out.good());
        out << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
               R"("nodes":[{"mesh":0}],)"
               R"("meshes":[{"primitives":[{"attributes":{"POSITION":0},"mode":1}]}]})";
    }
    REQUIRE(asg::read_gltf(mode_path.string()) == nullptr);
    cleanup(mode_path);
}

// ---------------------------------------------------------------------------
// G7 多 buffer / 多 primitive（同上清单）：
//   - 多 buffer：`bufferViews[].buffer` 指向哪个载荷就用哪个（各 buffer 的 `uri` 独立解析）；
//   - 多 primitive：glTF 的 mesh 是**按材质切分**的一组 primitive ⇒ 每个建一个 `Geometry`，
//     > 1 时包一层 `Group`；**单 primitive 形态节点树不变**（写出器唯一形态 ⇒ 往返不受影响）。
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf.h 读侧缺口：多 buffer / 多 primitive", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_multi.gltf");
    const auto bin_a = temp_path("asg_gltf_multi_a.bin");
    const auto bin_b = temp_path("asg_gltf_multi_b.bin");
    cleanup(path);
    cleanup(bin_a);
    cleanup(bin_b);

    // 两个 36 B 载荷：三角形 A（x 起点 0）与三角形 B（x 起点 5）—— 值不同才能证明"取对了 buffer"
    const auto write_triangle = [](const std::filesystem::path& file, const std::vector<float>& values) {
        std::vector<std::uint8_t> bytes(values.size() * sizeof(float));
        std::memcpy(bytes.data(), values.data(), bytes.size());
        std::ofstream out(file, std::ios::binary);
        REQUIRE(out.good());
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    };
    write_triangle(bin_a, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f});
    write_triangle(bin_b, {5.0f, 0.0f, 0.0f, 6.0f, 0.0f, 0.0f, 5.0f, 1.0f, 0.0f});

    {
        std::ofstream out(path, std::ios::binary);
        REQUIRE(out.good());
        // mesh0 = 两个 primitive（**跨 buffer**）；mesh1 = 单 primitive（buffer 1）
        out << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1]}],)"
               R"("nodes":[{"mesh":0},{"mesh":1}],)"
               R"("buffers":[)"
               R"({"uri":"asg_gltf_multi_a.bin","byteLength":36},)"
               R"({"uri":"asg_gltf_multi_b.bin","byteLength":36}],)"
               R"("bufferViews":[)"
               R"({"buffer":0,"byteOffset":0,"byteLength":36,"byteStride":12},)"
               R"({"buffer":1,"byteOffset":0,"byteLength":36,"byteStride":12}],)"
               R"("accessors":[)"
               R"({"bufferView":0,"componentType":5126,"type":"VEC3","count":3},)"
               R"({"bufferView":1,"componentType":5126,"type":"VEC3","count":3}],)"
               R"("meshes":[)"
               R"({"primitives":[{"attributes":{"POSITION":0}},{"attributes":{"POSITION":1}}]},)"
               R"({"primitives":[{"attributes":{"POSITION":1}}]}]})";
    }

    const auto root = asg::read_gltf(path.string()).cast<asg::Group>();
    REQUIRE(root != nullptr);
    REQUIRE(root->children().size() == 2u);

    // 多 primitive ⇒ 一个 `Mesh` 含两个 `Geometry`（primitive），顺序与文件一致
    const auto multi = root->children()[0].cast<asg::Mesh>();
    REQUIRE(multi != nullptr);
    REQUIRE(multi->primitives().size() == 2u);
    const auto first = multi->primitives()[0].cast<asg::Geometry>();
    REQUIRE(first != nullptr);
    const auto first_positions = first->vertex_array.cast<asg::Vec3Array>();
    REQUIRE(first_positions != nullptr);
    REQUIRE((*first_positions)[1].x == 1.0f); // 来自 buffer 0（三角形 A）
    const auto second = multi->primitives()[1].cast<asg::Geometry>();
    REQUIRE(second != nullptr);
    const auto second_positions = second->vertex_array.cast<asg::Vec3Array>();
    REQUIRE(second_positions != nullptr);
    REQUIRE((*second_positions)[0].x == 5.0f); // 来自 buffer 1（三角形 B）
    REQUIRE((*second_positions)[1].x == 6.0f);

    // 单 primitive ⇒ 仍是 `Geometry`（不额外包 `Group` ⇒ 自身往返的节点树不变）
    const auto single = root->children()[1].cast<asg::Geometry>();
    REQUIRE(single != nullptr);
    const auto single_positions = single->vertex_array.cast<asg::Vec3Array>();
    REQUIRE(single_positions != nullptr);
    REQUIRE((*single_positions)[0].x == 5.0f);

    // fail-closed：`bufferViews[].buffer` 越界 ⇒ 该 accessor 读不出 ⇒ 该 mesh 整体跳过 ⇒ nullptr
    //（⚠️ 放在 cleanup 之前：该文件的 buffer `uri` 还要读得到 `bin_a`，否则失败原因就不是"越界"了）
    const auto bad_path = temp_path("asg_gltf_bad_buffer.gltf");
    cleanup(bad_path);
    {
        std::ofstream out(bad_path, std::ios::binary);
        REQUIRE(out.good());
        out << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
               R"("nodes":[{"mesh":0}],)"
               R"("buffers":[{"uri":"asg_gltf_multi_a.bin","byteLength":36}],)"
               R"("bufferViews":[{"buffer":9,"byteOffset":0,"byteLength":36,"byteStride":12}],)"
               R"("accessors":[{"bufferView":0,"componentType":5126,"type":"VEC3","count":3}],)"
               R"("meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}]})";
    }
    REQUIRE(asg::read_gltf(bad_path.string()) == nullptr);

    cleanup(path);
    cleanup(bin_a);
    cleanup(bin_b);
    cleanup(bad_path);
}

// ---------------------------------------------------------------------------
// G4 相机可选字段（同上清单）：规范里 `yfov` + `znear` 必填，`aspectRatio` / `zfar` 可选。
//   缺 `aspectRatio` ⇒ 规范说应由**视口**决定 ⇒ 1.0 占位（绑定窗口后 `Camera::set_aspect_ratio`
//     自动纠正）；实测真实资产 ToyCar 的 **8 个相机全缺这一键** ⇒ 修前它们**一个都读不回来**。
//   缺 `zfar` ⇒ 规范要求无限远平面，本引擎 `perspective()` 表达不了 ⇒ 仍 fail-closed（忽略该相机）。
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf.h 读侧缺口：相机 `aspectRatio` 可选 / `zfar` 仍必填", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_camera_optional.gltf");
    cleanup(path);
    {
        std::ofstream out(path, std::ios::binary);
        REQUIRE(out.good());
        // 相机 0：缺 `aspectRatio`（ToyCar 形态）⇒ 应读回，aspect = 1.0 占位
        // 相机 1：缺 `zfar` ⇒ 应忽略（节点退化为空 `Group`，而不是被当成相机）
        out << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1]}],)"
               R"("nodes":[{"camera":0},{"camera":1}],)"
               R"("cameras":[)"
               R"({"type":"perspective","perspective":{"yfov":0.9,"znear":0.001,"zfar":2}},)"
               R"({"type":"perspective","perspective":{"yfov":0.9,"znear":0.001}}]})";
    }

    const auto root = asg::read_gltf(path.string()).cast<asg::Group>();
    REQUIRE(root != nullptr);
    REQUIRE(root->children().size() == 2u);
    const auto camera = root->children()[0].cast<asg::Camera>();
    REQUIRE(camera != nullptr);
    REQUIRE(camera->aspect_ratio() == 1.0f); // 占位值（待视口纠正）
    REQUIRE(root->children()[1].cast<asg::Camera>() == nullptr);

    cleanup(path);

    // 取值域守卫：`zfar <= znear`（规范要求 zfar > znear）⇒ 忽略，不产出退化投影矩阵
    const auto degenerate_path = temp_path("asg_gltf_camera_degenerate.gltf");
    cleanup(degenerate_path);
    {
        std::ofstream out(degenerate_path, std::ios::binary);
        REQUIRE(out.good());
        out << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
               R"("nodes":[{"camera":0}],)"
               R"("cameras":[{"type":"perspective",)"
               R"("perspective":{"yfov":0.9,"aspectRatio":1.5,"znear":1,"zfar":1}}]})";
    }
    REQUIRE(asg::read_gltf(degenerate_path.string()).cast<asg::Camera>() == nullptr);
    cleanup(degenerate_path);
}

// ---------------------------------------------------------------------------
// G8 分量类型（`.ai_scratch/gltf_native/red_list.md`）：此前只认 4 组组合
//（FLOAT VEC3 / FLOAT VEC2 / USHORT SCALAR / UINT SCALAR），其余一律 warn + 丢属性。
// 现在按"元素布局"通用读取：核心规范允许的类型 + `KHR_mesh_quantization` 的量化形态，
// **归一化整数按规范反量化**成 float（本引擎的顶点属性一律 float 数组）。
//   - 归一化 `UNSIGNED_BYTE` VEC4 顶点色 ⇒ ÷255；归一化 `SHORT` VEC3 法线 ⇒ ÷32767（有符号钳 −1）；
//   - `UNSIGNED_BYTE` 索引 ⇒ 拓宽到 `uint16`；
//   - `VEC4` 浮点顶点色 ⇒ 只取前三分量（`float3 color` 无处放 alpha）；
//   - 不受支持的组合 / `FLOAT SCALAR` ⇒ fail-closed。
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf.h 读侧缺口：accessor 分量类型（量化解量化 / UBYTE 索引 / VEC4 顶点色）", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_component.gltf");
    const auto bin_path = temp_path("asg_gltf_component.bin");
    cleanup(path);
    cleanup(bin_path);

    // 缓冲布局（120 B）：
    //   [ 0, 36) POSITION  3 × FLOAT VEC3（stride 12）
    //   [36, 48) COLOR_0   3 × UNSIGNED_BYTE VEC4 **归一化**（stride 4）
    //   [48, 66) NORMAL    3 × SHORT VEC3 **归一化**（stride 6）
    //   [66, 69) indices   3 × UNSIGNED_BYTE
    //   [72,120) COLOR_0   3 × FLOAT VEC4（stride 16）
    std::vector<std::uint8_t> bin(120u, 0u);
    const auto put_floats = [&bin](std::size_t offset, const std::vector<float>& values) {
        for (std::size_t i = 0u; i < values.size(); ++i)
        {
            std::memcpy(bin.data() + offset + i * sizeof(float), &values[i], sizeof(float));
        }
    };
    put_floats(0u, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f});
    const std::uint8_t colors[12] = {255u, 0u,   0u,   255u,  // ⇒ (1, 0, 0)
                                     0u,   255u, 0u,   255u,  // ⇒ (0, 1, 0)
                                     0u,   0u,   255u, 255u}; // ⇒ (0, 0, 1)
    std::memcpy(bin.data() + 36u, colors, sizeof(colors));
    const std::int16_t normals[9] = {32767, 0, 0, 0, -32767, 0, 0, 0, 16384}; // ⇒ (1,0,0) / (0,−1,0) / (0,0,0.5)
    std::memcpy(bin.data() + 48u, normals, sizeof(normals));
    const std::uint8_t indices[3] = {0u, 1u, 2u};
    std::memcpy(bin.data() + 66u, indices, sizeof(indices));
    put_floats(72u, {0.5f, 0.25f, 0.125f, 0.75f, 0.5f, 0.25f, 0.125f, 0.75f, 0.5f, 0.25f, 0.125f, 0.75f});
    {
        std::ofstream out(bin_path, std::ios::binary);
        REQUIRE(out.good());
        out.write(reinterpret_cast<const char*>(bin.data()), static_cast<std::streamsize>(bin.size()));
    }

    {
        std::ofstream out(path, std::ios::binary);
        REQUIRE(out.good());
        out << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1]}],)"
               R"("nodes":[{"mesh":0},{"mesh":1}],)"
               R"("buffers":[{"uri":"asg_gltf_component.bin","byteLength":120}],)"
               R"("bufferViews":[)"
               R"({"buffer":0,"byteOffset":0,"byteLength":36,"byteStride":12},)"
               R"({"buffer":0,"byteOffset":36,"byteLength":12,"byteStride":4},)"
               R"({"buffer":0,"byteOffset":48,"byteLength":18,"byteStride":6},)"
               R"({"buffer":0,"byteOffset":66,"byteLength":3},)"
               R"({"buffer":0,"byteOffset":72,"byteLength":48,"byteStride":16}],)"
               R"("accessors":[)"
               R"({"bufferView":0,"componentType":5126,"type":"VEC3","count":3},)"
               R"({"bufferView":1,"componentType":5121,"type":"VEC4","count":3,"normalized":true},)"
               R"({"bufferView":2,"componentType":5122,"type":"VEC3","count":3,"normalized":true},)"
               R"({"bufferView":3,"componentType":5121,"type":"SCALAR","count":3},)"
               R"({"bufferView":4,"componentType":5126,"type":"VEC4","count":3}],)"
               R"("meshes":[)"
               R"({"primitives":[{"attributes":{"POSITION":0,"COLOR_0":1,"NORMAL":2},"indices":3}]},)"
               R"({"primitives":[{"attributes":{"POSITION":0,"COLOR_0":4}}]}]})";
    }

    const auto root = asg::read_gltf(path.string()).cast<asg::Group>();
    REQUIRE(root != nullptr);
    REQUIRE(root->children().size() == 2u);

    const auto lit = root->children()[0].cast<asg::Geometry>();
    REQUIRE(lit != nullptr);
    // 归一化 UNSIGNED_BYTE VEC4 ⇒ 前三分量 ÷255
    const auto lit_colors = lit->color_array.cast<asg::Vec3Array>();
    REQUIRE(lit_colors != nullptr);
    REQUIRE((*lit_colors)[0].x == 1.0f);
    REQUIRE((*lit_colors)[1].y == 1.0f);
    REQUIRE((*lit_colors)[2].z == 1.0f);
    // 归一化 SHORT VEC3 ⇒ ÷32767（有符号）
    const auto lit_normals = lit->normal_array.cast<asg::Vec3Array>();
    REQUIRE(lit_normals != nullptr);
    REQUIRE((*lit_normals)[0].x == 1.0f);
    REQUIRE((*lit_normals)[1].y == -1.0f);
    REQUIRE(std::abs((*lit_normals)[2].z - 16384.0f / 32767.0f) < 1e-6f); // 16384/32767 ≈ 0.5000153
    // UNSIGNED_BYTE 索引 ⇒ 拓宽到 uint16
    const auto lit_indices = lit->indices.cast<asg::UShortArray>();
    REQUIRE(lit_indices != nullptr);
    REQUIRE((*lit_indices)[2] == 2u);

    // VEC4 浮点顶点色 ⇒ 只取前三分量（alpha 无处存放）
    const auto plain = root->children()[1].cast<asg::Geometry>();
    REQUIRE(plain != nullptr);
    const auto plain_colors = plain->color_array.cast<asg::Vec3Array>();
    REQUIRE(plain_colors != nullptr);
    REQUIRE((*plain_colors)[0].x == 0.5f);
    REQUIRE((*plain_colors)[0].y == 0.25f);
    REQUIRE((*plain_colors)[0].z == 0.125f);

    cleanup(path);
    cleanup(bin_path);

    // fail-closed：不受支持的组合（`MAT3`）与"本引擎只拿 SCALAR 表索引"（FLOAT SCALAR）
    //   两者都在解析 bufferView 之前就被拒 ⇒ 不需要任何缓冲定义
    const auto unsupported_path = temp_path("asg_gltf_unsupported.gltf");
    cleanup(unsupported_path);
    {
        std::ofstream out(unsupported_path, std::ios::binary);
        REQUIRE(out.good());
        out << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
               R"("nodes":[{"mesh":0}],)"
               R"("meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],)"
               R"("accessors":[{"componentType":5126,"type":"MAT3","count":1}]})";
    }
    REQUIRE(asg::read_gltf(unsupported_path.string()) == nullptr);
    cleanup(unsupported_path);

    const auto float_scalar_path = temp_path("asg_gltf_float_scalar.gltf");
    cleanup(float_scalar_path);
    {
        std::ofstream out(float_scalar_path, std::ios::binary);
        REQUIRE(out.good());
        out << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
               R"("nodes":[{"mesh":0}],)"
               R"("meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],)"
               R"("accessors":[{"componentType":5126,"type":"SCALAR","count":3,"bufferView":0}]})";
    }
    REQUIRE(asg::read_gltf(float_scalar_path.string()) == nullptr);
    cleanup(float_scalar_path);
}

// ---------------------------------------------------------------------------
// G9 `sparse`：此前满文件 `warn + 整 mesh 失败`。规范里 `sparse` 是"在**稠密基底**之上打补丁"，
// 且 accessor 的 `bufferView` **可缺省**（⇒ 全零基底）。`indices` / `values` 各自**紧凑**、无 stride。
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf.h 读侧缺口：accessor `sparse`（有基底 / 无基底 / 越界补丁 fail-closed）", "[io][gltf]")
{
    const auto path = temp_path("asg_gltf_sparse.gltf");
    const auto bin_path = temp_path("asg_gltf_sparse.bin");
    cleanup(path);
    cleanup(bin_path);

    // 缓冲布局（96 B）：
    //   [ 0, 36) 基底 POSITION 3 × FLOAT VEC3（stride 12）= (0,0,0) (1,0,0) (0,1,0)
    //   [36, 48) 补丁值 ×1 VEC3 = (9,9,9)（无 stride）
    //   [48, 52) 补丁索引 UNSIGNED_BYTE = [1]
    //   [52, 56) 补丁索引 UNSIGNED_SHORT = [0, 2]
    //   [56, 92) 补丁值 ×3 VEC3 = (1,1,1) (0,0,0) (3,3,3)
    //   [92, 96) 补丁索引 UNSIGNED_BYTE = [5, 1, 2]（5 越界 ⇒ 负例用）
    std::vector<std::uint8_t> bin(96u, 0u);
    const auto put_floats = [&bin](std::size_t offset, const std::vector<float>& values) {
        for (std::size_t i = 0u; i < values.size(); ++i)
        {
            std::memcpy(bin.data() + offset + i * sizeof(float), &values[i], sizeof(float));
        }
    };
    put_floats(0u, {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f});
    put_floats(36u, {9.0f, 9.0f, 9.0f});
    bin[48] = 1u;
    const std::uint16_t patch_indices[2] = {0u, 2u};
    std::memcpy(bin.data() + 52u, patch_indices, sizeof(patch_indices));
    put_floats(56u, {1.0f, 1.0f, 1.0f, 3.0f, 3.0f, 3.0f, 7.0f, 7.0f, 7.0f});
    const std::uint8_t bad_indices[3] = {5u, 1u, 2u};
    std::memcpy(bin.data() + 92u, bad_indices, sizeof(bad_indices));
    {
        std::ofstream out(bin_path, std::ios::binary);
        REQUIRE(out.good());
        out.write(reinterpret_cast<const char*>(bin.data()), static_cast<std::streamsize>(bin.size()));
    }

    {
        std::ofstream out(path, std::ios::binary);
        REQUIRE(out.good());
        out << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1]}],)"
               R"("nodes":[{"mesh":0},{"mesh":1}],)"
               R"("buffers":[{"uri":"asg_gltf_sparse.bin","byteLength":96}],)"
               R"("bufferViews":[)"
               R"({"buffer":0,"byteOffset":0,"byteLength":36,"byteStride":12},)"
               R"({"buffer":0,"byteOffset":36,"byteLength":12},)"
               R"({"buffer":0,"byteOffset":48,"byteLength":4},)"
               R"({"buffer":0,"byteOffset":52,"byteLength":4},)"
               R"({"buffer":0,"byteOffset":56,"byteLength":36}],)"
               R"("accessors":[)"
               R"({"bufferView":0,"componentType":5126,"type":"VEC3","count":3,)"
               R"("sparse":{"count":1,"indices":{"bufferView":2,"componentType":5121},)"
               R"("values":{"bufferView":1}}},)"
               R"({"componentType":5126,"type":"VEC3","count":3,)"
               R"("sparse":{"count":2,"indices":{"bufferView":3,"componentType":5123},)"
               R"("values":{"bufferView":4}}}],)"
               R"("meshes":[{"primitives":[{"attributes":{"POSITION":0}}]},)"
               R"({"primitives":[{"attributes":{"POSITION":1}}]}]})";
    }

    const auto root = asg::read_gltf(path.string()).cast<asg::Group>();
    REQUIRE(root != nullptr);
    REQUIRE(root->children().size() == 2u);

    // 有基底：仅第 2 个顶点被补成 (9,9,9)
    const auto patched = root->children()[0].cast<asg::Geometry>();
    REQUIRE(patched != nullptr);
    const auto patched_positions = patched->vertex_array.cast<asg::Vec3Array>();
    REQUIRE(patched_positions != nullptr);
    REQUIRE(patched_positions->size() == 3u);
    REQUIRE((*patched_positions)[0].x == 0.0f);
    REQUIRE((*patched_positions)[0].y == 0.0f);
    REQUIRE((*patched_positions)[1].x == 9.0f);
    REQUIRE((*patched_positions)[1].y == 9.0f);
    REQUIRE((*patched_positions)[2].y == 1.0f);

    // 无 `bufferView` ⇒ **全零基底**，再按补丁覆盖 0 号与 2 号顶点
    const auto sparse_only = root->children()[1].cast<asg::Geometry>();
    REQUIRE(sparse_only != nullptr);
    const auto sparse_positions = sparse_only->vertex_array.cast<asg::Vec3Array>();
    REQUIRE(sparse_positions != nullptr);
    REQUIRE((*sparse_positions)[0].x == 1.0f);
    REQUIRE((*sparse_positions)[1].x == 0.0f); // 未被补丁覆盖 ⇒ 零
    REQUIRE((*sparse_positions)[1].y == 0.0f);
    REQUIRE((*sparse_positions)[2].x == 3.0f);

    cleanup(path);
    cleanup(bin_path);

    // 越界补丁索引（`count` = 3，索引 5）⇒ 该 accessor 拒绝 ⇒ 该 mesh 跳过 ⇒ 整读 nullptr
    const auto bad_path = temp_path("asg_gltf_sparse_bad.gltf");
    const auto bad_bin_path = temp_path("asg_gltf_sparse_bad.bin");
    cleanup(bad_path);
    cleanup(bad_bin_path);
    {
        // 16 B：[0,1) 补丁索引 UNSIGNED_BYTE = [5]；[4,16) 补丁值 ×1 VEC3 = (7,7,7)
        std::vector<std::uint8_t> bad_bin(16u, 0u);
        bad_bin[0] = 5u;
        const float patch_value[3] = {7.0f, 7.0f, 7.0f};
        std::memcpy(bad_bin.data() + 4u, patch_value, sizeof(patch_value));
        std::ofstream out(bad_bin_path, std::ios::binary);
        REQUIRE(out.good());
        out.write(reinterpret_cast<const char*>(bad_bin.data()), static_cast<std::streamsize>(bad_bin.size()));
    }
    {
        std::ofstream out(bad_path, std::ios::binary);
        REQUIRE(out.good());
        out << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
               R"("nodes":[{"mesh":0}],)"
               R"("buffers":[{"uri":"asg_gltf_sparse_bad.bin","byteLength":16}],)"
               R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":1},)"
               R"({"buffer":0,"byteOffset":4,"byteLength":12}],)"
               R"("accessors":[{"componentType":5126,"type":"VEC3","count":3,)"
               R"("sparse":{"count":1,"indices":{"bufferView":0,"componentType":5121},)"
               R"("values":{"bufferView":1}}}],)"
               R"("meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}]})";
    }
    REQUIRE(asg::read_gltf(bad_path.string()) == nullptr);
    cleanup(bad_path);
    cleanup(bad_bin_path);
}

// ---------------------------------------------------------------------------
// ① 三角面片化：`mode` = 5（STRIP）/ 6（FAN）⇒ 按规范精确展开为三角形列表 ——
//    条带的绕序逐面交替，扇形恒为 `(0, i+1, i+2)`；0~3（点 / 线）不是三角拓扑 ⇒ 跳过。
// ② `GltfReadOptions::missing_normal`（默认 `None` = 不补）：`Smooth` = **顶点法线**（面法线面积
//    加权累加到共享顶点 ⇒ 顶点数不变）/ `Flat` = **面法线**（逐面一个法线 ⇒ 必须**拆点**成非索引几何）。
// 用一个"帐篷"（两个三角面共享 0 号与 3 号顶点）同时验证"累加"（Smooth 的共享顶点 ≠ 面法线）
// 与"逐面不同"（Flat 的 A / B 两组法线不同）。
// ---------------------------------------------------------------------------
TEST_CASE("io/gltf.h 三角面片化（strip/fan）+ 缺 NORMAL 补法线（顶点 / 面）", "[io][gltf]")
{
    const auto modes_path = temp_path("asg_gltf_modes.gltf");
    const auto modes_bin = temp_path("asg_gltf_modes.bin");
    cleanup(modes_path);
    cleanup(modes_bin);
    const auto tent_path = temp_path("asg_gltf_tent.gltf");
    const auto tent_bin = temp_path("asg_gltf_tent.bin");
    cleanup(tent_path);
    cleanup(tent_bin);

    // --- ① 三角面片化（56 B：4 顶点 + 4 索引）----------------------------------
    //   [ 0, 48) POSITION 4 × FLOAT VEC3（stride 12）：(0,0,0) (1,0,0) (1,1,0) (0,1,0)
    //   [48, 56) indices  4 × UNSIGNED_SHORT：[0, 1, 2, 3]
    std::vector<std::uint8_t> modes_bin_bytes(56u, 0u);
    const float quad[12] = {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f};
    std::memcpy(modes_bin_bytes.data(), quad, sizeof(quad));
    const std::uint16_t quad_indices[4] = {0u, 1u, 2u, 3u};
    std::memcpy(modes_bin_bytes.data() + 48u, quad_indices, sizeof(quad_indices));
    {
        std::ofstream out(modes_bin, std::ios::binary);
        REQUIRE(out.good());
        out.write(reinterpret_cast<const char*>(modes_bin_bytes.data()),
                  static_cast<std::streamsize>(modes_bin_bytes.size()));
    }
    {
        std::ofstream out(modes_path, std::ios::binary);
        REQUIRE(out.good());
        out << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0,1,2]}],)"
               R"("nodes":[{"mesh":0},{"mesh":1},{"mesh":2}],)"
               R"("buffers":[{"uri":"asg_gltf_modes.bin","byteLength":56}],)"
               R"("bufferViews":[)"
               R"({"buffer":0,"byteOffset":0,"byteLength":48,"byteStride":12},)"
               R"({"buffer":0,"byteOffset":48,"byteLength":8}],)"
               R"("accessors":[)"
               R"({"bufferView":0,"componentType":5126,"type":"VEC3","count":4},)"
               R"({"bufferView":1,"componentType":5123,"type":"SCALAR","count":4}],)"
               // mesh0 = STRIP、mesh1 = FAN、mesh2 = 无索引 STRIP（顶点序即隐式索引）
               R"("meshes":[)"
               R"({"primitives":[{"attributes":{"POSITION":0},"indices":1,"mode":5}]},)"
               R"({"primitives":[{"attributes":{"POSITION":0},"indices":1,"mode":6}]},)"
               R"({"primitives":[{"attributes":{"POSITION":0},"mode":5}]}]})";
    }

    const auto modes_root = asg::read_gltf(modes_path.string()).cast<asg::Group>();
    REQUIRE(modes_root != nullptr);
    REQUIRE(modes_root->children().size() == 3u);

    // STRIP [0,1,2,3] ⇒ (0,1,2) + (2,1,3)（第二面绕序交替）
    const auto strip = modes_root->children()[0].cast<asg::Geometry>();
    REQUIRE(strip != nullptr);
    const auto strip_indices = strip->indices.cast<asg::UShortArray>();
    REQUIRE(strip_indices != nullptr);
    REQUIRE(strip_indices->size() == 6u);
    REQUIRE((*strip_indices)[0] == 0u);
    REQUIRE((*strip_indices)[1] == 1u);
    REQUIRE((*strip_indices)[2] == 2u);
    REQUIRE((*strip_indices)[3] == 2u);
    REQUIRE((*strip_indices)[4] == 1u);
    REQUIRE((*strip_indices)[5] == 3u);

    // FAN [0,1,2,3] ⇒ (0,1,2) + (0,2,3)
    const auto fan = modes_root->children()[1].cast<asg::Geometry>();
    REQUIRE(fan != nullptr);
    const auto fan_indices = fan->indices.cast<asg::UShortArray>();
    REQUIRE(fan_indices != nullptr);
    REQUIRE(fan_indices->size() == 6u);
    REQUIRE((*fan_indices)[3] == 0u);
    REQUIRE((*fan_indices)[4] == 2u);
    REQUIRE((*fan_indices)[5] == 3u);

    // 无索引 STRIP ⇒ 隐式 0..3 ⇒ 三角形与上同
    const auto implicit_strip = modes_root->children()[2].cast<asg::Geometry>();
    REQUIRE(implicit_strip != nullptr);
    const auto implicit_indices = implicit_strip->indices.cast<asg::UShortArray>();
    REQUIRE(implicit_indices != nullptr);
    REQUIRE(implicit_indices->size() == 6u);
    REQUIRE((*implicit_indices)[4] == 1u);
    REQUIRE((*implicit_indices)[5] == 3u);

    cleanup(modes_path);
    cleanup(modes_bin);

    // --- ② 补法线（92 B：4 顶点 + UV + 6 索引 = 两个共享 0/3 号顶点的三角面）-----
    //   [ 0, 48) POSITION   4 × FLOAT VEC3：(0,0,0) (1,0,0) (0,1,0) (0.5,0.5,1)
    //   [48, 80) TEXCOORD_0 4 × FLOAT VEC2：(0,0) (1,0) (0,1) (0.5,0.5)
    //   [80, 92) indices    6 × UNSIGNED_SHORT：A = (0,1,3)、B = (0,3,2)
    // 期望面法线：A = normalize(0,−1,0.5)、B = normalize(−1,0,0.5)
    std::vector<std::uint8_t> tent_bytes(92u, 0u);
    const float tent_positions[12] = {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.5f, 0.5f, 1.0f};
    std::memcpy(tent_bytes.data(), tent_positions, sizeof(tent_positions));
    const float tent_uvs[8] = {0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.5f, 0.5f};
    std::memcpy(tent_bytes.data() + 48u, tent_uvs, sizeof(tent_uvs));
    const std::uint16_t tent_indices[6] = {0u, 1u, 3u, 0u, 3u, 2u};
    std::memcpy(tent_bytes.data() + 80u, tent_indices, sizeof(tent_indices));
    {
        std::ofstream out(tent_bin, std::ios::binary);
        REQUIRE(out.good());
        out.write(reinterpret_cast<const char*>(tent_bytes.data()),
                  static_cast<std::streamsize>(tent_bytes.size()));
    }
    {
        std::ofstream out(tent_path, std::ios::binary);
        REQUIRE(out.good());
        out << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],)"
               R"("nodes":[{"mesh":0}],)"
               R"("buffers":[{"uri":"asg_gltf_tent.bin","byteLength":92}],)"
               R"("bufferViews":[)"
               R"({"buffer":0,"byteOffset":0,"byteLength":48,"byteStride":12},)"
               R"({"buffer":0,"byteOffset":48,"byteLength":32,"byteStride":8},)"
               R"({"buffer":0,"byteOffset":80,"byteLength":12}],)"
               R"("accessors":[)"
               R"({"bufferView":0,"componentType":5126,"type":"VEC3","count":4},)"
               R"({"bufferView":1,"componentType":5126,"type":"VEC2","count":4},)"
               R"({"bufferView":2,"componentType":5123,"type":"SCALAR","count":6}],)"
               R"("meshes":[{"primitives":[)"
               R"({"attributes":{"POSITION":0,"TEXCOORD_0":1},"indices":2}]}]})";
    }

    const auto face_a = asg::normalize(asg::vec3(0.0f, -1.0f, 0.5f));
    const auto face_b = asg::normalize(asg::vec3(-1.0f, 0.0f, 0.5f));

    // 默认（`missing_normal = None`）⇒ 不补：无 NORMAL 属性就应该没有法线数组
    {
        const auto plain = asg::read_gltf(tent_path.string()).cast<asg::Geometry>();
        REQUIRE(plain != nullptr);
        REQUIRE(plain->normal_array == nullptr);
    }

    // Smooth（顶点法线）：顶点数不变；共享顶点 = 两个面法线的归一化之和，独享顶点 = 该面法线
    {
        asg::GltfReadOptions options;
        options.missing_normal = asg::GltfNormalSource::Smooth;
        const auto smooth = asg::read_gltf(tent_path.string(), options).cast<asg::Geometry>();
        REQUIRE(smooth != nullptr);
        const auto normals = smooth->normal_array.cast<asg::Vec3Array>();
        REQUIRE(normals != nullptr);
        REQUIRE(normals->size() == 4u);
        const auto shared = asg::normalize(face_a + face_b);
        REQUIRE(std::abs((*normals)[0].x - shared.x) < 1e-5f);
        REQUIRE(std::abs((*normals)[0].y - shared.y) < 1e-5f);
        REQUIRE(std::abs((*normals)[0].z - shared.z) < 1e-5f);
        REQUIRE(std::abs((*normals)[3].x - shared.x) < 1e-5f); // 3 号顶点同样被两面共享
        REQUIRE(std::abs((*normals)[1].x - face_a.x) < 1e-5f); // 独享 ⇒ 就是面法线
        REQUIRE(std::abs((*normals)[1].y - face_a.y) < 1e-5f);
        REQUIRE(std::abs((*normals)[2].x - face_b.x) < 1e-5f);
        REQUIRE(std::abs((*normals)[2].z - face_b.z) < 1e-5f);
    }

    // Flat（面法线）：拆点 ⇒ 6 顶点、索引清空、位置 / UV 按面复制、法线逐面相同
    {
        asg::GltfReadOptions options;
        options.missing_normal = asg::GltfNormalSource::Flat;
        const auto flat = asg::read_gltf(tent_path.string(), options).cast<asg::Geometry>();
        REQUIRE(flat != nullptr);
        REQUIRE(flat->indices == nullptr);
        const auto positions = flat->vertex_array.cast<asg::Vec3Array>();
        const auto normals = flat->normal_array.cast<asg::Vec3Array>();
        const auto uvs = flat->tex_coord_array.cast<asg::Vec2Array>();
        REQUIRE(positions != nullptr);
        REQUIRE(normals != nullptr);
        REQUIRE(uvs != nullptr);
        REQUIRE(positions->size() == 6u);
        REQUIRE(normals->size() == 6u);
        REQUIRE(uvs->size() == 6u);
        REQUIRE((*positions)[0].x == 0.0f);  // A 的第一个角 = 原 0 号顶点
        REQUIRE((*positions)[1].x == 1.0f);  // A 的第二个角 = 原 1 号顶点
        REQUIRE((*positions)[2].z == 1.0f);  // A 的第三个角 = 原 3 号顶点
        REQUIRE((*positions)[3].x == 0.0f);  // B 的第一个角 = 原 0 号顶点（拆点复制）
        REQUIRE((*positions)[5].y == 1.0f);  // B 的第三个角 = 原 2 号顶点
        REQUIRE((*uvs)[3].x == 0.0f);        // UV 随顶点一起复制
        REQUIRE((*uvs)[5].x == 0.0f);
        REQUIRE((*uvs)[5].y == 1.0f);
        REQUIRE(std::abs((*normals)[0].y - face_a.y) < 1e-5f); // 前三个角 = 面 A 法线
        REQUIRE(std::abs((*normals)[2].y - face_a.y) < 1e-5f);
        REQUIRE(std::abs((*normals)[3].x - face_b.x) < 1e-5f); // 后三个角 = 面 B 法线
        REQUIRE(std::abs((*normals)[5].z - face_b.z) < 1e-5f);
    }

    cleanup(tent_path);
    cleanup(tent_bin);
}
