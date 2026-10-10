// ---------------------------------------------------------------------------
// glTF 读入（"自身往返"判据的另一半，D90 / planning/gltf_export_modes.md §8）
//
// 定位：把**写出器产出的**东西重建为场景图（对称面见 gltf.h 的 `read_gltf` 注释）。
// 覆盖 = 写出器的覆盖面；**不猜**：遇到超出覆盖面的构造一律 warn + 跳过/失败（fail-closed）。
//
// 与写出器的共享契约（改一侧必须同步另一侧）：
//   - GLB 容器：12 B 头 + JSON chunk（**空格**补齐）+ BIN chunk（**0** 补齐）
//   - `buffers[0]`：`uri` 以 `data:` 开头 ⇒ **Data URI**（`{Compat, Embedded}`，base64 内联）；
//     其它 `uri` ⇒ 外部 `.bin`（相对产物目录）；无 `uri` ⇒ GLB 的 BIN chunk
//   - `extras`：几何的 extras 挂在 **mesh** 上、节点的挂在 **node** 上（写出器如此）
//   - 保留键：`_asg_kinds`（由 `io/extras.h` 处理）+ `_asg_uuid`（本文件取出后**必须移除**，
//     否则它会变成一条元数据、破坏往返）
//   - ⚠️ **派生字段不读**：`shapes` / `boundingVolume` 由场景图算出，不是输入
//   - 灯：根级 `extensions.KHR_lights_punctual.lights[]` 是**共享资源** ⇒ 每个引用节点
//     各 clone 一份（`Light` 是场景图**节点**，单父）；节点自身的 `translation` / `rotation`
//     即灯的位置 / 朝向（规范：灯位置 = 节点原点、灯方向 = 节点本地 **−Z**）
// ---------------------------------------------------------------------------

#include <asg/io/gltf.h>

#include <asg/app/camera.h> // 相机节点（glTF 核心 `cameras[]` + `node.camera`）
#include <asg/core/array.h>
#include <asg/core/asset.h>
#include <asg/io/extras.h>
#include <asg/io/logger.h>

#include "base64.h"      // 图片自己的 data URI（`data:image/png;base64,…`）解码
#include "image_codec.h" // 图片字节 → `Image`（与写侧同一份实现）
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/maths/quat.h> // 灯节点 `rotation` ⇒ 灯方向（旋转本地 −Z）
#include <asg/nodes/matrix_transform.h>
#include <asg/state/light.h> // 根级 `KHR_lights_punctual.lights[]` ⇒ 灯模板
#include <asg/state/material.h>

#include "base64.h" // Data URI（`{Compat, Embedded}`）解码；与 extras 的 BLOB 共用同一实现

#include <rapidjson/document.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace asg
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

// 灯扩展（与写出器同名同义 —— 契约两侧必须同步；形态与取值域见 `io/gltf.cpp` 常量区注释）
constexpr const char* kLightsExtension = "KHR_lights_punctual";

// 节点可见性扩展（与写出器同名同义）：`node.extensions.KHR_node_visibility.visible = false`
// ⇒ 清掉 `mask_visible` 位（语义 = 隐藏该节点及其整棵子树，与 asg 剪枝同义）。
constexpr const char* kNodeVisibilityExtension = "KHR_node_visibility";

// 自发光强度扩展（v6 批次 2 步骤 1，glTF **2.1 合规必需**）：
// `material.extensions.KHR_materials_emissive_strength.emissiveStrength`（number，**默认 1.0**）
// ⇒ 存进 `Material::emissive_strength`（渲染层在取值口折进系数，见 `material_util.h`）。
constexpr const char* kEmissiveStrengthExtension = "KHR_materials_emissive_strength";

// 本仓**已支持**（语义读得回来）的扩展名 —— `extensionsRequired` / `extensionsUsed` 的判定
// 与提示都以此为准：required 含不支持的 ⇒ 拒绝读取；used 里不支持的 ⇒ 提示一次（几何仍照读）。
constexpr const char* kSupportedExtensions[] = {kLightsExtension, kNodeVisibilityExtension,
                                                kEmissiveStrengthExtension};

bool is_supported_extension(const char* name)
{
    for (const char* supported : kSupportedExtensions)
    {
        if (std::string(name) == supported)
        {
            return true;
        }
    }
    return false;
}

// Data URI 缓冲区（`{Compat, Embedded}`：`data:[<mime>];base64,<载荷>`；形态与实测见 `io/gltf.cpp`）
constexpr const char* kDataUriPrefix = "data:";
constexpr const char* kBase64Marker = ";base64,";

