// ---------------------------------------------------------------------------
// glTF 读入（"自身往返"判据的另一半，D90 / planning/gltf_export_modes.md §8）
//
// 定位：把**写出器产出的**东西重建为场景图（对称面见 gltf.h 的 `read_gltf` 注释）。
// 覆盖 = 写出器的覆盖面；**不猜**：遇到超出覆盖面的构造一律 warn + 跳过/失败（fail-closed）。
//
// 与写出器的共享契约（改一侧必须同步另一侧）：
//   - GLB 容器：12 B 头 + JSON chunk（**空格**补齐）+ BIN chunk（**0** 补齐）
//   - `buffers[0]`：有 `uri` ⇒ 外部 `.bin`（相对产物目录）；无 `uri` ⇒ GLB 的 BIN chunk
//   - `extras`：几何的 extras 挂在 **mesh** 上、节点的挂在 **node** 上（写出器如此）
//   - 保留键：`_pls_kinds`（由 `io/extras.h` 处理）+ `_pls_uuid`（本文件取出后**必须移除**，
//     否则它会变成一条元数据、破坏往返）
//   - ⚠️ **派生字段不读**：`shapes` / `boundingVolume` 由场景图算出，不是输入
// ---------------------------------------------------------------------------

#include <pls/io/gltf.h>

#include <pls/core/array.h>
#include <pls/core/asset.h>
#include <pls/io/extras.h>
#include <pls/io/logger.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>
#include <pls/nodes/matrix_transform.h>
#include <pls/state/material.h>

