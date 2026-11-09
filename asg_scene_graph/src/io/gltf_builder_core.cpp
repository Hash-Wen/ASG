#include "gltf_builder_internal.h"

// 文档脚手架（JSON 数组 / buffer bytes / bufferView）+ accessor 构造（含 4B 对齐、min/max）
// （v7 结构治理 阶段 2：写侧按职责分文件，`gltf.cpp` 只留 `write_gltf` 入口。）

namespace asg
{
namespace io_detail
{

rapidjson::Value& Builder::array(const char* key)
{
    if (!doc_.HasMember(key))
    {
        doc_.AddMember(rapidjson::Value(key, alloc()), rapidjson::Value(rapidjson::kArrayType), alloc());
    }
    return doc_[key];
}

std::string Builder::json() const
{
    rapidjson::StringBuffer buffer;
    if (options_.pretty_json)
    {
        rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
        writer.SetIndent(' ', 2);
        doc_.Accept(writer);
    }
    else
    {
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        doc_.Accept(writer);
    }
    return std::string(buffer.GetString(), buffer.GetSize());
}

bool Builder::build(const ref_ptr<Object>& root)
{
    doc_.SetObject();

    rapidjson::Value asset(rapidjson::kObjectType);
    // 版本号写在**它该在的地方**（`asset.version`）：档位名不带 2.0/2.1（见设计稿 §2）
    const char* version = options_.profile == GltfProfile::Native ? kVersionNative : kVersionCompat;
    asset.AddMember("version", rapidjson::Value(version, alloc()), alloc());
    asset.AddMember("generator", rapidjson::Value(generator_.c_str(), alloc()), alloc());
    doc_.AddMember("asset", asset, alloc());

    const auto* node = root != nullptr ? dynamic_cast<const Node*>(root.get()) : nullptr;
    if (node == nullptr)
    {
        warn("write_gltf: 根对象必须是场景节点（Node 派生），当前为 '{}'",
             root != nullptr ? root->class_name() : "<空>");
        return false;
    }

    const int root_index = build_node(*node);
    if (root_index < 0)
    {
        warn("write_gltf: 根节点不可导出，已中止（无任何节点写出）");
        return false;
    }

    // v7 `V7.5`：动画必须在**节点写出之后**（通道的 `target.node` 要用新索引）。
    // v7 往返 R1：蒙皮必须在**节点全部写出之后**（`skins[].joints` 要用节点索引）。
    write_skins();
    write_animations(*node);

    rapidjson::Value scene_nodes(rapidjson::kArrayType);
    scene_nodes.PushBack(rapidjson::Value(root_index), alloc());
    rapidjson::Value scene(rapidjson::kObjectType);
    scene.AddMember("nodes", scene_nodes, alloc());
    rapidjson::Value scenes(rapidjson::kArrayType);
    scenes.PushBack(scene, alloc());
    doc_.AddMember("scenes", scenes, alloc());
    doc_.AddMember("scene", rapidjson::Value(0), alloc());

    // 用到扩展 ⇒ 根级 `extensionsUsed` **必须**声明（实测：缺声明报 2 个 error）。
    // ⚠️ `extensionsRequired` **不写**：灯与节点可见性都是"可忽略扩展"（viewer 不认识它照样
    //    能显示几何），按规范语义写进 required 会让"不支持该扩展的 viewer **必须拒绝整个
    //    文件**" ⇒ 反而更不可读。`GltfWriteOptions::extensions_required` 留给将来真正必需的
    //    扩展（当前无）。
    // 顺序固定（**字母序**：`EXT_` < `KHR_`，同前缀内按字母）⇒ 同一场景两次导出逐字节一致。
    // 两个第二源扩展**互斥**（`image_codec` 是单值枚举）⇒ `KHR_texture_basisu` 落在 KHR 段末尾
    //（`KHR_node_visibility` < `KHR_texture_basisu`），任一档都不会破坏字母序。
    if (!lights_.empty() || emissive_strength_used_ || sheen_used_ || unlit_used_
        || clearcoat_used_ || ior_used_ || specular_used_ // v8 主线二（2026-11-05）
        || texture_transform_used_ || visibility_used_ || second_source_used_
        || instancing_used_)
    {
        rapidjson::Value used(rapidjson::kArrayType);
        if (instancing_used_)
        {
            used.PushBack(rapidjson::Value(kInstancingExtension, alloc()), alloc()); // EXT_mesh_… < EXT_texture_…
        }
        if (second_source_used_ && options_.image_codec == GltfImageCodec::WebP)
        {
            used.PushBack(rapidjson::Value(kTextureWebpExtension, alloc()), alloc());
        }
        if (!lights_.empty())
        {
            used.PushBack(rapidjson::Value(kLightsExtension, alloc()), alloc());
        }
        // v8 主线二（2026-11-05）：字母序 = clearcoat < emissive_strength < ior < sheen < specular < unlit。
        if (clearcoat_used_)
        {
            used.PushBack(rapidjson::Value(kClearcoatExtension, alloc()), alloc());
        }
        if (emissive_strength_used_)
        {
            used.PushBack(rapidjson::Value(kEmissiveStrengthExtension, alloc()), alloc());
        }
        if (ior_used_)
        {
            used.PushBack(rapidjson::Value(kIorExtension, alloc()), alloc());
        }
        if (sheen_used_)
        {
            used.PushBack(rapidjson::Value(kSheenExtension, alloc()), alloc()); // ior < sheen < specular
        }
        if (specular_used_)
        {
            used.PushBack(rapidjson::Value(kSpecularExtension, alloc()), alloc()); // sheen < specular < unlit
        }
        if (unlit_used_)
        {
            used.PushBack(rapidjson::Value(kUnlitExtension, alloc()), alloc()); // KHR_materials_unlit > KHR_node_visibility
        }
        if (visibility_used_)
        {
            used.PushBack(rapidjson::Value(kNodeVisibilityExtension, alloc()), alloc());
        }
        if (texture_transform_used_)
        {
            used.PushBack(rapidjson::Value(kTextureTransformExtension, alloc()), alloc()); // KHR_texture_basisu < KHR_texture_transform
        }
        if (second_source_used_ && options_.image_codec == GltfImageCodec::Ktx2)
        {
            used.PushBack(rapidjson::Value(kTextureBasisuExtension, alloc()), alloc());
        }
        doc_.AddMember("extensionsUsed", used, alloc());
    }

    // `buffers` 在**遍历结束后**才加：此刻才知道二进制载荷是否为空
    //（空则整段省略 —— 规范 `minItems: 1` 不允许空数组）。
    if (!bin_.empty())
    {
        // 末尾补齐到 4 字节：`append_bytes` 只保证**每次追加的起始**对齐，末段长度可能不是
        // 4 的倍数；整体补齐可让 `byteLength` 与"按 4 对齐"的读法都无歧义（GLB 的 BIN chunk
        // 本身也要求 4 对齐 ⇒ 同一份载荷两处通用）。
        while (bin_.size() % 4 != 0)
        {
            bin_.push_back(0);
        }
        rapidjson::Value buffer(rapidjson::kObjectType);
        buffer.AddMember("byteLength", rapidjson::Value(static_cast<std::uint64_t>(bin_.size())), alloc());
        // `uri` 三形态：
        //   External ⇒ 旁路 `.bin` 的相对文件名；Embedded ⇒ **Data URI**（此处才生成：需要完整
        //   载荷；内联的就是这份载荷、与上面的 `byteLength` **同源** ⇒ 满足实测到的
        //   "`byteLength` 必须等于解码字节数"约束）；Binary（GLB）⇒ 不写 `uri`（即 BIN chunk）。
        const std::string uri =
            embedded_ ? kEmbeddedUriPrefix + detail::base64_encode(bin_.data(), bin_.size()) : bin_uri_;
        if (!uri.empty())
        {
            buffer.AddMember("uri", rapidjson::Value(uri.c_str(), alloc()), alloc());
        }
        array("buffers").PushBack(buffer, alloc());
    }
    return true;
}

std::size_t Builder::append_bytes(const void* data, std::size_t size)
{
    while (bin_.size() % 4 != 0)
    {
        bin_.push_back(0); // 4 字节对齐（bufferView 起始偏移的对齐要求）
    }
    const std::size_t offset = bin_.size();
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    bin_.insert(bin_.end(), bytes, bytes + size);
    return offset;
}

int Builder::add_buffer_view(std::size_t offset, std::size_t length, int target)
{
    rapidjson::Value view(rapidjson::kObjectType);
    view.AddMember("buffer", rapidjson::Value(0), alloc());
    view.AddMember("byteOffset", rapidjson::Value(static_cast<std::uint64_t>(offset)), alloc());
    view.AddMember("byteLength", rapidjson::Value(static_cast<std::uint64_t>(length)), alloc());
    view.AddMember("target", rapidjson::Value(target), alloc());
    array("bufferViews").PushBack(view, alloc());
    return static_cast<int>(doc_["bufferViews"].Size()) - 1;
}

int Builder::build_accessor(const Data& data, bool indices)
{
    for (std::size_t i = 0; i < accessors_.size(); ++i)
    {
        if (accessors_[i] == AccessorKey{&data, indices})
        {
            return static_cast<int>(i);
        }
    }

    const std::size_t bytes = data.data_size();
    const std::size_t count = data.value_count();
    const std::size_t element = data.value_size();
    if (bytes == 0 || count == 0 || data.data_pointer() == nullptr)
    {
        warn("write_gltf: 空数据数组（{} 字节 / {} 元素），已跳过", bytes, count);
        return -1;
    }

    rapidjson::Value accessor(rapidjson::kObjectType);
    if (indices)
    {
        // 索引：2 字节 → UNSIGNED_SHORT / 4 字节 → UNSIGNED_INT（规范只允许这两种）。
        if (element != 2 && element != 4)
        {
            warn("write_gltf: 索引元素宽 {} 字节不受支持（需 2 或 4），已跳过", element);
            return -1;
        }
        accessor.AddMember("componentType",
                           rapidjson::Value(element == 2 ? kComponentUnsignedShort : kComponentUnsignedInt),
                           alloc());
        accessor.AddMember("type", rapidjson::Value("SCALAR", alloc()), alloc());
    }
    else
    {
        // 顶点属性：出 float 的 vec2/vec3/vec4（glTF 允许归一化整型，首期不做）。
        // ⚠️ `VEC4` 只有**逐实例 `ROTATION`**（`EXT_mesh_gpu_instancing`）在用 —— 它是四元数，
        //    四个分量全都要（与读侧 `keep_vec4` 对称）。
        if (element != 8 && element != 12 && element != 16)
        {
            warn("write_gltf: 顶点属性元素宽 {} 字节不受支持（首期只出 float vec2/vec3/vec4），已跳过", element);
            return -1;
        }
        accessor.AddMember("componentType", rapidjson::Value(kComponentFloat), alloc());
        accessor.AddMember("type",
                           rapidjson::Value(element == 8 ? "VEC2" : element == 16 ? "VEC4" : "VEC3", alloc()),
                           alloc());
    }
    accessor.AddMember("count", rapidjson::Value(static_cast<std::uint64_t>(count)), alloc());
    accessor.AddMember("bufferView",
                       rapidjson::Value(add_buffer_view(append_bytes(data.data_pointer(), bytes), bytes,
                                                        indices ? kTargetElementArrayBuffer : kTargetArrayBuffer)),
                       alloc());

    // POSITION 必须带 `min`/`max`（规范要求）⇒ vec3 顶点属性一律算（对 NORMAL/TEXCOORD 无害）。
    if (!indices && element == 12)
    {
        float lo[3] = {0.0f, 0.0f, 0.0f};
        float hi[3] = {0.0f, 0.0f, 0.0f};
        local_bounds(data, lo, hi); // 与 `boundingVolume` 同口径（同一份 min/max）
        rapidjson::Value min_value(rapidjson::kArrayType);
        rapidjson::Value max_value(rapidjson::kArrayType);
        for (int c = 0; c < 3; ++c)
        {
            min_value.PushBack(rapidjson::Value(static_cast<double>(lo[c])), alloc());
            max_value.PushBack(rapidjson::Value(static_cast<double>(hi[c])), alloc());
        }
        accessor.AddMember("min", min_value, alloc());
        accessor.AddMember("max", max_value, alloc());
    }

    array("accessors").PushBack(accessor, alloc());
    accessors_.push_back(AccessorKey{&data, indices});
    return static_cast<int>(doc_["accessors"].Size()) - 1;
}

int Builder::build_float_accessor(const float* values, std::size_t count, std::size_t components,
                                  const char* type_name)
{
    if (values == nullptr || count == 0u || components == 0u || components > 4u)
    {
        return -1;
    }

    const std::size_t bytes = count * components * sizeof(float);
    const std::size_t offset = append_bytes(values, bytes);

    // ⚠️ 动画数据的 `bufferView` **不能带 `target`**（规范只允许 ARRAY_BUFFER / ELEMENT_ARRAY_BUFFER，
    // 动画数据两者都不是）。故这里单独构造，不复用 `add_buffer_view`（它无条件写 target）。
    rapidjson::Value view(rapidjson::kObjectType);
    view.AddMember("buffer", rapidjson::Value(0), alloc());
    view.AddMember("byteOffset", rapidjson::Value(static_cast<std::uint64_t>(offset)), alloc());
    view.AddMember("byteLength", rapidjson::Value(static_cast<std::uint64_t>(bytes)), alloc());
    array("bufferViews").PushBack(view, alloc());
    const int view_index = static_cast<int>(doc_["bufferViews"].Size()) - 1;

    // min/max：**时间轴是规范强制要求**（`sampler.input` 必须带），值轴一并给出便于校验。
    float lo[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float hi[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    for (std::size_t c = 0; c < components; ++c)
    {
        lo[c] = values[c];
        hi[c] = values[c];
    }
    for (std::size_t i = 1; i < count; ++i)
    {
        for (std::size_t c = 0; c < components; ++c)
        {
            const float v = values[i * components + c];
            lo[c] = v < lo[c] ? v : lo[c];
            hi[c] = v > hi[c] ? v : hi[c];
        }
    }

    rapidjson::Value accessor(rapidjson::kObjectType);
    accessor.AddMember("bufferView", rapidjson::Value(view_index), alloc());
    accessor.AddMember("componentType", rapidjson::Value(kComponentFloat), alloc());
    accessor.AddMember("count", rapidjson::Value(static_cast<std::uint64_t>(count)), alloc());
    accessor.AddMember("type", rapidjson::Value(type_name, alloc()), alloc());
    rapidjson::Value min_values(rapidjson::kArrayType);
    rapidjson::Value max_values(rapidjson::kArrayType);
    for (std::size_t c = 0; c < components; ++c)
    {
        min_values.PushBack(rapidjson::Value(lo[c]), alloc());
        max_values.PushBack(rapidjson::Value(hi[c]), alloc());
    }
    accessor.AddMember("min", min_values, alloc());
    accessor.AddMember("max", max_values, alloc());

    array("accessors").PushBack(accessor, alloc());
    return static_cast<int>(doc_["accessors"].Size()) - 1;
}

int Builder::build_mat4_accessor(const float* values, std::size_t count)
{
    // 逆绑定矩阵：`count` 个 `mat4`（每个 16 个 float，**列主序**，与读侧原样一致）。
    if (values == nullptr || count == 0u)
    {
        return -1;
    }
    const std::size_t bytes = count * 16u * sizeof(float);
    const std::size_t offset = append_bytes(values, bytes);

    rapidjson::Value view(rapidjson::kObjectType);
    view.AddMember("buffer", rapidjson::Value(0), alloc());
    view.AddMember("byteOffset", rapidjson::Value(static_cast<std::uint64_t>(offset)), alloc());
    view.AddMember("byteLength", rapidjson::Value(static_cast<std::uint64_t>(bytes)), alloc());
    array("bufferViews").PushBack(view, alloc());
    const int view_index = static_cast<int>(doc_["bufferViews"].Size()) - 1;

    rapidjson::Value accessor(rapidjson::kObjectType);
    accessor.AddMember("bufferView", rapidjson::Value(view_index), alloc());
    accessor.AddMember("componentType", rapidjson::Value(kComponentFloat), alloc());
    accessor.AddMember("count", rapidjson::Value(static_cast<std::uint64_t>(count)), alloc());
    accessor.AddMember("type", rapidjson::Value("MAT4", alloc()), alloc());
    // `min`/`max` 对 MAT4 **不是**规范要求（只对 `sampler.input` 与 POSITION 强制）⇒ 不写，避免噪声。

    array("accessors").PushBack(accessor, alloc());
    return static_cast<int>(doc_["accessors"].Size()) - 1;
}

int Builder::build_ubyte4_accessor(const float* values, std::size_t count)
{
    // `JOINTS_0`：规范只允许 `UNSIGNED_BYTE` / `UNSIGNED_SHORT`
    // ⇒ 不能走 `build_accessor`（它按源数组类型写 FLOAT，那是**非法**的）。
    // 源是 `Vec4Array`（float 承载的整数索引）⇒ 这里按 `[0,255]` 截断成 ubyte。
    if (values == nullptr || count == 0u)
    {
        return -1;
    }
    std::vector<std::uint8_t> packed(count * 4u, 0u);
    for (std::size_t i = 0; i < count * 4u; ++i)
    {
        const float v = values[i];
        packed[i] = static_cast<std::uint8_t>(v <= 0.0f ? 0.0f : (v >= 255.0f ? 255.0f : v));
    }

    const std::size_t bytes = packed.size();
    const std::size_t offset = append_bytes(packed.data(), bytes);

    // 顶点属性 ⇒ `bufferView.target` 必须是 ARRAY_BUFFER（`add_buffer_view` 已按此写）。
    const int view_index = add_buffer_view(offset, bytes, kTargetArrayBuffer);

    rapidjson::Value accessor(rapidjson::kObjectType);
    accessor.AddMember("bufferView", rapidjson::Value(view_index), alloc());
    accessor.AddMember("componentType", rapidjson::Value(5121), alloc()); // UNSIGNED_BYTE
    accessor.AddMember("count", rapidjson::Value(static_cast<std::uint64_t>(count)), alloc());
    accessor.AddMember("type", rapidjson::Value("VEC4", alloc()), alloc());

    array("accessors").PushBack(accessor, alloc());
    return static_cast<int>(doc_["accessors"].Size()) - 1;
}

void Builder::add_extras(rapidjson::Value& object, const Asset& source)
{
    rapidjson::Value extras;
    bool has_extras = false;

    const Metadata* metadata = source.metadata();
    if (metadata != nullptr && !metadata->empty())
    {
        write_extras(*metadata, extras, alloc()); // D94 通道（含保留键 `_asg_kinds` ⇒ 往返保真）
        has_extras = true;
    }

    // `Native`（2.1）档：稳定身份落 `extras` —— **保留键 `_asg_uuid`**（base64url 无补齐 = 22 字符）。
    // ⚠️ 2.1 draft **没有 `uid` 字段**（已核七处 schema + 对象模型全文）⇒ 只能走 extras；
    //    `Compat`（2.0）档**不写**（D95 §7.1：2.0 不需要身份）；对象未设 uuid 时也不写
    //    （导出**绝不自动生成** —— 自动生成会让每次产物不同、破坏逐字节对拍）。
    if (options_.profile == GltfProfile::Native && source.has_uuid())
    {
        if (!has_extras)
        {
            extras.SetObject(); // 无元数据表时也要有载体（只放保留键）
            has_extras = true;
        }
        const std::string id_text = source.uuid_text();
        extras.AddMember(rapidjson::Value(kExtrasUuidKey, alloc()),
                         rapidjson::Value(id_text.c_str(), alloc()), alloc());
    }

    if (has_extras)
    {
        object.AddMember("extras", extras, alloc());
    }
}

} // namespace io_detail
} // namespace asg