// 相机（glTF 核心 `cameras[]`；本侧只读**对称透视** —— 投影反解口径见 `io/gltf.cpp` 常量区注释）
constexpr const char* kCameraPerspective = "perspective";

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
    // `images[index]` ⇒ `Image`（三种承载：外部 `uri` 文件 / 图片自己的 data URI /
    // `bufferView` + `mimeType`（**必填**，实测缺它校验器报 2 error））；坏索引 / 解码失败 ⇒ nullptr。
    ref_ptr<Image> image_at(rapidjson::SizeType index);
    // `samplers[index]` ⇒ `Sampler`（**枚举白名单**校验 —— 实测校验器不把关这些枚举）。
    ref_ptr<Sampler> sampler_at(rapidjson::SizeType index);
    ref_ptr<Node> build_node(rapidjson::SizeType index);
    // 根级 `extensions.KHR_lights_punctual.lights[]` ⇒ 灯**模板**。
    // 灯资源是**共享**的（多个节点可引用同一盏）⇒ 每个引用节点各 clone 一份：
    // 本引擎的 `Light` 是场景图**节点**（单父），不可能一处挂两处。
    void build_lights();
    // 取节点的灯引用（返回模板；无扩展 / 索引坏 ⇒ nullptr，已 warn）。
    ref_ptr<Light> light_reference(const rapidjson::Value& value);
    // 顶层 `cameras[]` ⇒ 相机模板（同上：投影参数共享，位姿属节点 ⇒ 每个引用节点 clone 一份）。
    void build_cameras();
    // 取节点的相机引用（`node.camera`；缺 / 索引坏 ⇒ nullptr，已 warn）。
    ref_ptr<Camera> camera_reference(const rapidjson::Value& value);
    void apply_extras(Asset& asset, const rapidjson::Value& object);

    rapidjson::Document doc_;
    std::vector<std::uint8_t> bin_;
    Path dir_;
    std::vector<ref_ptr<Material>> materials_;
    std::vector<ref_ptr<Geometry>> meshes_;
    std::vector<ref_ptr<Node>> nodes_;
    std::vector<ref_ptr<Light>> lights_; // 灯模板（索引与文件里 `lights[]` 一一对应）
    std::vector<ref_ptr<Camera>> cameras_; // 相机模板（索引与文件里 `cameras[]` 一一对应）
    // 纹理三件套的缓存（索引与文件里的 `images[]` / `samplers[]` 一一对应）——
    // 与灯 / 相机同一手法；`textures[]` 只是 `{source, sampler}` 的组合，不单独缓存。
    std::vector<ref_ptr<Image>> images_;
    std::vector<ref_ptr<Sampler>> samplers_;
    // 遍历期的祖先世界变换：相机的视图矩阵是**世界空间**的，而文件里的 `matrix` 是**局部**的
    // ⇒ 要把祖先乘回去；同时写出器也是按同一口径除去祖先的（两侧对称，往返才逐字节一致）。
    mat4 ancestor_world_;
    std::vector<std::uint8_t> building_; // 防环：1 = 正在建
    bool warned_trs_ = false;            // 非灯节点的 TRS 只提示一次（避免外来文件刷屏）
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
                warn("read_gltf: `_asg_uuid` 不是合法 base64url（长度 / 字符表 / 填充位）⇒ 该身份已忽略");
            }
        }
        else
        {
            warn("read_gltf: `_asg_uuid` 不是字符串 ⇒ 该身份已忽略");
        }
        extras.RemoveMember(kExtrasUuidKey);
    }

    if (extras.MemberCount() == 0u)
    {
        return; // 只剩保留键（或本就空）⇒ 不建容器（与写出器"只在有内容时写 extras"对称）
    }
    read_extras(*asset.get_or_create_metadata(), extras);
}