#include <rapidjson/document.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace pls
{
namespace
{

// 与写出器同一批常量（容器布局是**双向契约**：任一侧改动必须同步另一侧）
constexpr std::uint32_t kGlbMagic = 0x46546C67u;     // 'glTF'
constexpr std::uint32_t kGlbVersion2 = 2u;
constexpr std::uint32_t kGlbChunkJson = 0x4E4F534Au; // 'JSON'
constexpr std::uint32_t kGlbChunkBin = 0x004E4942u;  // 'BIN\0'

constexpr int kComponentFloat = 5126;         // FLOAT
constexpr int kComponentUnsignedShort = 5123; // UNSIGNED_SHORT
constexpr int kComponentUnsignedInt = 5125;   // UNSIGNED_INT

bool read_file_bytes(const Path& path, std::vector<std::uint8_t>& out)
{
    std::ifstream in(std::filesystem::path(path.native()), std::ios::binary);
    if (!in)
    {
        warn("read_gltf: 无法打开 '{}'", path.string());
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

std::uint32_t read_u32(const std::vector<std::uint8_t>& bytes, std::size_t offset)
{
    return static_cast<std::uint32_t>(bytes[offset])
           | (static_cast<std::uint32_t>(bytes[offset + 1]) << 8)
           | (static_cast<std::uint32_t>(bytes[offset + 2]) << 16)
           | (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

// 容器 → JSON 文本 +（GLB 的）BIN chunk 载荷。
bool load_container(const Path& filename, std::string& json_text, std::vector<std::uint8_t>& bin_chunk)
{
    std::vector<std::uint8_t> bytes;
    if (!read_file_bytes(filename, bytes) || bytes.size() < 4u)
    {
        warn("read_gltf: 文件为空或过短 '{}'", filename.string());
        return false;
    }

    const bool glb = bytes[0] == 'g' && bytes[1] == 'l' && bytes[2] == 'T' && bytes[3] == 'F';
    if (!glb)
    {
        json_text.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        return true;
    }

    if (bytes.size() < 20u || read_u32(bytes, 4) != kGlbVersion2)
    {
        warn("read_gltf: 只支持 GLB **v2** 容器（v3 = 2.1 形态，未实现）");
        return false;
    }
    if (read_u32(bytes, 8) != bytes.size())
    {
        warn("read_gltf: GLB 头部总长（{}）与文件大小（{}）不一致", read_u32(bytes, 8), bytes.size());
        return false;
    }

    bool have_json = false;
    std::size_t offset = 12u;
    while (offset + 8u <= bytes.size())
    {
        const std::uint32_t length = read_u32(bytes, offset);
        const std::uint32_t type = read_u32(bytes, offset + 4);
        const std::size_t data = offset + 8u;
        if (data + length > bytes.size())
        {
            warn("read_gltf: GLB chunk 长度越界");
            return false;
        }
        if (type == kGlbChunkJson)
        {
            // JSON chunk 用**空格**补齐 ⇒ 尾部空格是合法 JSON 空白，可直接当文本
            json_text.assign(reinterpret_cast<const char*>(bytes.data() + data), length);
            have_json = true;
        }
        else if (type == kGlbChunkBin)
        {
            bin_chunk.assign(bytes.begin() + static_cast<std::ptrdiff_t>(data),
                             bytes.begin() + static_cast<std::ptrdiff_t>(data + length));
        }
        offset = data + length;
    }
    if (!have_json)
    {
        warn("read_gltf: GLB 缺 JSON chunk");
    }
    return have_json;
}

class Reader
{
public:
    Reader(rapidjson::Document doc, std::vector<std::uint8_t> bin, Path dir) :
        doc_(std::move(doc)),
        bin_(std::move(bin)),
        dir_(std::move(dir))
    {
    }

    ref_ptr<Object> build();

private:
    ref_ptr<Data> build_accessor(rapidjson::SizeType index);
    ref_ptr<Geometry> build_mesh(rapidjson::SizeType index);
    ref_ptr<Material> build_material(rapidjson::SizeType index);
    ref_ptr<Node> build_node(rapidjson::SizeType index);
    void apply_extras(Asset& asset, const rapidjson::Value& object);

    rapidjson::Document doc_;
    std::vector<std::uint8_t> bin_;
    Path dir_;
    std::vector<ref_ptr<Material>> materials_;
    std::vector<ref_ptr<Geometry>> meshes_;
    std::vector<ref_ptr<Node>> nodes_;
    std::vector<std::uint8_t> building_; // 防环：1 = 正在建
};

ref_ptr<Data> Reader::build_accessor(rapidjson::SizeType index)
{
    if (!doc_.HasMember("accessors") || index >= doc_["accessors"].Size())
    {
        warn("read_gltf: accessor 索引 {} 越界", index);
        return nullptr;
    }
    const rapidjson::Value& accessor = doc_["accessors"][index];
    if (!accessor.HasMember("componentType") || !accessor.HasMember("type")
        || !accessor.HasMember("count"))
    {
        warn("read_gltf: accessor {} 缺 componentType / type / count", index);
        return nullptr;
    }
    const int component = accessor["componentType"].GetInt();
    const std::string type = accessor["type"].GetString();
    const std::size_t count = accessor["count"].GetUint64();
    if (count == 0u)
    {
        return nullptr;
    }
    if (!accessor.HasMember("bufferView"))
    {
        warn("read_gltf: accessor {} 无 bufferView（sparse 等形态不支持）", index);
        return nullptr;
    }
    const rapidjson::SizeType view_index = accessor["bufferView"].GetUint();
    if (!doc_.HasMember("bufferViews") || view_index >= doc_["bufferViews"].Size())
    {
        warn("read_gltf: accessor {} 的 bufferView 索引越界", index);
        return nullptr;
    }
    const rapidjson::Value& view = doc_["bufferViews"][view_index];
    if (view.HasMember("buffer") && view["buffer"].GetUint64() != 0u)
    {
        warn("read_gltf: 只支持单一 buffer（该 bufferView 指向 {}）", view["buffer"].GetUint64());
        return nullptr;
    }
    if (view.HasMember("byteStride") && view["byteStride"].GetUint64() != 0u)
    {
        warn("read_gltf: 不支持 byteStride（只支持紧凑排列）");
        return nullptr;
    }

    std::size_t offset = view.HasMember("byteOffset") ? view["byteOffset"].GetUint64() : 0u;
    if (accessor.HasMember("byteOffset"))
    {
        offset += accessor["byteOffset"].GetUint64();
    }
    const std::size_t view_length =
        view.HasMember("byteLength") ? view["byteLength"].GetUint64() : bin_.size();

    // 只支持写出器会产出的四组组合；其余 fail-closed（不猜）
    if (component == kComponentFloat && type == "VEC3")
    {
        const std::size_t need = count * 12u;
        if (offset + need > bin_.size() || need > view_length)
        {
            warn("read_gltf: accessor {} 越界（需要 {} 字节）", index, need);
            return nullptr;
        }
        auto array = Vec3Array::create(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            float values[3] = {0.0f, 0.0f, 0.0f};
            std::memcpy(values, bin_.data() + offset + i * 12u, sizeof(values));
            (*array)[i] = vec3(values[0], values[1], values[2]);
        }
        return array;
    }
    if (component == kComponentFloat && type == "VEC2")
    {
        const std::size_t need = count * 8u;
        if (offset + need > bin_.size() || need > view_length)
        {
            warn("read_gltf: accessor {} 越界（需要 {} 字节）", index, need);
            return nullptr;
        }
        auto array = Vec2Array::create(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            float values[2] = {0.0f, 0.0f};
            std::memcpy(values, bin_.data() + offset + i * 8u, sizeof(values));
            (*array)[i] = vec2(values[0], values[1]);
        }
        return array;
    }
    if (component == kComponentUnsignedShort && type == "SCALAR")
    {
        const std::size_t need = count * 2u;
        if (offset + need > bin_.size() || need > view_length)
        {
            warn("read_gltf: accessor {} 越界（需要 {} 字节）", index, need);
            return nullptr;
        }
        auto array = UShortArray::create(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            std::uint16_t value = 0u;
            std::memcpy(&value, bin_.data() + offset + i * 2u, sizeof(value));
            (*array)[i] = value;
        }
        return array;
    }
    if (component == kComponentUnsignedInt && type == "SCALAR")
    {
        const std::size_t need = count * 4u;
        if (offset + need > bin_.size() || need > view_length)
        {
            warn("read_gltf: accessor {} 越界（需要 {} 字节）", index, need);
            return nullptr;
        }
        auto array = UIntArray::create(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            std::uint32_t value = 0u;
            std::memcpy(&value, bin_.data() + offset + i * 4u, sizeof(value));
            (*array)[i] = value;
        }
        return array;
    }

    warn("read_gltf: 不支持的 accessor 组合（componentType={} type='{}'）", component, type);
    return nullptr;
}

void Reader::apply_extras(Asset& asset, const rapidjson::Value& object)
{
    if (!object.IsObject() || !object.HasMember("extras") || !object["extras"].IsObject())
    {
        return;
    }
    // `RemoveMember` 需要非 const ⇒ 该 Value 属于本函数独占的 `doc_`，此处只做"取出保留键"，
    // 不改变往返语义（保留键本就不是元数据条目）。
    rapidjson::Value& extras = const_cast<rapidjson::Value&>(object["extras"]);

    if (extras.HasMember(kExtrasUuidKey))
    {
        const rapidjson::Value& id = extras[kExtrasUuidKey];
        if (id.IsString())
        {
            const std::string text(id.GetString(), id.GetStringLength());
            if (!asset.set_uuid_text(text))
            {
                warn("read_gltf: `_pls_uuid` 不是合法 base64url（长度 / 字符表 / 填充位）⇒ 该身份已忽略");
            }
        }
        else
        {
            warn("read_gltf: `_pls_uuid` 不是字符串 ⇒ 该身份已忽略");
        }
        extras.RemoveMember(kExtrasUuidKey);
    }

    if (extras.MemberCount() == 0u)
    {
        return; // 只剩保留键（或本就空）⇒ 不建容器（与写出器"只在有内容时写 extras"对称）
    }
    read_extras(*asset.get_or_create_metadata(), extras);
}

ref_ptr<Material> Reader::build_material(rapidjson::SizeType index)
{
    if (index < materials_.size() && materials_[index] != nullptr)
    {
        return materials_[index];
    }
    if (!doc_.HasMember("materials") || index >= doc_["materials"].Size())
    {
        warn("read_gltf: material 索引 {} 越界", index);
        return nullptr;
    }

    const rapidjson::Value& value = doc_["materials"][index];
    auto material = Material::create();

    if (value.HasMember("pbrMetallicRoughness") && value["pbrMetallicRoughness"].IsObject())
    {
        const rapidjson::Value& pbr = value["pbrMetallicRoughness"];
        if (pbr.HasMember("baseColorFactor") && pbr["baseColorFactor"].IsArray()
            && pbr["baseColorFactor"].Size() == 4u)
        {
            auto* out = reinterpret_cast<float*>(&material->base_color_factor);
            for (rapidjson::SizeType i = 0; i < 4u; ++i)
            {
                out[i] = static_cast<float>(pbr["baseColorFactor"][i].GetDouble());
            }
        }
        if (pbr.HasMember("metallicFactor"))
        {
            material->metallic_factor = static_cast<float>(pbr["metallicFactor"].GetDouble());
        }
        if (pbr.HasMember("roughnessFactor"))
        {
            material->roughness_factor = static_cast<float>(pbr["roughnessFactor"].GetDouble());
        }
    }
    if (value.HasMember("emissiveFactor") && value["emissiveFactor"].IsArray()
        && value["emissiveFactor"].Size() == 3u)
    {
        auto* out = reinterpret_cast<float*>(&material->emissive_factor);
        for (rapidjson::SizeType i = 0; i < 3u; ++i)
        {
            out[i] = static_cast<float>(value["emissiveFactor"][i].GetDouble());
        }
    }
    if (value.HasMember("doubleSided"))
    {
        material->double_sided = value["doubleSided"].GetBool();
    }
    apply_extras(*material, value);

    materials_[index] = material;
    return material;
}

ref_ptr<Geometry> Reader::build_mesh(rapidjson::SizeType index)
{
    if (index < meshes_.size() && meshes_[index] != nullptr)
    {
        return meshes_[index];
    }
    if (!doc_.HasMember("meshes") || index >= doc_["meshes"].Size())
    {
        warn("read_gltf: mesh 索引 {} 越界", index);
        return nullptr;
    }
    const rapidjson::Value& mesh = doc_["meshes"][index];
    if (!mesh.HasMember("primitives") || !mesh["primitives"].IsArray()
        || mesh["primitives"].Size() == 0u)
    {
        warn("read_gltf: mesh {} 无 primitives", index);
        return nullptr;
    }
    if (mesh["primitives"].Size() > 1u)
    {
        warn("read_gltf: mesh {} 有 {} 个 primitive ⇒ 只读第一个（写出器只产单 primitive）",
             index, mesh["primitives"].Size());
    }

    const rapidjson::Value& primitive = mesh["primitives"][0];
    if (!primitive.HasMember("attributes") || !primitive["attributes"].IsObject())
    {
        warn("read_gltf: mesh {} 的 primitive 缺 attributes", index);
        return nullptr;
    }
    const rapidjson::Value& attributes = primitive["attributes"];
    if (!attributes.HasMember("POSITION"))
    {
        warn("read_gltf: mesh {} 的 primitive 无 POSITION", index);
        return nullptr;
    }

    auto geometry = Geometry::create();
    geometry->vertex_array = build_accessor(attributes["POSITION"].GetUint());
    if (geometry->vertex_array == nullptr)
    {
        warn("read_gltf: mesh {} 的 POSITION 读取失败", index);
        return nullptr;
    }
    if (attributes.HasMember("NORMAL"))
    {
        geometry->normal_array = build_accessor(attributes["NORMAL"].GetUint());
    }
    if (attributes.HasMember("TEXCOORD_0"))
    {
        geometry->tex_coord_array = build_accessor(attributes["TEXCOORD_0"].GetUint());
    }
    if (attributes.HasMember("COLOR_0"))
    {
        geometry->color_array = build_accessor(attributes["COLOR_0"].GetUint());
    }
    if (primitive.HasMember("indices"))
    {
        geometry->indices = build_accessor(primitive["indices"].GetUint());
    }
    if (primitive.HasMember("material"))
    {
        geometry->material = build_material(primitive["material"].GetUint());
    }
    // ⚠️ 对称约定：写出器把**几何**的 extras 挂在 `mesh` 上（不是 node）
    apply_extras(*geometry, mesh);

    meshes_[index] = geometry;
    return geometry;
}

ref_ptr<Node> Reader::build_node(rapidjson::SizeType index)
{
    if (index >= nodes_.size())
    {
        warn("read_gltf: node 索引 {} 越界", index);
        return nullptr;
    }
    if (nodes_[index] != nullptr)
    {
        return nodes_[index];
    }
    if (building_[index] != 0u)
    {
        warn("read_gltf: node {} 形成环（规范禁止）⇒ 已断开", index);
        return nullptr;
    }
    building_[index] = 1u;

    const rapidjson::Value& value = doc_["nodes"][index];
    ref_ptr<Node> node;
    ref_ptr<Group> group; // 能挂 children 的容器

    if (value.HasMember("matrix"))
    {
        auto transform = MatrixTransform::create();
        if (value["matrix"].IsArray() && value["matrix"].Size() == 16u)
        {
            auto* out = reinterpret_cast<float*>(&transform->matrix);
            for (rapidjson::SizeType i = 0; i < 16u; ++i)
            {
                out[i] = static_cast<float>(value["matrix"][i].GetDouble());
            }
        }
        else
        {
            warn("read_gltf: node {} 的 matrix 不是 16 个数 ⇒ 按单位变换处理", index);
        }
        node = transform;
        group = transform;

        if (value.HasMember("mesh"))
        {
            // 规范允许 node 同时有 matrix 与 mesh（写出器自己不出这种形态）⇒ 几何挂到该变换之下
            if (auto geometry = build_mesh(value["mesh"].GetUint()); geometry != nullptr)
            {
                transform->add_child(geometry);
            }
        }
    }
    else if (value.HasMember("mesh"))
    {
        node = build_mesh(value["mesh"].GetUint());
    }
    else
    {
        auto plain = Group::create();
        node = plain;
        group = plain;
    }

    if (node == nullptr)
    {
        building_[index] = 0u;
        return nullptr;
    }

    if (value.HasMember("children") && value["children"].IsArray())
    {
        if (group == nullptr)
        {
            warn("read_gltf: node {} 是几何叶子却带 children ⇒ children 已忽略", index);
        }
        else
        {
            for (const auto& child : value["children"].GetArray())
            {
                if (auto child_node = build_node(child.GetUint()); child_node != nullptr)
                {
                    group->add_child(child_node);
                }
            }
        }
    }

    apply_extras(static_cast<Asset&>(*node), value);
    nodes_[index] = node;
    building_[index] = 0u;
    return node;
}

ref_ptr<Object> Reader::build()
{
    const rapidjson::SizeType node_count =
        (doc_.HasMember("nodes") && doc_["nodes"].IsArray()) ? doc_["nodes"].Size() : 0u;
    nodes_.assign(node_count, nullptr);
    building_.assign(node_count, 0u);
    if (doc_.HasMember("meshes") && doc_["meshes"].IsArray())
    {
        meshes_.assign(doc_["meshes"].Size(), nullptr);
    }
    if (doc_.HasMember("materials") && doc_["materials"].IsArray())
    {
        materials_.assign(doc_["materials"].Size(), nullptr);
    }

    if (node_count == 0u)
    {
        warn("read_gltf: 文件里没有 nodes");
        return nullptr;
    }
    if (!doc_.HasMember("scenes") || !doc_["scenes"].IsArray() || doc_["scenes"].Size() == 0u)
    {
        warn("read_gltf: 缺 scenes ⇒ 无法确定根节点");
        return nullptr;
    }
    rapidjson::SizeType scene_index = 0u;
    if (doc_.HasMember("scene") && doc_["scene"].IsUint())
    {
        scene_index = doc_["scene"].GetUint();
    }
    if (scene_index >= doc_["scenes"].Size())
    {
        warn("read_gltf: scene 索引 {} 越界 ⇒ 取 0", scene_index);
        scene_index = 0u;
    }
    const rapidjson::Value& scene = doc_["scenes"][scene_index];
    if (!scene.HasMember("nodes") || !scene["nodes"].IsArray() || scene["nodes"].Size() == 0u)
    {
        warn("read_gltf: scene {} 没有 nodes", scene_index);
        return nullptr;
    }

    if (scene["nodes"].Size() == 1u)
    {
        return build_node(scene["nodes"][0].GetUint());
    }
    // 多根 ⇒ 包一层（写出器只产单根；这里容错而非失败）
    auto root = Group::create();
    for (const auto& child : scene["nodes"].GetArray())
    {
        if (auto node = build_node(child.GetUint()); node != nullptr)
        {
            root->add_child(node);
        }
    }
    return root;
}

} // namespace

ref_ptr<Object> read_gltf(const Path& filename)
{
    std::string json_text;
    std::vector<std::uint8_t> bin_chunk;
    if (!load_container(filename, json_text, bin_chunk))
    {
        return nullptr;
    }

    rapidjson::Document doc;
    doc.Parse(json_text.c_str(), json_text.size());
    if (doc.HasParseError() || !doc.IsObject())
    {
        warn("read_gltf: JSON 解析失败（offset {}）或根不是对象",
             static_cast<std::size_t>(doc.GetErrorOffset()));
        return nullptr;
    }
    if (!doc.HasMember("asset") || !doc["asset"].IsObject() || !doc["asset"].HasMember("version"))
    {
        warn("read_gltf: 缺 `asset.version`");
        return nullptr;
    }
    const std::string version = doc["asset"]["version"].GetString();
    if (version != "2.0" && version != "2.1")
    {
        warn("read_gltf: 只支持 asset.version 2.0 / 2.1，当前 '{}'", version);
        return nullptr;
    }

    // 二进制载荷：`buffers[0].uri` 有 ⇒ 外部文件（相对**产物目录**）；无 ⇒ GLB 的 BIN chunk
    //（规范：无 `uri` ⇒ GLB MUST 含一个 BIN chunk）
    std::vector<std::uint8_t> bin;
    if (doc.HasMember("buffers") && doc["buffers"].IsArray() && doc["buffers"].Size() > 0u)
    {
        const rapidjson::Value& buffer = doc["buffers"][0];
        if (buffer.HasMember("uri"))
        {
            const Path bin_path = file_path(filename) / Path(buffer["uri"].GetString());
            if (!read_file_bytes(bin_path, bin))
            {
                return nullptr;
            }
        }
        else if (!bin_chunk.empty())
        {
            bin = std::move(bin_chunk);
        }
        else
        {
            warn("read_gltf: `buffers[0]` 无 `uri` 但文件里没有 GLB BIN chunk");
            return nullptr;
        }
        if (buffer.HasMember("byteLength") && buffer["byteLength"].GetUint64() > bin.size())
        {
            warn("read_gltf: `buffers[0].byteLength`（{}）超出实际载荷（{}）",
                 buffer["byteLength"].GetUint64(), bin.size());
            return nullptr;
        }
    }

    Reader reader(std::move(doc), std::move(bin), file_path(filename));
    return reader.build();
}

} // namespace pls