ref_ptr<Image> Reader::image_at(rapidjson::SizeType index)
{
    if (index < images_.size() && images_[index] != nullptr)
    {
        return images_[index];
    }
    if (!doc_.HasMember("images") || index >= doc_["images"].Size())
    {
        warn("read_gltf: image 索引 {} 越界", index);
        return nullptr;
    }
    // ⚠️ 同上：缓存必须先按文件大小预分配（否则 `images_[index] = ...` 越界 UB ⇒ 崩进程 ✗）。
    if (images_.size() < doc_["images"].Size())
    {
        images_.resize(doc_["images"].Size(), nullptr);
    }

    const rapidjson::Value& value = doc_["images"][index];
    std::vector<std::uint8_t> bytes; // 图片字节（三种承载最终都归到这里）

    if (value.HasMember("uri") && value["uri"].IsString())
    {
        const std::string uri(value["uri"].GetString(), value["uri"].GetStringLength());
        constexpr std::string_view kBase64Marker = ";base64,";
        const std::size_t marker = uri.find(kBase64Marker);
        if (marker != std::string::npos)
        {
            // 图片**自己的** data URI（实测允许 `data:image/png;base64,…` —— 与 buffer 的规则不同）。
            const std::string payload = uri.substr(marker + kBase64Marker.size());
            if (!detail::base64_decode(payload.data(), payload.size(), bytes))
            {
                warn("read_gltf: images[{}] 的 data URI base64 解码失败 ⇒ 该贴图已跳过", index);
                return nullptr;
            }
        }
        else if (!read_file_bytes(dir_ / Path(uri), bytes))
        {
            return nullptr; // 外部文件：相对 `.gltf` 所在目录解析（read_file_bytes 已 warn）
        }
    }
    else if (value.HasMember("bufferView") && value["bufferView"].IsUint())
    {
        // `bufferView` 形态：**`mimeType` 必填**（实测：缺它校验器报 2 error ⇒ 本侧自查）。
        if (!value.HasMember("mimeType") || !value["mimeType"].IsString())
        {
            warn("read_gltf: images[{}] 用 `bufferView` 但缺 `mimeType`（实测校验器报 2 error）"
                 " ⇒ 该贴图已跳过",
                 index);
            return nullptr;
        }
        const rapidjson::SizeType view_index = value["bufferView"].GetUint();
        if (!doc_.HasMember("bufferViews") || view_index >= doc_["bufferViews"].Size())
        {
            warn("read_gltf: images[{}].bufferView = {} 越界 ⇒ 该贴图已跳过", index, view_index);
            return nullptr;
        }
        const rapidjson::Value& view = doc_["bufferViews"][view_index];
        const std::uint64_t offset =
            view.HasMember("byteOffset") ? view["byteOffset"].GetUint64() : 0u;
        const std::uint64_t length = view["byteLength"].GetUint64();
        if (offset + length > bin_.size())
        {
            warn("read_gltf: images[{}] 的 bufferView 超出 buffer（{} + {} > {}）⇒ 该贴图已跳过",
                 index,
                 offset,
                 length,
                 bin_.size());
            return nullptr;
        }
        const auto first = bin_.begin() + static_cast<std::ptrdiff_t>(offset);
        bytes.assign(first, first + static_cast<std::ptrdiff_t>(length));
    }
    else
    {
        warn("read_gltf: images[{}] 既无 `uri` 也无 `bufferView`（实测校验器不把关 ⇒ 本侧自查）"
             " ⇒ 该贴图已跳过",
             index);
        return nullptr;
    }

    ref_ptr<Image> image = detail::decode_image(bytes.data(), bytes.size(), "images[]");
    if (image == nullptr)
    {
        return nullptr; // decode_image 已 warn（含数据非法 / 尺寸为 0）
    }
    apply_extras(*image, value);
    images_[index] = image;
    return image;
}

ref_ptr<Sampler> Reader::sampler_at(rapidjson::SizeType index)
{
    if (index < samplers_.size() && samplers_[index] != nullptr)
    {
        return samplers_[index];
    }
    if (!doc_.HasMember("samplers") || index >= doc_["samplers"].Size())
    {
        warn("read_gltf: sampler 索引 {} 越界", index);
        return nullptr;
    }
    // ⚠️ 预分配缓存（与 materials_/lights_/cameras_ 同一必需步骤）：不预分配则下面的
    // `samplers_[index] = ...` 写进**空 vector** ⇒ 越界 UB（实测：带纹理读回时**直接崩进程** ✗）。
    if (samplers_.size() < doc_["samplers"].Size())
    {
        samplers_.resize(doc_["samplers"].Size(), nullptr);
    }

    const rapidjson::Value& value = doc_["samplers"][index];
    auto sampler = Sampler::create();

    // ⚠️ **枚举白名单**：实测（2026-09-25）官方校验器**不校验这些枚举**（`magFilter: 7` 报 0 error）
    // ⇒ 非法值必须本侧拦下，不能把垃圾值喂给 backend。
    const auto read_filter = [&value, index](const char* key, Filter fallback) -> Filter {
        if (!value.HasMember(key) || !value[key].IsInt())
        {
            return fallback;
        }
        switch (value[key].GetInt())
        {
        case 9728:
            return Filter::Nearest;
        case 9729:
            return Filter::Linear;
        // mipmap 变体（9984 NEAREST_MIPMAP_NEAREST / 9985 LINEAR_MIPMAP_NEAREST /
        // 9986 NEAREST_MIPMAP_LINEAR / 9987 LINEAR_MIPMAP_LINEAR）：本引擎的过滤枚举只有
        // NEAREST / LINEAR ⇒ 明确 warn 后退化为对应的**非 mipmap** 值（不静默、不拒绝）。
        case 9984:
        case 9985:
        case 9986:
        case 9987:
            warn("read_gltf: samplers[{}].{} = {} 是 mipmap 过滤变体 —— 本引擎不表达 ⇒ 已退化为非 mipmap 值",
                 index, key, value[key].GetInt());
            return (value[key].GetInt() == 9984 || value[key].GetInt() == 9986) ? Filter::Nearest
                                                                               : Filter::Linear;
        default:
            warn("read_gltf: samplers[{}].{} = {} 不是合法枚举（实测校验器不把关 ⇒ 本侧自查）⇒ 已取默认",
                 index, key, value[key].GetInt());
            return fallback;
        }
    };
    const auto read_address = [&value, index](const char* key, AddressMode fallback) -> AddressMode {
        if (!value.HasMember(key) || !value[key].IsInt())
        {
            return fallback;
        }
        switch (value[key].GetInt())
        {
        case 10497:
            return AddressMode::Repeat;
        case 33648:
            return AddressMode::MirrorRepeat;
        case 33071:
            return AddressMode::ClampToEdge;
        default:
            warn("read_gltf: samplers[{}].{} = {} 不是合法枚举（实测校验器不把关 ⇒ 本侧自查）⇒ 已取默认",
                 index, key, value[key].GetInt());
            return fallback;
        }
    };

    sampler->mag_filter = read_filter("magFilter", Filter::Linear);
    sampler->min_filter = read_filter("minFilter", Filter::Linear);
    sampler->address_mode_u = read_address("wrapS", AddressMode::Repeat);
    sampler->address_mode_v = read_address("wrapT", AddressMode::Repeat);
    // glTF 只有 `wrapS`/`wrapT` ⇒ W 轴按 U 处理（与写出器"W 不可表达 ⇒ 按 U 写出"对称 ✓）。
    sampler->address_mode_w = sampler->address_mode_u;
    apply_extras(*sampler, value);

    samplers_[index] = sampler;
    return sampler;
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

    // 纹理引用：`*Texture.index` → `textures[]` → {`source`→image, `sampler`}。
    // ⚠️ `sampler` 挂在 **texture** 上（不是材质）：本引擎材质只有**一个**采样器 ⇒ 取第一处非空，
    //    若后续纹理要求**不同**采样器则 warn（不静默改语义；也不假装支持多采样器）。
    const auto texture_image = [this, &material](const rapidjson::Value& info, const char* what) -> ref_ptr<Image> {
        if (!info.IsObject() || !info.HasMember("index") || !info["index"].IsUint())
        {
            return {};
        }
        const rapidjson::SizeType t = info["index"].GetUint();
        if (!doc_.HasMember("textures") || t >= doc_["textures"].Size())
        {
            warn("read_gltf: {} 引用的 textures[{}] 越界 ⇒ 该贴图已忽略", what, t);
            return {};
        }
        const rapidjson::Value& texture = doc_["textures"][t];
        if (!texture.IsObject() || !texture.HasMember("source") || !texture["source"].IsUint())
        {
            // 实测：`textures` 缺 `source` 校验器报 **0 error**（不把关）⇒ 必须本侧拦。
            warn("read_gltf: textures[{}] 缺 `source`（实测校验器不把关 ⇒ 本侧自查）⇒ 该贴图已忽略", t);
            return {};
        }
        if (texture.HasMember("sampler") && texture["sampler"].IsUint())
        {
            if (const ref_ptr<Sampler> sampler = sampler_at(texture["sampler"].GetUint()); sampler != nullptr)
            {
                if (material->sampler == nullptr)
                {
                    material->sampler = sampler;
                }
                else if (material->sampler != sampler)
                {
                    warn("read_gltf: {} 的采样器与材质已有采样器不同 —— 本引擎材质只有**一个**采样器"
                         " ⇒ 已保留先取到的那个", what);
                }
            }
        }
        return image_at(texture["source"].GetUint());
    };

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
        if (pbr.HasMember("baseColorTexture"))
        {
            material->base_color_image = texture_image(pbr["baseColorTexture"], "baseColorTexture");
        }
        if (pbr.HasMember("metallicRoughnessTexture"))
        {
            material->metallic_roughness_image =
                texture_image(pbr["metallicRoughnessTexture"], "metallicRoughnessTexture");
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
    if (value.HasMember("emissiveTexture"))
    {
        material->emissive_image = texture_image(value["emissiveTexture"], "emissiveTexture");
    }
    // v6 批次 2 步骤 1：自发光强度（`KHR_materials_emissive_strength`，glTF **2.1 合规必需**）。
    // 材质级扩展本侧此前**一处都没有**（只有根级灯、节点级可见性）⇒ 这里是第一个材质级分支。
    // 缺省 / 类型不对 ⇒ 保持 `Material` 构造默认 1.0（= 规范默认）并提示一次（不静默吞外来文件）。
    if (value.HasMember("extensions") && value["extensions"].IsObject())
    {
        const rapidjson::Value& extensions = value["extensions"];
        if (extensions.HasMember(kEmissiveStrengthExtension))
        {
            const rapidjson::Value& strength = extensions[kEmissiveStrengthExtension];
            if (strength.IsObject() && strength.HasMember("emissiveStrength")
                && strength["emissiveStrength"].IsNumber())
            {
                material->emissive_strength =
                    static_cast<float>(strength["emissiveStrength"].GetDouble());
            }
            else
            {
                warn("read_gltf: 材质 `{}` 扩展缺 `emissiveStrength` 数值 ⇒ 按默认（1.0）处理",
                     kEmissiveStrengthExtension);
            }
        }
    }
    if (value.HasMember("doubleSided"))
    {
        material->double_sided = value["doubleSided"].GetBool();
    }
    // v6 批次 1：半透明（glTF `alphaMode` / `alphaCutoff`，核心键）。两者都属"默认值不写"
    // 那类键 ⇒ **缺省即用 `Material` 的构造默认**（`Opaque` / 0.5，与规范默认一致）；
    // 非规范取值**不静默**（本侧逐字比对，未知串按 OPAQUE 并告警一次，便于定位外来文件）。
    if (value.HasMember("alphaMode") && value["alphaMode"].IsString())
    {
        const std::string mode = value["alphaMode"].GetString();
        if (mode == "MASK")
        {
            material->alpha_mode = AlphaMode::Mask;
        }
        else if (mode == "BLEND")
        {
            material->alpha_mode = AlphaMode::Blend;
        }
        else if (mode != "OPAQUE")
        {
            warn("read_gltf: materials[{}] 的 alphaMode '{}' 非规范取值 ⇒ 按 OPAQUE 处理", index, mode);
        }
    }
    if (value.HasMember("alphaCutoff") && value["alphaCutoff"].IsNumber())
    {
        material->alpha_cutoff = static_cast<float>(value["alphaCutoff"].GetDouble());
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

void Reader::build_lights()
{
    // 灯资源在**根级扩展对象**里（`extensions.KHR_lights_punctual.lights`，不是根级 `lights`）
    if (!doc_.HasMember("extensions") || !doc_["extensions"].IsObject())
    {
        return; // 未用任何扩展
    }
    const rapidjson::Value& extensions = doc_["extensions"];
    if (!extensions.HasMember(kLightsExtension))
    {
        return;
    }
    const rapidjson::Value& extension = extensions[kLightsExtension];
    if (!extension.IsObject() || !extension.HasMember("lights") || !extension["lights"].IsArray())
    {
        warn("read_gltf: 根级扩展 `{}` 缺 `lights` 数组 ⇒ 灯已忽略", kLightsExtension);
        return;
    }
    const rapidjson::Value& list = extension["lights"];
    lights_.assign(list.Size(), nullptr);
    for (rapidjson::SizeType i = 0; i < list.Size(); ++i)
    {
        const rapidjson::Value& value = list[i];
        if (!value.IsObject() || !value.HasMember("type") || !value["type"].IsString())
        {
            warn("read_gltf: 灯 {} 缺 `type`（或类型不是字符串）⇒ 已忽略", i);
            continue;
        }
        const std::string type = value["type"].GetString();
        ref_ptr<Light> light;
        if (type == "directional")
        {
            light = DirectionalLight::create();
        }
        else if (type == "point")
        {
            light = PointLight::create();
        }
        else if (type == "spot")
        {
            light = SpotLight::create();
        }
        else
        {
            // ⚠️ 官方校验器**不报**未知 type（实测 numErrors=0）⇒ 这里必须自己把关，
            //    否则未知类型会被静默读成"没有这盏灯"。
            warn("read_gltf: 灯 {} 的类型 '{}' 不受支持（只读 directional/point/spot）⇒ 已忽略",
                 i, type);
            continue;
        }

        if (value.HasMember("color") && value["color"].IsArray() && value["color"].Size() == 3u)
        {
            auto* rgb = reinterpret_cast<float*>(&light->color);
            for (rapidjson::SizeType c = 0; c < 3u; ++c)
            {
                rgb[c] = static_cast<float>(value["color"][c].GetDouble());
            }
        }
        if (value.HasMember("intensity") && value["intensity"].IsNumber())
        {
            light->intensity = static_cast<float>(value["intensity"].GetDouble());
        }
        if (auto* spot = dynamic_cast<SpotLight*>(light.get()); spot != nullptr && value.HasMember("spot")
                                                                      && value["spot"].IsObject())
        {
            const rapidjson::Value& cone = value["spot"];
            // 两个角都是**半角**（与 `SpotLight::inner_angle` / `outer_angle` 同语义 ⇒ 无换算）
            if (cone.HasMember("innerConeAngle") && cone["innerConeAngle"].IsNumber())
            {
                spot->inner_angle = static_cast<float>(cone["innerConeAngle"].GetDouble());
            }
            if (cone.HasMember("outerConeAngle") && cone["outerConeAngle"].IsNumber())
            {
                spot->outer_angle = static_cast<float>(cone["outerConeAngle"].GetDouble());
            }
        }
        lights_[i] = light;
    }
}

void Reader::build_cameras()
{
    if (!doc_.HasMember("cameras"))
    {
        return; // 无相机（合法）
    }
    if (!doc_["cameras"].IsArray())
    {
        warn("read_gltf: `cameras` 不是数组 ⇒ 已忽略");
        return;
    }
    const rapidjson::Value& list = doc_["cameras"];
    cameras_.assign(list.Size(), nullptr);
    for (rapidjson::SizeType i = 0; i < list.Size(); ++i)
    {
        const rapidjson::Value& value = list[i];
        if (!value.IsObject() || !value.HasMember("type") || !value["type"].IsString())
        {
            warn("read_gltf: 相机 {} 缺 `type` ⇒ 已忽略", i);
            continue;
        }
        const std::string type = value["type"].GetString();
        if (type != kCameraPerspective)
        {
            // ⚠️ 正交（`orthographic`）本引擎无对应表达（`Camera` 只有投影矩阵，且本侧用
            //    `set_perspective` 重建）⇒ **不猜**
            warn("read_gltf: 相机 {} 的类型 '{}' 不受支持（本侧只读 perspective）⇒ 已忽略", i, type);
            continue;
        }
        if (!value.HasMember("perspective") || !value["perspective"].IsObject())
        {
            warn("read_gltf: 相机 {} 缺 `perspective` 对象 ⇒ 已忽略", i);
            continue;
        }
        const rapidjson::Value& p = value["perspective"];
        // 规范里 `yfov` / `znear` 必填，`aspectRatio` / `zfar` 可选；但本引擎的 `perspective()`
        // 四参数都是**确定值** ⇒ 缺任一就跳过（不猜"默认宽高比"或"无限远平面"）
        if (!p.HasMember("yfov") || !p["yfov"].IsNumber() || !p.HasMember("znear") || !p["znear"].IsNumber()
            || !p.HasMember("aspectRatio") || !p["aspectRatio"].IsNumber() || !p.HasMember("zfar")
            || !p["zfar"].IsNumber())
        {
            warn("read_gltf: 相机 {} 的 `yfov`/`aspectRatio`/`znear`/`zfar` 不全（后两者规范里可选，"
                 "但本引擎的投影构造需要确定值）⇒ 已忽略",
                 i);
            continue;
        }
        auto camera = Camera::create();
        camera->set_perspective(static_cast<float>(p["yfov"].GetDouble()),
                                static_cast<float>(p["aspectRatio"].GetDouble()),
                                static_cast<float>(p["znear"].GetDouble()),
                                static_cast<float>(p["zfar"].GetDouble()));
        cameras_[i] = camera;
    }
}

ref_ptr<Camera> Reader::camera_reference(const rapidjson::Value& value)
{
    if (!value.HasMember("camera") || !value["camera"].IsUint())
    {
        return nullptr;
    }
    const rapidjson::SizeType index = value["camera"].GetUint();
    if (index >= cameras_.size() || cameras_[index] == nullptr)
    {
        warn("read_gltf: 相机索引 {} 越界或该相机不可用 ⇒ 已忽略", index);
        return nullptr;
    }
    return cameras_[index];
}

ref_ptr<Light> Reader::light_reference(const rapidjson::Value& value)
{
    if (!value.HasMember("extensions") || !value["extensions"].IsObject())
    {
        return nullptr;
    }
    const rapidjson::Value& extensions = value["extensions"];
    if (!extensions.HasMember(kLightsExtension))
    {
        // 其它扩展（如 `KHR_materials_*`）：逐节点 warn 会刷屏 ⇒ 只在根级 `extensionsUsed`
        // 上统一提示一次（见 read_gltf）。
        return nullptr;
    }
    const rapidjson::Value& extension = extensions[kLightsExtension];
    if (!extension.IsObject() || !extension.HasMember("light") || !extension["light"].IsUint())
    {
        warn("read_gltf: 节点的 `{}` 扩展缺 `light` 索引 ⇒ 已忽略", kLightsExtension);
        return nullptr;
    }
    const rapidjson::SizeType index = extension["light"].GetUint();
    if (index >= lights_.size() || lights_[index] == nullptr)
    {
        warn("read_gltf: 灯索引 {} 越界或该灯不可用 ⇒ 已忽略", index);
        return nullptr;
    }
    return lights_[index];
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

    // 灯：节点级 `extensions.KHR_lights_punctual.light` ⇒ 建**灯节点**：灯资源是共享的
    //（根级 `lights[]`）⇒ 每个引用节点 clone 一份；位置 / 朝向由**该节点**的 `translation` /
    // `rotation` 反解（规范：灯位置 = 节点原点、灯方向 = 节点本地 −Z）。
    // ⚠️ 必须**先于** matrix/mesh 分支：灯节点是没有 `mesh` 的叶子，但它可以带 TRS。
    if (const ref_ptr<Camera> template_camera = camera_reference(value); template_camera != nullptr)
    {
        // ⚠️ `Camera::clone` **没有**默认参数（与 `Light` 不同）⇒ 必须显式给 `CopyOp`
        auto camera = template_camera->clone(CopyOp{}).cast<Camera>();
        if (camera == nullptr)
        {
            warn("read_gltf: 相机节点 {} 克隆失败 ⇒ 已忽略", index);
        }
        else
        {
            // 节点 `matrix` = **相机→世界**（写出器口径，对齐 glTF：相机看本地 −Z）⇒ 引擎的视图矩阵是
            // **世界空间**（world→view）⇒ 先把祖先乘回去得世界矩阵，再由 eye/center/up 三要素表达。
            mat4 local;
            if (value.HasMember("matrix") && value["matrix"].IsArray() && value["matrix"].Size() == 16u)
            {
                auto* out = reinterpret_cast<float*>(&local);
                for (rapidjson::SizeType m = 0; m < 16u; ++m)
                {
                    out[m] = static_cast<float>(value["matrix"][m].GetDouble());
                }
            }
            else if (value.HasMember("matrix"))
            {
                warn("read_gltf: 相机节点 {} 的 `matrix` 不是 16 个数 ⇒ 按「相机在原点看 −Z」处理", index);
            }
            const mat4 world = ancestor_world_ * local;
            const vec3 eye(world[3][0], world[3][1], world[3][2]);
            const vec3 backward(world[2][0], world[2][1], world[2][2]); // 本地 +Z 在世界里的方向
            const vec3 up(world[1][0], world[1][1], world[1][2]);       // 本地 +Y
            const float backward_length = length(backward);
            const float up_length = length(up);
            if (backward_length > 0.0f && up_length > 0.0f)
            {
                camera->set_view_matrix(LookAt::create(
                    eye,
                    eye - backward * (1.0f / backward_length), // 看本地 −Z ⇒ center = eye − normalize(+Z)
                    up * (1.0f / up_length)));
            }
            else
            {
                warn("read_gltf: 相机节点 {} 的 `matrix` 退化（轴长为 0）⇒ 视图矩阵用默认值", index);
            }
            node = camera;
        }
    }
    else if (const ref_ptr<Light> template_light = light_reference(value); template_light != nullptr)
    {
        auto light = template_light->clone().cast<Light>();
        if (light == nullptr)
        {
            warn("read_gltf: 灯节点 {} 克隆失败 ⇒ 已忽略", index);
        }
        else
        {
            if (value.HasMember("matrix"))
            {
                warn("read_gltf: 灯节点 {} 带 `matrix`（读侧只认 TRS 形态的灯变换）⇒ 变换已忽略",
                     index);
            }
            if (value.HasMember("translation") && value["translation"].IsArray()
                && value["translation"].Size() == 3u)
            {
                const rapidjson::Value& t = value["translation"];
                const vec3 position(static_cast<float>(t[0].GetDouble()),
                                    static_cast<float>(t[1].GetDouble()),
                                    static_cast<float>(t[2].GetDouble()));
                if (auto* spot = dynamic_cast<SpotLight*>(light.get()); spot != nullptr)
                {
                    spot->position = position;
                }
                else if (auto* point = dynamic_cast<PointLight*>(light.get()); point != nullptr)
                {
                    point->position = position;
                }
                else
                {
                    warn("read_gltf: 平行光节点 {} 带 `translation`（平行光无位置）⇒ 已忽略", index);
                }
            }
            if (value.HasMember("rotation") && value["rotation"].IsArray()
                && value["rotation"].Size() == 4u)
            {
                const rapidjson::Value& r = value["rotation"];
                const quat rotation(static_cast<float>(r[0].GetDouble()),
                                    static_cast<float>(r[1].GetDouble()),
                                    static_cast<float>(r[2].GetDouble()),
                                    static_cast<float>(r[3].GetDouble()));
                // 先按范数归一：文件里若是非单位四元数，`q * v` 会带缩放 ⇒ 除范数消掉
                const float norm = asg::length(rotation);
                if (norm > 0.0f)
                {
                    const vec3 direction = (rotation * vec3(0.0f, 0.0f, -1.0f)) * (1.0f / norm);
                    if (auto* sun = dynamic_cast<DirectionalLight*>(light.get()); sun != nullptr)
                    {
                        sun->direction = direction;
                    }
                    else if (auto* spot = dynamic_cast<SpotLight*>(light.get()); spot != nullptr)
                    {
                        spot->direction = direction;
                    }
                    else
                    {
                        warn("read_gltf: 点光节点 {} 带 `rotation`（点光无朝向）⇒ 已忽略", index);
                    }
                }
                else
                {
                    warn("read_gltf: 灯节点 {} 的 `rotation` 是零四元数 ⇒ 朝向用默认值", index);
                }
            }
            node = light;
        }
    }
    else if (value.HasMember("matrix"))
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

    // ⚠️ 读侧只认 `matrix`：**非灯**节点的 `translation` / `rotation` / `scale` 不读（写出器也
    //    只出 `matrix`）⇒ 有则提示一次，避免"静默丢变换"（外来文件常见 TRS 形态）。
    if (warned_trs_ == false && dynamic_cast<const Light*>(node.get()) == nullptr
        && (value.HasMember("translation") || value.HasMember("rotation") || value.HasMember("scale")))
    {
        warn("read_gltf: 节点 {} 用了 TRS（translation/rotation/scale）—— 当前只读 `matrix` ⇒ 已忽略"
             "（灯节点除外：灯的 TRS 就是它的位置 / 朝向）",
             index);
        warned_trs_ = true;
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
            warn("read_gltf: node {} 是叶子（几何 / 灯）却带 children ⇒ children 已忽略", index);
        }
        else
        {
            // 祖先世界变换累积：相机视图矩阵要用它把**局部** `matrix` 还原成**世界**矩阵
            //（`matrix` 缺省即恒等 ⇒ 值不变）。
            const mat4 saved_ancestor = ancestor_world_;
            mat4 local;
            if (value.HasMember("matrix") && value["matrix"].IsArray() && value["matrix"].Size() == 16u)
            {
                auto* out = reinterpret_cast<float*>(&local);
                for (rapidjson::SizeType m = 0; m < 16u; ++m)
                {
                    out[m] = static_cast<float>(value["matrix"][m].GetDouble());
                }
            }
            ancestor_world_ = saved_ancestor * local;
            for (const auto& child : value["children"].GetArray())
            {
                if (auto child_node = build_node(child.GetUint()); child_node != nullptr)
                {
                    group->add_child(child_node);
                }
            }
            ancestor_world_ = saved_ancestor;
        }
    }

    // 可见性（`KHR_node_visibility.visible`）：`false` ⇒ 清掉 `mask_visible` 位（其余位保持
    // 默认全 1）；`true` / 缺省 / 扩展缺失 ⇒ 不动（规范默认值 = 可见）。
    // 语义同写出侧：`false` 隐藏该节点**及其整棵子树**（规范原文）⇒ 与 asg 的递归前剪枝
    // 同义，子树里各自的 `true` 不会把它翻回来（asg 也不访问被剪掉的子树）⇒ 无需沿树下传。
    if (value.HasMember("extensions") && value["extensions"].IsObject())
    {
        const rapidjson::Value& extensions = value["extensions"];
        if (extensions.HasMember(kNodeVisibilityExtension))
        {
            const rapidjson::Value& visibility = extensions[kNodeVisibilityExtension];
            if (!visibility.IsObject() || !visibility.HasMember("visible"))
            {
                warn("read_gltf: 节点 {} 的 `{}` 扩展缺 `visible` ⇒ 按默认（可见）处理",
                     index, kNodeVisibilityExtension);
            }
            else if (!visibility["visible"].IsBool())
            {
                warn("read_gltf: 节点 {} 的 `{}`.`visible` 不是布尔 ⇒ 按默认（可见）处理",
                     index, kNodeVisibilityExtension);
            }
            else if (visibility["visible"].GetBool() == false)
            {
                node->set_mask(node->mask() & ~mask_visible);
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
    build_lights();  // 灯资源先建：节点侧按索引取模板（clone 一份）
    build_cameras(); // 相机同理（投影参数共享，位姿属节点）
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

    // 扩展声明（规范语义）：
    //   - `extensionsRequired` 含**不支持**的扩展 ⇒ **必须拒绝**（fail-closed，不猜语义）；
    //   - `extensionsUsed` 里不支持的扩展 ⇒ 其语义（材质参数 / 新节点类型等）读不回来 ⇒ warn
    //     一次（几何仍可读，故不失败）。
    if (doc.HasMember("extensionsRequired") && doc["extensionsRequired"].IsArray())
    {
        for (const auto& entry : doc["extensionsRequired"].GetArray())
        {
            if (entry.IsString() && !is_supported_extension(entry.GetString()))
            {
                warn("read_gltf: 文件声明 `extensionsRequired` 含不支持的扩展 '{}' ⇒ 拒绝读取"
                     "（规范：不支持的必需扩展 MUST 拒绝）",
                     entry.GetString());
                return nullptr;
            }
        }
    }
    if (doc.HasMember("extensionsUsed") && doc["extensionsUsed"].IsArray())
    {
        for (const auto& entry : doc["extensionsUsed"].GetArray())
        {
            if (entry.IsString() && !is_supported_extension(entry.GetString()))
            {
                warn("read_gltf: 扩展 '{}' 未读 ⇒ 其语义不会出现在读回结果里（几何仍照读）",
                     entry.GetString());
            }
        }
    }

    // 二进制载荷：`buffers[0].uri` 有 ⇒ **Data URI**（内联）或外部文件（相对**产物目录**）；
    // 无 ⇒ GLB 的 BIN chunk（规范：无 `uri` ⇒ GLB MUST 含一个 BIN chunk）
    std::vector<std::uint8_t> bin;
    if (doc.HasMember("buffers") && doc["buffers"].IsArray() && doc["buffers"].Size() > 0u)
    {
        const rapidjson::Value& buffer = doc["buffers"][0];
        if (buffer.HasMember("uri"))
        {
            if (!buffer["uri"].IsString())
            {
                warn("read_gltf: `buffers[0].uri` 不是字符串");
                return nullptr;
            }
            const std::string uri = buffer["uri"].GetString();
            if (uri.rfind(kDataUriPrefix, 0) == 0)
            {
                // `{Compat, Embedded}`：`data:[<mime>];base64,<载荷>`。
                // ⚠️ 只读 `;base64,` 形态 —— 我们只产这一种；百分号编码的 data URI 虽合法但不读
                //   （fail-closed，不猜）。媒体类型不校验（`application/octet-stream` 与
                //   `application/gltf-buffer` 实测都被官方校验器接受）。
                const std::size_t marker = uri.find(kBase64Marker);
                if (marker == std::string::npos)
                {
                    warn("read_gltf: `buffers[0].uri` 是 Data URI 但缺 `{}` 标记 ⇒ 拒绝读取",
                         kBase64Marker);
                    return nullptr;
                }
                const std::size_t payload = marker + std::strlen(kBase64Marker);
                if (!detail::base64_decode(uri.data() + payload, uri.size() - payload, bin))
                {
                    warn("read_gltf: `buffers[0].uri` 的 base64 载荷不合法（长度 / 字符表 / 填充位）"
                         "⇒ 拒绝读取");
                    return nullptr;
                }
            }
            else
            {
                const Path bin_path = file_path(filename) / Path(uri);
                if (!read_file_bytes(bin_path, bin))
                {
                    return nullptr;
                }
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

} // namespace asg
