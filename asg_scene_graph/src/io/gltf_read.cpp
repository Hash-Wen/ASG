// ---------------------------------------------------------------------------
// glTF 读入（"自身往返"判据的另一半，D90 / planning/gltf_export_modes.md §8）
//
// 定位：把**写出器产出的**东西重建为场景图（对称面见 gltf.h 的 `read_gltf` 注释）。
// 覆盖 = 写出器的覆盖面 **＋ 外来资产的最小必要面**（`byteStride` 含交错、非灯节点 TRS、
// `primitive.mode` 校验 —— C54；多 `buffer`、多 `primitive` —— C55；相机 `aspectRatio` 可选 —— C56；
// accessor 分量通用（量化反量化 / `UNSIGNED_BYTE` 索引 / `VEC4` 取前三）与 `sparse` —— C57；
// 均由桥在 glTF 路径出局后的真实资产告警 / 规范差异驱动）；
// **不猜**：遇到超出覆盖面的构造一律 warn + 跳过/失败（fail-closed）。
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
#include <asg/animation/animation.h>
#include <asg/animation/animation_group.h>

#include <asg/app/camera.h> // 相机节点（glTF 核心 `cameras[]` + `node.camera`）
#include <asg/core/array.h>
#include <asg/core/asset.h>
#include <asg/io/extras.h>
#include <asg/io/logger.h>

#include "base64.h"        // 图片自己的 data URI（`data:image/png;base64,…`）解码
#include "geometry_codec.h" // Draco / meshopt 几何解压（库内部；第三方头隔离在那里）
#include "image_codec.h"   // 图片字节 → `Image`（与写侧同一份实现）
#include <asg/nodes/geometry.h>
#include <asg/nodes/mesh.h> // v8 拆分：多 primitive mesh 读成 Mesh
#include <asg/nodes/morph.h> // v7 V7.5 P1: MorphData
#include <asg/nodes/shape.h> // v8 拆分：读 shapes[]/boundingVolume 重建 Shape 参数
#include <asg/nodes/group.h>
#include <asg/maths/quat.h>       // 灯节点 `rotation` ⇒ 灯方向（旋转本地 −Z）；节点 TRS 的旋转
#include <asg/maths/transform.h>  // 节点 TRS ⇒ 局部矩阵（`translate` / `rotate` / `scale`）
#include <asg/nodes/instancing_node.h> // 读侧双轨：可安全时产 `InstancingNode`（一次提交画 N 实例）
#include <asg/nodes/matrix_transform.h>
#include <asg/state/light.h> // 根级 `KHR_lights_punctual.lights[]` ⇒ 灯模板
#include <asg/state/material.h>

#include "base64.h" // Data URI（`{Compat, Embedded}`）解码；与 extras 的 BLOB 共用同一实现

#include <rapidjson/document.h>

#include <algorithm> // 归一化反量化的 `std::max`（有符号分量下钳到 −1）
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

constexpr int kComponentByte = 5120;          // BYTE（量化）
constexpr int kComponentUnsignedByte = 5121;  // UNSIGNED_BYTE（量化 / 顶点色）
constexpr int kComponentShort = 5122;         // SHORT（量化）
constexpr int kComponentFloat = 5126;         // FLOAT
constexpr int kComponentUnsignedShort = 5123; // UNSIGNED_SHORT
constexpr int kComponentUnsignedInt = 5125;   // UNSIGNED_INT

// `primitive.mode`（G6）：规范默认 4 = TRIANGLES。本引擎的绘制路径只认三角形：
//   - 5 = TRIANGLE_STRIP / 6 = TRIANGLE_FAN ⇒ 按规范**精确三角面片化**（无损变换，不是猜拓扑）；
//   - 0~3（POINTS / LINES / LINE_LOOP / LINE_STRIP）不是三角拓扑 ⇒ 跳过（fail-closed）。
constexpr int kPrimitiveModeTriangles = 4;
constexpr int kPrimitiveModeTriangleStrip = 5;
constexpr int kPrimitiveModeTriangleFan = 6;

// 灯扩展（与写出器同名同义 —— 契约两侧必须同步；形态与取值域见 `io/gltf.cpp` 常量区注释）
constexpr const char* kLightsExtension = "KHR_lights_punctual";

// 节点可见性扩展（与写出器同名同义）：`node.extensions.KHR_node_visibility.visible = false`
// ⇒ 清掉 `mask_visible` 位（语义 = 隐藏该节点及其整棵子树，与 asg 剪枝同义）。
constexpr const char* kNodeVisibilityExtension = "KHR_node_visibility";

// 自发光强度扩展（v6 批次 2 步骤 1，glTF **2.1 合规必需**）：
// `material.extensions.KHR_materials_emissive_strength.emissiveStrength`（number，**默认 1.0**）
// ⇒ 存进 `Material::emissive_strength`（渲染层在取值口折进系数，见 `material_util.h`）。
constexpr const char* kEmissiveStrengthExtension = "KHR_materials_emissive_strength";

// 网格量化（`KHR_mesh_quantization`）：把 accessor 的整数分量（BYTE / SHORT 系，配 `normalized`）
// 反量化回 float。**读侧本就实现了**（见下方 `element_layout` / `read_element_float`）——
// 它此前只是**漏登记**在允许列表里，导致声明该扩展的文件被整体误拒（2026-10-13 素材库审计实测：
// ShaderBall.glb 仅因它而被拒）。故这里只补名字，不新增任何解码逻辑。
constexpr const char* kMeshQuantizationExtension = "KHR_mesh_quantization";

// 几何压缩（2026-10-13 素材库审计后补齐，实现见 io/geometry_codec.cpp）：
//   - `KHR_draco_mesh_compression`：挂在 `primitive.extensions`，属性 + 拓扑整条压进 Draco 流
//     ⇒ 对应 accessor **没有 `bufferView`** ⇒ 不能走 `build_accessor`（见 `build_draco_primitive`）；
//   - `EXT_meshopt_compression`：挂在 `bufferViews[i].extensions`，压的是**单个视图**的字节
//     ⇒ 在 `view_payload` 里**透明解压**，对上层无感。
// 两者都"不实现就整份文件读不出"，故属 io 域读 glTF 的必要环节（不是可降级项）。
constexpr const char* kDracoExtension = "KHR_draco_mesh_compression";
constexpr const char* kMeshoptExtension = "EXT_meshopt_compression";

// P2 材质级扩展（2026-10-13 素材库审计后补；读取侧完整接，**着色层分期**见 material.h）：
//   - `KHR_materials_unlit`：无光照 ⇒ `Material::unlit`
//   - `KHR_texture_transform`：逐 textureInfo 的 UV 变换 ⇒ `Material::*_transform`
//   - `KHR_materials_sheen`：光泽层 ⇒ `Material::sheen_*`
// 三者都"读得回来（数据无损）+ 不再拒绝整份文件"，故进允许列表。
constexpr const char* kUnlitExtension = "KHR_materials_unlit";
constexpr const char* kTextureTransformExtension = "KHR_texture_transform";
constexpr const char* kSheenExtension = "KHR_materials_sheen";
// v8 主线二（2026-11-05）：clearcoat / ior / specular —— 与 sheen 同档（数据无损读入，着色未接）。
constexpr const char* kClearcoatExtension = "KHR_materials_clearcoat";
constexpr const char* kIorExtension = "KHR_materials_ior";
constexpr const char* kSpecularExtension = "KHR_materials_specular";

// 图片容器扩展（`EXT_texture_webp`；归属见 `decisions.md` **D102** —— 判据 = **本体能否承载**，
// 2026-10-16 修订 ⇒ 归库本体）：
// **读侧无条件支持**。形态 = `texture.extensions.EXT_texture_webp.source` 的**第二源**，核心
// `texture.source`（PNG / JPEG）作**回退** —— 注册表明写该扩展"should not be present in
// `extensionsRequired`"，正因为它被设计成"带回退的第二源"。故解码失败**必须**退回核心源，
// 不能因为"要支持"就反而丢贴图（`image_at` 返回 nullptr 即触发回退，见 `build_material`）。
constexpr const char* kTextureWebpExtension = "EXT_texture_webp";

// 同款第二源容器扩展（`KHR_texture_basisu`，归属同 `D102`：贴图容器 ⇒ 归库本体）。
// ⚠️ 与 WebP 有一处**规范差异**：本扩展**允许"无回退"**——此时核心 `texture.source` 被省略、
// 扩展名进 `extensionsRequired`（"支持它"= 必须拒绝不认识的文件）。故"无条件支持"在它这里
// 意味着**必须认没有核心 `source` 的形态**，否则那类文件会被本侧整个拒读。
constexpr const char* kTextureBasisuExtension = "KHR_texture_basisu";

// 第二源的**解析顺序**（两者形态同构 ⇒ 共用一套逻辑）。`KHR_texture_basisu` 排在前：它是唯一
// 可能"独占来源"的那个（无回退形态），排前面才不会在"只有它一条源"时被绕过。
constexpr const char* kSecondSourceExtensions[] = {kTextureBasisuExtension, kTextureWebpExtension};

// 实例化扩展（`EXT_mesh_gpu_instancing`，v6 `V6.5` 步 1；归属见 `decisions.md` **D102** —— 判据
// 已修订为「**本体能否承载**」⇒ 归库本体）：
//   形态 = **节点级** `node.extensions.EXT_mesh_gpu_instancing.attributes` = 「属性名 → accessor 索引」，
//          只认 `TRANSLATION` / `ROTATION` / `SCALE`（**缺省 = 单位变换**：t=(0,0,0)、q=(0,0,0,1)、s=(1,1,1)）；
//   语义 = `WorldPosition = NodeWorldXform * InstanceXform * VertexPosition`（规范「Transformation Order」，
//          2026-10-16 取到原文）⇒ 节点自身 TRS 在**外层**、逐实例 TRS 在**内层**；
//   读侧口径（步 1 = 路线 C，**零渲染改动**）= **展开**成 N 个 `MatrixTransform` 子节点（共享同一份
//          mesh）⇒ 今天就画得对；写出器再把它**反向折叠**回本扩展（见 `io/gltf.cpp::fold_instancing`）。
// ⚠️ 该扩展在 Khronos 仓的 **`Vendor/`** 目录，且真实资产（three.js `DamagedHelmetGpuInstancing.gltf`）
//    把它同时写进 `extensionsUsed` **与 `extensionsRequired`** ⇒ 不登记在允许列表里就会**整份文件被拒读**
//    （不是"warn + 跳过"）—— 这正是本条要消掉的那个硬拒。
constexpr const char* kInstancingExtension = "EXT_mesh_gpu_instancing";

// 本仓**已支持**（语义读得回来）的扩展名 —— `extensionsRequired` / `extensionsUsed` 的判定
// 与提示都以此为准：required 含不支持的 ⇒ 拒绝读取；used 里不支持的 ⇒ 提示一次（几何仍照读）。
constexpr const char* kSupportedExtensions[] = {kLightsExtension,
                                                kNodeVisibilityExtension,
                                                kEmissiveStrengthExtension,
                                                kMeshQuantizationExtension,
                                                kDracoExtension,
                                                kMeshoptExtension,
                                                kUnlitExtension,
                                                kTextureTransformExtension,
                                                kSheenExtension,
                                                kClearcoatExtension,
                                                kIorExtension,
                                                kSpecularExtension,
                                                kTextureWebpExtension,
                                                kTextureBasisuExtension,
                                                kInstancingExtension};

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

// 读 `object[key]` 的 n 个浮点分量（缺键 / 非数组 / 长度不符 / 含非数 ⇒ false，`out` 不动）。
bool read_components(const rapidjson::Value& object, const char* key, float* out, rapidjson::SizeType n)
{
    if (!object.HasMember(key) || !object[key].IsArray() || object[key].Size() != n)
    {
        return false;
    }
    for (rapidjson::SizeType i = 0; i < n; ++i)
    {
        if (!object[key][i].IsNumber())
        {
            return false;
        }
        out[i] = static_cast<float>(object[key][i].GetDouble());
    }
    return true;
}

// 分量布局（G8）：把 accessor 的 `componentType` / `type` / `normalized` 归一成"一个元素怎么读"。
// 覆盖核心规范允许的属性类型 + `KHR_mesh_quantization` 的量化形态（BYTE / SHORT 系）。
// 归一化整数按规范**反量化**成 float（`max(c / (2^(b-1) - 1), -1)` / `c / (2^b - 1)`）——
// 本引擎的顶点属性一律是 float 数组，故"能读进来"是唯一诉求（量化省内存的收益读侧拿不到）。
struct ElementLayout
{
    std::size_t component_count = 0u; // 1 / 2 / 3 / 4
    std::size_t component_size = 0u;  // 1 / 2 / 4
    bool is_float = false;
    bool normalized = false;
};

bool element_layout(int component, const std::string& type, bool normalized, ElementLayout& out)
{
    std::size_t component_size = 0u;
    bool is_float = false;
    switch (component)
    {
    case kComponentFloat: component_size = 4u; is_float = true; break;
    case kComponentByte:
    case kComponentUnsignedByte: component_size = 1u; break;
    case kComponentShort:
    case kComponentUnsignedShort: component_size = 2u; break;
    case kComponentUnsignedInt: component_size = 4u; break;
    default: return false;
    }

    std::size_t component_count = 0u;
    if (type == "SCALAR")
    {
        component_count = 1u;
    }
    else if (type == "VEC2")
    {
        component_count = 2u;
    }
    else if (type == "VEC3")
    {
        component_count = 3u;
    }
    else if (type == "VEC4")
    {
        component_count = 4u;
    }
    else
    {
        return false;
    }

    out.component_size = component_size;
    out.component_count = component_count;
    out.is_float = is_float;
    out.normalized = normalized && !is_float; // `normalized` 只对整数分量有意义
    return true;
}

// 读一个整数分量（索引 / 非归一化整数）—— 按位取原值，不做符号解释。
std::uint32_t read_uint_component(const std::uint8_t* p, int component)
{
    if (component == kComponentByte || component == kComponentUnsignedByte)
    {
        std::uint8_t value = 0u;
        std::memcpy(&value, p, sizeof(value));
        return value;
    }
    if (component == kComponentShort || component == kComponentUnsignedShort)
    {
        std::uint16_t value = 0u;
        std::memcpy(&value, p, sizeof(value));
        return value;
    }
    std::uint32_t value = 0u;
    std::memcpy(&value, p, sizeof(value));
    return value;
}

// 读一个元素为 float 分量（含归一化反量化；非归一化整数按原值取）。
void read_element_float(const std::uint8_t* element, const ElementLayout& layout, int component, float* out)
{
    for (std::size_t c = 0; c < layout.component_count; ++c)
    {
        const std::uint8_t* p = element + c * layout.component_size;
        double value = 0.0;
        if (component == kComponentFloat)
        {
            float raw = 0.0f;
            std::memcpy(&raw, p, sizeof(raw));
            value = static_cast<double>(raw);
        }
        else if (component == kComponentByte)
        {
            std::int8_t raw = 0;
            std::memcpy(&raw, p, sizeof(raw));
            value = static_cast<double>(raw);
            if (layout.normalized)
            {
                value = std::max(value / 127.0, -1.0);
            }
        }
        else if (component == kComponentUnsignedByte)
        {
            std::uint8_t raw = 0u;
            std::memcpy(&raw, p, sizeof(raw));
            value = static_cast<double>(raw);
            if (layout.normalized)
            {
                value /= 255.0;
            }
        }
        else if (component == kComponentShort)
        {
            std::int16_t raw = 0;
            std::memcpy(&raw, p, sizeof(raw));
            value = static_cast<double>(raw);
            if (layout.normalized)
            {
                value = std::max(value / 32767.0, -1.0);
            }
        }
        else if (component == kComponentUnsignedShort)
        {
            std::uint16_t raw = 0u;
            std::memcpy(&raw, p, sizeof(raw));
            value = static_cast<double>(raw);
            if (layout.normalized)
            {
                value /= 65535.0;
            }
        }
        else
        {
            value = static_cast<double>(read_uint_component(p, component));
        }
        out[c] = static_cast<float>(value);
    }
}

// `build_accessor` 的落点形态（决定数组类型，也决定 `sparse` 补丁怎么写）
enum class AccessorTarget
{
    Vec2,   // `TEXCOORD_*` ⇒ `Vec2Array`
    Vec3,   // `POSITION` / `NORMAL` / `COLOR_*` ⇒ `Vec3Array`（`VEC4` 取前三分量）
    Vec4,   // 逐实例 `ROTATION` ⇒ `Vec4Array`（**唯一**保留第 4 分量的通道，见 `keep_vec4`）
    UInt16, // 索引（`UNSIGNED_BYTE` / `UNSIGNED_SHORT` ⇒ 拓宽到 `uint16`）
    UInt32  // 索引（`UNSIGNED_INT`）
};

// 逐实例 TRS 的**原始数组**（读侧双轨的共同产物）：`nullptr` = 该分量缺失（规范语义 = 单位变换）。
// 三个数组直接进 `InstancingNode`（现代/GL 两路在**用的时候**再归一化四元数、合成矩阵），
// 空组件时由渲染/写出侧按单位值补齐 —— 与 `scene_collect.h::instance_matrix` 同一口径。
struct InstanceAttributes
{
    ref_ptr<Vec3Array> translations; // T（VEC3，可空）
    ref_ptr<Vec4Array> rotations;    // R（VEC4 四元数，可空）
    ref_ptr<Vec3Array> scales;       // S（VEC3，可空）
    std::size_t count = 0u;          // 实例数（三数组的最小 count；0 = 该扩展无效）
};

class Reader
{
public:
    Reader(rapidjson::Document doc, std::vector<std::vector<std::uint8_t>> buffers, Path dir,
           GltfReadOptions options) :
        doc_(std::move(doc)),
        buffers_(std::move(buffers)),
        dir_(std::move(dir)),
        options_(options)
    {
    }

    ref_ptr<Object> build();

    // v7 `V7.5` 步②：解析 `animations[]`（节点 TRS 关键帧）。**与几何解耦**：
    // 失败只影响动画（返回空表），绝不让整个文件读取失败。
    AnimationSet build_animation_set();

    // v7 `V7.5`：morph 尚未实现 —— 读完后由 `read_gltf` **汇总告警一次**。
    // 统计必须是"逐个 primitive 累加"的**总数**，不能是首次出现时的累计（否则数字半对，同样误导）。
    [[nodiscard]] std::size_t morph_targets_seen() const noexcept { return morph_targets_seen_; }
    [[nodiscard]] std::size_t morph_weights_channels() const noexcept { return morph_weights_channels_; }

private:
    // 读一个 **FLOAT** accessor 并展平到 `out`（动画专用）。
    // 为什么不复用 `build_accessor`：后者的 `SCALAR` 只服务**索引**，且显式拒绝 FLOAT SCALAR
    //（见 `build_accessor` 里那条 warn）——动画的时间轴恰恰是 FLOAT SCALAR。
    bool read_float_accessor(rapidjson::SizeType index, std::size_t components, std::vector<float>& out);

    // v7 `V7.5`：节点索引 → 变换节点 + 静止姿态（`build_node` 填充，`build_animation_set` 消费）。
    std::vector<MatrixTransform*> anim_nodes_;
    std::vector<NodeRestPose> anim_rest_;
    // 被 animations 的 channel 指向的节点（`build()` 开头扫一遍）。
    // 用途：glTF 允许"有 mesh 但没有 TRS"的节点（`InterpolationTest` 的 node 0 就是），
    // 这种节点原本建出来是裸 `Geometry` ⇒ 动画无处可写，要补一个**单位** `MatrixTransform`。
    std::vector<char> anim_target_nodes_;
    // v7 `V7.5`：节点 → glTF `skin` 下标（`-1` = 无）。
    // `build()` 期间只记下标（关节节点可能后建）；`build_animation_set()` 里转成 `SkeletonData` 引用挂到节点上。
    std::vector<std::int32_t> node_skin_;
    // v7 `V7.5`：morph 尚未实现 ⇒ 只**统计 + 告警一次**（不静默）。
    // 分开计数是因为两类信号来自不同地方：`targets` 在 primitive 里，`weights` 通道在 animation 里。
    std::size_t morph_targets_seen_ = 0;
    std::size_t morph_weights_channels_ = 0;
    bool warned_morph_ = false;
    bool warned_morph_weights_ = false;
    // glTF `skin` 下标（按节点索引）—— uild() 期间记下，`build_animation_set()` 里转成引用。

    // v7 `V7.5`：节点索引 → 变换节点 + 静止姿态（由 `build_node` 填充，`build_animation_set` 消费）。

    // `keep_vec4`：逐实例 `ROTATION`（`EXT_mesh_gpu_instancing`）是 `VEC4` 且**四个分量全都要**
    // ⇒ 该通道显式放行（顶点色"只取前三分量"的口径不适用它）；默认 `false` ⇒ 既有行为逐位不变。
    ref_ptr<Data> build_accessor(rapidjson::SizeType index, bool keep_vec4 = false);
    // `bufferViews[i]` ⇒ "可读字节区间"（指针 + 长度）。`EXT_meshopt_compression` 在此**透明解压**
    //（压缩视图的解压产物缓存在 `meshopt_views_`，指针指向缓存，生命周期与 Reader 一致）。
    // `context` 只用于日志定位（调用点各不相同：accessor / Draco primitive）。
    bool view_payload(rapidjson::SizeType view_index, const std::string& context, const std::uint8_t*& out,
                      std::size_t& size);
    // meshopt 压缩视图的惰性解压。三态：0 = 无该扩展；1 = 已就绪（`out` / `size` 有效）；
    // -1 = 有扩展但解压失败 —— **失败必须拒绝**，绝不能把压缩字节当数据读下去。
    int meshopt_view(rapidjson::SizeType view_index, const std::uint8_t*& out, std::size_t& size);
    // 解析 `bufferViews[i].extensions.EXT_meshopt_compression` 并解压进 `meshopt_views_[i]`。
    bool decode_meshopt_view_at(rapidjson::SizeType view_index);
    // 解析 `bufferViews[i]` 里"从 `extra` 起、`length` 字节"的区段（G7 多 buffer + 越界判定；
    // 判定式刻意避免溢出：先验视图落在载荷内，再验区段落在视图内）。
    bool view_region(rapidjson::SizeType view_index, std::size_t extra, std::size_t length,
                     const std::uint8_t*& out, rapidjson::SizeType accessor_index);
    // G9 `sparse`：`indices`（`UNSIGNED_BYTE`/`SHORT`/`INT`）与 `values`（accessor 自身的
    // componentType/type）各自**紧凑**存放、无 stride；补丁索引越界 ⇒ false（fail-closed）。
    bool apply_sparse(const rapidjson::Value& accessor, rapidjson::SizeType index, const ElementLayout& layout,
                      int component, Data& target, AccessorTarget target_kind, std::size_t count);
    // `meshes[i].primitives[j]` ⇒ 一个 `Geometry`（属性 / 索引 / 材质；失败 ⇒ nullptr 已 warn）。
    ref_ptr<Geometry> build_primitive(const rapidjson::Value& mesh, rapidjson::SizeType primitive_index,
                                      rapidjson::SizeType mesh_index);
    // `KHR_draco_mesh_compression` 的 primitive ⇒ `Geometry`：属性与拓扑**都在 Draco 流里**，
    // 对应 accessor 无 `bufferView` ⇒ 不能走 `build_accessor`（失败 ⇒ nullptr 已 warn）。
    ref_ptr<Geometry> build_draco_primitive(const rapidjson::Value& primitive, rapidjson::SizeType mesh_index,
                                            rapidjson::SizeType primitive_index);
    // 顶点序号序列：有索引 ⇒ 索引值；无索引（非索引几何）⇒ `0..vertex_count-1`。
    std::vector<std::uint32_t> vertex_sequence(const Geometry& geometry) const;
    // `mode` = 5（TRIANGLE_STRIP）/ 6（TRIANGLE_FAN）⇒ 三角形列表（绕序按规范交替）；
    // 无损精确变换 ⇒ 失败只可能是"退化输入"（顶点不足 3 个）。
    bool triangulate_primitive(Geometry& geometry, int mode, rapidjson::SizeType mesh_index,
                               rapidjson::SizeType primitive_index);
    // 缺 `NORMAL` 时的补法线（`GltfReadOptions::missing_normal`；`Smooth` 顶点法线 / `Flat` 拆点面法线）。
    bool generate_normals(Geometry& geometry, rapidjson::SizeType mesh_index, rapidjson::SizeType primitive_index);
    // `meshes[i]` ⇒ 单 primitive 时直接是 `Geometry`（写出器唯一形态，节点树与往返不变）；
    // 多 primitive（G7）时包一层 `Group`（`Geometry` 是叶子 ⇒ 挂不了兄弟）。
    ref_ptr<Node> build_mesh(rapidjson::SizeType index);
    // `shapes[index]` ⇒ `Shape` 派生（glTF 2.1 五种包围体参数；坏索引 / 未知 type ⇒ nullptr）。
    ref_ptr<Shape> build_shape(rapidjson::SizeType index);
    ref_ptr<Material> build_material(rapidjson::SizeType index);
    // `images[index]` ⇒ `Image`（三种承载：外部 `uri` 文件 / 图片自己的 data URI /
    // `bufferView` + `mimeType`（**必填**，实测缺它校验器报 2 error））；坏索引 / 解码失败 ⇒ nullptr。
    ref_ptr<Image> image_at(rapidjson::SizeType index);
    // `samplers[index]` ⇒ `Sampler`（**枚举白名单**校验 —— 实测校验器不把关这些枚举）。
    ref_ptr<Sampler> sampler_at(rapidjson::SizeType index);
    ref_ptr<Node> build_node(rapidjson::SizeType index);
    // 节点的**局部**变换：规范里 `matrix` 与 TRS（`translation` / `rotation` / `scale`）二选一。
    // 写出器只出 `matrix`（自身往返恒等），但外来资产普遍用 TRS（ToyCar 全 TRS）⇒ 读侧按规范
    // 合成 M = T · R · S（列主序）。字段非法 ⇒ 该分量按默认值 + warn，不中断整棵树。
    void local_matrix(const rapidjson::Value& value, rapidjson::SizeType index, mat4& out);
    // 逐实例 TRS（`EXT_mesh_gpu_instancing.attributes`）⇒ **原始数组**（T/R/S）。
    // 属性缺省 ⇒ 该分量留空（渲染/写出侧按单位值补齐）；结构非法 / accessor 读不出来 ⇒ false（已
    // warn），调用方按"**该扩展无效**"处理（退回单个实例，不中断整棵树）。`out.count == 0` 亦视为无效。
    bool read_instance_attributes(const rapidjson::Value& extension, rapidjson::SizeType index,
                                  InstanceAttributes& out);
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
    // `buffers[]` 的载荷（索引与文件一一对应；各自来自 Data URI / 外部文件 / GLB BIN chunk）。
    std::vector<std::vector<std::uint8_t>> buffers_;
    Path dir_;
    GltfReadOptions options_; // 读侧选项（三角面片化 / 缺法线策略）
    std::vector<ref_ptr<Material>> materials_;
    std::vector<ref_ptr<Node>> meshes_; // `meshes[i]` ⇒ 单 primitive 是 `Geometry`、多个是 `Group`
    std::vector<ref_ptr<Node>> nodes_;
    std::vector<ref_ptr<Light>> lights_; // 灯模板（索引与文件里 `lights[]` 一一对应）
    std::vector<ref_ptr<Camera>> cameras_; // 相机模板（索引与文件里 `cameras[]` 一一对应）
    std::vector<ref_ptr<Shape>> shapes_; // 包围体参数（索引与文件里 `shapes[]` 一一对应）
    // 纹理三件套的缓存（索引与文件里的 `images[]` / `samplers[]` 一一对应）——
    // 与灯 / 相机同一手法；`textures[]` 只是 `{source, sampler}` 的组合，不单独缓存。
    std::vector<ref_ptr<Image>> images_;
    std::vector<ref_ptr<Sampler>> samplers_;
    // `EXT_meshopt_compression` 视图的解压缓存（下标与 `bufferViews[]` 对齐）：
    //   `meshopt_views_` = 解压后的字节；`meshopt_states_` = 0 未处理 / 1 已解压 / -1 失败。
    // 惰性解压 + 缓存 ⇒ 同一视图被多个 accessor 共用时只解一次。
    std::vector<std::vector<std::uint8_t>> meshopt_views_;
    std::vector<int> meshopt_states_;
    // 遍历期的祖先世界变换：相机的视图矩阵是**世界空间**的，而文件里的 `matrix` 是**局部**的
    // ⇒ 要把祖先乘回去；同时写出器也是按同一口径除去祖先的（两侧对称，往返才逐字节一致）。
    mat4 ancestor_world_;
    std::vector<std::uint8_t> building_;      // 防环：1 = 正在建
    bool warned_aspect_ = false;              // 缺 `aspectRatio` 只提示一次（ToyCar 有 8 个相机，别刷屏）
    bool warned_vec4_attribute_ = false;      // `VEC4` 属性只提示一次（alpha 无处存放）
    bool warned_degenerate_normal_ = false;   // 退化面（法线无定义）只提示一次
    bool warned_missing_normal_generated_ = false; // "补了法线"只提示一次（提醒这是配置行为）
};

void Reader::local_matrix(const rapidjson::Value& value, rapidjson::SizeType index, mat4& out)
{
    out = mat4(); // 恒等：`matrix` 与 TRS 都缺省 ⇒ 无变换
    if (value.HasMember("matrix"))
    {
        // 规范：`matrix` 与 TRS 互斥；同时出现时按 `matrix`（数值更直接）
        if (value.HasMember("translation") || value.HasMember("rotation") || value.HasMember("scale"))
        {
            warn("read_gltf: 节点 {} 同时带 `matrix` 与 TRS（规范二选一）⇒ 按 `matrix`", index);
        }
        float values[16] = {};
        if (!read_components(value, "matrix", values, 16u))
        {
            warn("read_gltf: 节点 {} 的 `matrix` 不是 16 个数 ⇒ 按单位变换处理", index);
            return;
        }
        std::memcpy(&out, values, sizeof(values));
        return;
    }

    // M = T · R · S（列主序）：先缩放、再旋转、最后平移 —— 与 glTF 规范一致
    float t[3] = {0.0f, 0.0f, 0.0f};
    float r[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float s[3] = {1.0f, 1.0f, 1.0f};
    if (value.HasMember("translation") && !read_components(value, "translation", t, 3u))
    {
        warn("read_gltf: 节点 {} 的 `translation` 不是 3 个数 ⇒ 按 (0, 0, 0) 处理", index);
    }
    if (value.HasMember("rotation") && !read_components(value, "rotation", r, 4u))
    {
        warn("read_gltf: 节点 {} 的 `rotation` 不是 4 个数 ⇒ 按无旋转处理", index);
    }
    if (value.HasMember("scale") && !read_components(value, "scale", s, 3u))
    {
        warn("read_gltf: 节点 {} 的 `scale` 不是 3 个数 ⇒ 按 (1, 1, 1) 处理", index);
    }
    quat rotation(r[0], r[1], r[2], r[3]);
    const float norm = length(rotation);
    if (norm > 0.0f && norm != 1.0f)
    {
        // 规范要求单位四元数；非单位（外来文件常见）先归一，否则 `rotate()` 会带进缩放
        rotation = quat(r[0] / norm, r[1] / norm, r[2] / norm, r[3] / norm);
    }
    out = translate(vec3(t[0], t[1], t[2])) * rotate(rotation) * scale(vec3(s[0], s[1], s[2]));
}

// 子树里是否有**自定义 shader**（T1/T2）的几何：有 ⇒ 不能产 `InstancingNode`
// （`I3`：逐实例属性只喂内置 VS，带自定义 shader 的几何挂实例化会被绘制期 fail-closed 跳过）。
// glTF 读器本身不产自定义 shader（glTF 无此字段）⇒ 本判定是**防御性**的（将来读器若接外部着色器，
// 也能自动退回展开档）。
bool subtree_has_custom_shader(const Node& node)
{
    if (const auto* geometry = node.cast<const Geometry>())
    {
        return geometry->material != nullptr && !geometry->material->shader.empty();
    }
    if (const auto* mesh = node.cast<const Mesh>())
    {
        // v8 拆分：Mesh 包裹 primitive，下钻每个 primitive。
        for (const auto& primitive : mesh->primitives())
        {
            if (primitive != nullptr && subtree_has_custom_shader(*primitive))
            {
                return true;
            }
        }
    }
    if (const auto* group = node.cast<const Group>())
    {
        for (const auto& child : group->children())
        {
            if (child != nullptr && subtree_has_custom_shader(*child))
            {
                return true;
            }
        }
    }
    return false;
}

// 逐实例矩阵 `M_i = T_i · R_i · S_i`（缺省分量 = 单位值；四元数非单位先归一、零 ⇒ 无旋转）。
// 与 `scene_collect.h::instance_matrix` / 渲染着色器**同一口径**（展开兜底与 GPU 合成必须一致）。
mat4 instance_local_matrix(const InstanceAttributes& attributes, std::size_t i)
{
    const vec3 t = attributes.translations != nullptr ? (*attributes.translations)[i] : vec3(0.0f, 0.0f, 0.0f);
    const vec3 s = attributes.scales != nullptr ? (*attributes.scales)[i] : vec3(1.0f, 1.0f, 1.0f);
    quat r(0.0f, 0.0f, 0.0f, 1.0f);
    if (attributes.rotations != nullptr)
    {
        const vec4 q = (*attributes.rotations)[i];
        const quat raw(q.x, q.y, q.z, q.w);
        const float norm = length(raw);
        if (norm == 1.0f)
        {
            r = raw;
        }
        else if (norm != 0.0f)
        {
            r = quat(q.x / norm, q.y / norm, q.z / norm, q.w / norm);
        }
    }
    return translate(t) * rotate(r) * scale(s);
}

// 产"实例节点"（**双轨**，v6 `V6.5` 收口项）：
//   · `count == 0` ⇒ 返回 mesh 本身（未用该扩展的现状，逐位不变）；
//   · 单 `Geometry` **且** 无自定义 shader ⇒ **一个 `InstancingNode`**（四端一次提交画 N 实例，拿绘制
//     收益；四元数/矩阵在渲染侧按需归一/合成，读侧只落**原始数组** ⇒ round-trip 保真）；
//   · 其余（多 primitive 的 `Group` / 子树带自定义 shader）⇒ **`Group` 包 N 个 `MatrixTransform`**
//     （对任何 shader 无条件正确、零渲染改动 —— `I3` 约束下的保底形态；与写出侧 `fold_instancing`
//     的单几何口径一致，避免 round-trip 丢实例）。
ref_ptr<Node> make_instance_node(ref_ptr<Node> mesh, const InstanceAttributes& attributes)
{
    if (attributes.count == 0u)
    {
        return mesh;
    }
    if (mesh->cast<const Geometry>() != nullptr && !subtree_has_custom_shader(*mesh))
    {
        auto instancing = InstancingNode::create();
        instancing->translations = attributes.translations;
        instancing->rotations = attributes.rotations;
        instancing->scales = attributes.scales;
        instancing->add_child(mesh);
        return instancing;
    }
    auto group = Group::create();
    for (std::size_t i = 0; i < attributes.count; ++i)
    {
        auto instance = MatrixTransform::create();
        instance->matrix = instance_local_matrix(attributes, i);
        instance->add_child(mesh);
        group->add_child(instance);
    }
    return group;
}

bool Reader::read_instance_attributes(const rapidjson::Value& extension, rapidjson::SizeType index,
                                      InstanceAttributes& out)
{
    out = InstanceAttributes{};
    if (!extension.IsObject() || !extension.HasMember("attributes") || !extension["attributes"].IsObject()
        || extension["attributes"].MemberCount() == 0u)
    {
        warn("read_gltf: 节点 {} 的 `{}` 缺 `attributes`（或为空对象）⇒ 该扩展无效，按单个实例处理",
             index,
             kInstancingExtension);
        return false;
    }

    const rapidjson::Value& attributes = extension["attributes"];
    // ⚠️ 变量名不能叫 `translate` / `rotate` / `scale`：maths 域有三个同名**自由函数**，
    //    局部变量会把它们遮蔽掉（合成矩阵时编译不过）。
    ref_ptr<Vec3Array> translations;
    ref_ptr<Vec4Array> rotations; // 唯一保留第 4 分量的通道（`keep_vec4`）
    ref_ptr<Vec3Array> scales;
    for (const auto& attribute : attributes.GetObject())
    {
        const std::string name = attribute.name.GetString();
        if (name != "TRANSLATION" && name != "ROTATION" && name != "SCALE")
        {
            // 规范只定义这三个；three.js 另有 `_COLOR_0` 这类**私货用法** ⇒ 忽略（不猜语义）
            warn("read_gltf: 节点 {} 的 `{}` 含未支持的逐实例属性 '{}' ⇒ 已忽略"
                 "（规范只定义 TRANSLATION / ROTATION / SCALE）",
                 index,
                 kInstancingExtension,
                 name);
            continue;
        }
        if (!attribute.value.IsUint())
        {
            warn("read_gltf: 节点 {} 的 `{}.attributes.{}` 不是 accessor 索引 ⇒ 该扩展无效",
                 index,
                 kInstancingExtension,
                 name);
            return false;
        }
        const bool is_rotation = name == "ROTATION";
        auto data = build_accessor(attribute.value.GetUint(), is_rotation);
        if (data == nullptr)
        {
            warn("read_gltf: 节点 {} 的 `{}.{}` 读不出来 ⇒ 该扩展无效", index, kInstancingExtension, name);
            return false;
        }
        if (is_rotation)
        {
            rotations = data.cast<Vec4Array>();
            if (rotations == nullptr)
            {
                warn("read_gltf: 节点 {} 的 `{}.ROTATION` 不是 VEC4 ⇒ 该扩展无效",
                     index,
                     kInstancingExtension);
                return false;
            }
        }
        else if (auto array = data.cast<Vec3Array>(); array != nullptr)
        {
            if (name == "TRANSLATION")
            {
                translations = array;
            }
            else
            {
                scales = array;
            }
        }
        else
        {
            warn("read_gltf: 节点 {} 的 `{}.{}` 不是 VEC3 ⇒ 该扩展无效", index, kInstancingExtension, name);
            return false;
        }
    }

    // 实例数 = 逐实例属性的 `count`（规范要求三者一致）⇒ 不一致则 warn 一次并取**最小值**
    //（安全口径：绝不越界；规范既已要求相等，这是"能读就尽量读"的兜底，不是默许非法数据）。
    std::size_t count = 0u;
    bool first = true;
    bool mismatch = false;
    const auto fold_count = [&](const ref_ptr<Data>& array) {
        if (array == nullptr)
        {
            return;
        }
        if (first)
        {
            count = array->value_count();
            first = false;
            return;
        }
        mismatch = mismatch || array->value_count() != count;
        count = std::min(count, array->value_count());
    };
    fold_count(translations);
    fold_count(rotations);
    fold_count(scales);
    if (mismatch)
    {
        warn("read_gltf: 节点 {} 的 `{}` 各逐实例属性 `count` 不一致（规范要求相等）⇒ 取最小值 {}",
             index,
             kInstancingExtension,
             count);
    }
    if (count == 0u)
    {
        warn("read_gltf: 节点 {} 的 `{}` 实例数为 0 ⇒ 该扩展无效，按单个实例处理", index, kInstancingExtension);
        return false;
    }

    // 只落**原始数组**（不合成矩阵、不归一化）：渲染侧（现代 VS / GL 矩阵整槽 / `ComputeBounds`）
    // 在用时归一化，写出侧原样落盘 ⇒ round-trip 保真。零四元数在此**只提示一次**（语义 = 无旋转）。
    if (rotations != nullptr)
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            const vec4 q = (*rotations)[i];
            if (length(quat(q.x, q.y, q.z, q.w)) == 0.0f)
            {
                warn("read_gltf: 节点 {} 的 `{}.ROTATION` 含零四元数 ⇒ 该实例按无旋转处理"
                     "（本提示只出现一次）",
                     index,
                     kInstancingExtension);
                break;
            }
        }
    }

    out.translations = translations;
    out.rotations = rotations;
    out.scales = scales;
    out.count = count;
    return true;
}

bool Reader::view_payload(rapidjson::SizeType view_index, const std::string& context, const std::uint8_t*& out,
                          std::size_t& size)
{
    if (!doc_.HasMember("bufferViews") || view_index >= doc_["bufferViews"].Size())
    {
        warn("read_gltf: {} 的 bufferView 索引 {} 越界", context, view_index);
        return false;
    }
    const rapidjson::Value& view = doc_["bufferViews"][view_index];
    if (!view.IsObject())
    {
        warn("read_gltf: {} 的 bufferView {} 不是对象", context, view_index);
        return false;
    }
    // `EXT_meshopt_compression`：该视图的字节是**压缩**的 ⇒ 先解压再按普通视图用
    //（三态：0 = 无该扩展 ⇒ 继续走下面的常规路径；1 = 已解压；-1 = 失败 ⇒ 直接拒绝）
    const int meshopt_state = meshopt_view(view_index, out, size);
    if (meshopt_state != 0)
    {
        return meshopt_state > 0;
    }
    // 多 buffer（G7）：`bufferViews[].buffer` 指向哪个载荷就用哪个（缺省 = 0 号）
    const rapidjson::SizeType buffer_index = view.HasMember("buffer") ? view["buffer"].GetUint() : 0u;
    if (buffer_index >= buffers_.size())
    {
        warn("read_gltf: {} 的 bufferView 指向越界的 buffer {}（文件里共 {} 个）",
             context,
             buffer_index,
             buffers_.size());
        return false;
    }
    const std::vector<std::uint8_t>& buffer = buffers_[buffer_index];
    const std::size_t view_start = view.HasMember("byteOffset") ? view["byteOffset"].GetUint64() : 0u;
    const std::size_t view_length = view.HasMember("byteLength") ? view["byteLength"].GetUint64() : buffer.size();
    // 两级判定，写法刻意避免 uint64 加法回绕（`view_start` 来自文件，可能极大）
    if (view_start > buffer.size() || view_length > buffer.size() - view_start)
    {
        warn("read_gltf: {} 的 bufferView {} 超出载荷（{} + {} > {}）",
             context,
             view_index,
             view_start,
             view_length,
             buffer.size());
        return false;
    }
    out = buffer.data() + view_start;
    size = view_length;
    return true;
}

bool Reader::view_region(rapidjson::SizeType view_index, std::size_t extra, std::size_t length,
                         const std::uint8_t*& out, rapidjson::SizeType accessor_index)
{
    const std::uint8_t* base = nullptr;
    std::size_t view_length = 0u;
    if (!view_payload(view_index, std::format("accessor {}", accessor_index), base, view_length))
    {
        return false;
    }
    if (extra > view_length || length > view_length - extra)
    {
        warn("read_gltf: accessor {} 越界（bufferView {}：偏移 {} + 需要 {} > 视图长度 {}）",
             accessor_index,
             view_index,
             extra,
             length,
             view_length);
        return false;
    }
    out = base + extra;
    return true;
}

int Reader::meshopt_view(rapidjson::SizeType view_index, const std::uint8_t*& out, std::size_t& size)
{
    // 调用点已验过 `view_index` 落在 `bufferViews` 内（见 `view_payload`）
    const rapidjson::Value& view = doc_["bufferViews"][view_index];
    if (!view.HasMember("extensions") || !view["extensions"].IsObject()
        || !view["extensions"].HasMember(kMeshoptExtension))
    {
        return 0;
    }
    const auto index = static_cast<std::size_t>(view_index);
    if (index >= meshopt_states_.size())
    {
        meshopt_states_.resize(index + 1u, 0);
        meshopt_views_.resize(index + 1u);
    }
    if (meshopt_states_[index] == 0)
    {
        meshopt_states_[index] = decode_meshopt_view_at(view_index) ? 1 : -1;
    }
    if (meshopt_states_[index] < 0)
    {
        return -1;
    }
    out = meshopt_views_[index].data();
    size = meshopt_views_[index].size();
    return 1;
}

bool Reader::decode_meshopt_view_at(rapidjson::SizeType view_index)
{
    const rapidjson::Value& extension = doc_["bufferViews"][view_index]["extensions"][kMeshoptExtension];
    if (!extension.IsObject() || !extension.HasMember("buffer") || !extension["buffer"].IsUint()
        || !extension.HasMember("byteOffset") || !extension["byteOffset"].IsUint()
        || !extension.HasMember("byteLength") || !extension["byteLength"].IsUint()
        || !extension.HasMember("byteStride") || !extension["byteStride"].IsUint()
        || !extension.HasMember("count") || !extension["count"].IsUint() || !extension.HasMember("mode")
        || !extension["mode"].IsString())
    {
        warn("read_gltf: bufferViews[{}] 的 EXT_meshopt_compression 缺必需键 / 类型不对 ⇒ 已拒绝", view_index);
        return false;
    }
    const rapidjson::SizeType buffer_index = extension["buffer"].GetUint();
    if (buffer_index >= buffers_.size())
    {
        warn("read_gltf: bufferViews[{}] 的 EXT_meshopt_compression 指向越界的 buffer {}（文件里共 {} 个）",
             view_index,
             buffer_index,
             buffers_.size());
        return false;
    }
    const std::vector<std::uint8_t>& buffer = buffers_[buffer_index];
    const std::size_t offset = extension["byteOffset"].GetUint();
    const std::size_t length = extension["byteLength"].GetUint();
    if (offset > buffer.size() || length > buffer.size() - offset)
    {
        warn("read_gltf: bufferViews[{}] 的 EXT_meshopt_compression 超出载荷（{} + {} > {}）",
             view_index,
             offset,
             length,
             buffer.size());
        return false;
    }

    // `mode` / `filter` 是**字符串枚举**（规范形态；数值化后交给 geometry_codec 的纯 C 接口）
    const std::string mode_name = extension["mode"].GetString();
    int mode = -1;
    if (mode_name == "ATTRIBUTES")
    {
        mode = 0;
    }
    else if (mode_name == "TRIANGLES")
    {
        mode = 1;
    }
    else if (mode_name == "INDICES")
    {
        mode = 2;
    }
    if (mode < 0)
    {
        warn("read_gltf: bufferViews[{}] 的 EXT_meshopt_compression mode = '{}' 未知 ⇒ 已拒绝", view_index, mode_name);
        return false;
    }
    int filter = 0;
    if (extension.HasMember("filter"))
    {
        if (!extension["filter"].IsString())
        {
            warn("read_gltf: bufferViews[{}] 的 EXT_meshopt_compression filter 不是字符串 ⇒ 已拒绝", view_index);
            return false;
        }
        const std::string filter_name = extension["filter"].GetString();
        if (filter_name == "NONE")
        {
            filter = 0;
        }
        else if (filter_name == "OCTAHEDRAL")
        {
            filter = 1;
        }
        else if (filter_name == "QUATERNION")
        {
            filter = 2;
        }
        else if (filter_name == "EXPONENTIAL")
        {
            filter = 3;
        }
        else
        {
            warn("read_gltf: bufferViews[{}] 的 EXT_meshopt_compression filter = '{}' 未知 ⇒ 已拒绝",
                 view_index,
                 filter_name);
            return false;
        }
    }

    detail::MeshoptView meshopt_view_params;
    meshopt_view_params.data = buffer.data() + offset;
    meshopt_view_params.size = length;
    meshopt_view_params.count = extension["count"].GetUint();
    meshopt_view_params.stride = extension["byteStride"].GetUint();
    meshopt_view_params.mode = mode;
    meshopt_view_params.filter = filter;
    return detail::decode_meshopt_view(meshopt_view_params,
                                       meshopt_views_[static_cast<std::size_t>(view_index)],
                                       view_index);
}

bool Reader::apply_sparse(const rapidjson::Value& accessor, rapidjson::SizeType index, const ElementLayout& layout,
                          int component, Data& target, AccessorTarget target_kind, std::size_t count)
{
    const rapidjson::Value& sparse = accessor["sparse"];
    if (!sparse.IsObject() || !sparse.HasMember("count") || !sparse["count"].IsUint()
        || !sparse.HasMember("indices") || !sparse["indices"].IsObject() || !sparse.HasMember("values")
        || !sparse["values"].IsObject())
    {
        warn("read_gltf: accessor {} 的 `sparse` 结构不完整 ⇒ 拒绝", index);
        return false;
    }
    const rapidjson::Value& indices = sparse["indices"];
    const rapidjson::Value& values = sparse["values"];
    if (!indices.HasMember("bufferView") || !indices["bufferView"].IsUint()
        || !indices.HasMember("componentType") || !indices["componentType"].IsInt()
        || !values.HasMember("bufferView") || !values["bufferView"].IsUint())
    {
        warn("read_gltf: accessor {} 的 `sparse.indices` / `sparse.values` 缺字段 ⇒ 拒绝", index);
        return false;
    }
    const int index_component = indices["componentType"].GetInt();
    if (index_component != kComponentUnsignedByte && index_component != kComponentUnsignedShort
        && index_component != kComponentUnsignedInt)
    {
        warn("read_gltf: accessor {} 的 `sparse.indices.componentType` = {} 非法"
             "（只允许 UNSIGNED_BYTE / UNSIGNED_SHORT / UNSIGNED_INT）",
             index,
             index_component);
        return false;
    }
    const std::size_t patch_count = sparse["count"].GetUint();
    const std::size_t index_size = index_component == kComponentUnsignedByte ? 1u
                                   : index_component == kComponentUnsignedShort ? 2u
                                                                               : 4u;
    const std::size_t value_size = layout.component_count * layout.component_size;
    const std::size_t index_extra =
        indices.HasMember("byteOffset") ? indices["byteOffset"].GetUint64() : 0u;
    const std::size_t value_extra =
        values.HasMember("byteOffset") ? values["byteOffset"].GetUint64() : 0u;

    const std::uint8_t* index_base = nullptr;
    const std::uint8_t* value_base = nullptr;
    // `sparse` 的 `indices` / `values` 一律**紧凑**存放（无 `byteStride` 可言）
    if (!view_region(indices["bufferView"].GetUint(), index_extra, patch_count * index_size, index_base, index))
    {
        return false;
    }
    if (!view_region(values["bufferView"].GetUint(), value_extra, patch_count * value_size, value_base, index))
    {
        return false;
    }

    for (std::size_t p = 0; p < patch_count; ++p)
    {
        const std::uint32_t element = read_uint_component(index_base + p * index_size, index_component);
        if (element >= count)
        {
            warn("read_gltf: accessor {} 的 `sparse` 补丁索引 {} 越界（count={}）⇒ 拒绝",
                 index,
                 element,
                 count);
            return false;
        }
        const std::uint8_t* source = value_base + p * value_size;
        if (target_kind == AccessorTarget::UInt32)
        {
            (*static_cast<UIntArray*>(&target))[element] = read_uint_component(source, component);
        }
        else if (target_kind == AccessorTarget::UInt16)
        {
            (*static_cast<UShortArray*>(&target))[element] =
                static_cast<std::uint16_t>(read_uint_component(source, component));
        }
        else
        {
            float patch_values[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            read_element_float(source, layout, component, patch_values);
            if (target_kind == AccessorTarget::Vec2)
            {
                (*static_cast<Vec2Array*>(&target))[element] = vec2(patch_values[0], patch_values[1]);
            }
            else if (target_kind == AccessorTarget::Vec4)
            {
                (*static_cast<Vec4Array*>(&target))[element] =
                    vec4(patch_values[0], patch_values[1], patch_values[2], patch_values[3]);
            }
            else
            {
                (*static_cast<Vec3Array*>(&target))[element] =
                    vec3(patch_values[0], patch_values[1], patch_values[2]);
            }
        }
    }
    return true;
}

ref_ptr<Data> Reader::build_accessor(rapidjson::SizeType index, bool keep_vec4)
{
    if (!doc_.HasMember("accessors") || index >= doc_["accessors"].Size())
    {
        warn("read_gltf: accessor 索引 {} 越界", index);
        return nullptr;
    }
    const rapidjson::Value& accessor = doc_["accessors"][index];
    if (!accessor.IsObject() || !accessor.HasMember("componentType") || !accessor["componentType"].IsInt()
        || !accessor.HasMember("type") || !accessor["type"].IsString() || !accessor.HasMember("count")
        || !accessor["count"].IsUint())
    {
        warn("read_gltf: accessor {} 缺 `componentType` / `type` / `count`", index);
        return nullptr;
    }
    const int component = accessor["componentType"].GetInt();
    const std::string type = accessor["type"].GetString();
    const std::size_t count = accessor["count"].GetUint();
    if (count == 0u)
    {
        warn("read_gltf: accessor {} 的 `count` 为 0 ⇒ 拒绝", index);
        return nullptr;
    }

    // 分量布局（G8）：核心规范的类型 + `KHR_mesh_quantization` 的量化形态（含归一化反量化）
    const bool normalized =
        accessor.HasMember("normalized") && accessor["normalized"].IsBool() && accessor["normalized"].GetBool();
    ElementLayout layout;
    if (!element_layout(component, type, normalized, layout))
    {
        warn("read_gltf: accessor {} 的组合不受支持（componentType={} type='{}'）", index, component, type);
        return nullptr;
    }
    // `SCALAR` 在本引擎只用于**索引** ⇒ 必须是整数分量（FLOAT / 归一化 SCALAR 一律拒绝，不猜）
    if (layout.component_count == 1u && (layout.is_float || layout.normalized))
    {
        warn("read_gltf: accessor {} 是 FLOAT / 归一化 SCALAR（本引擎只用 SCALAR 表索引）⇒ 拒绝", index);
        return nullptr;
    }
    if (layout.component_count == 4u && !keep_vec4 && warned_vec4_attribute_ == false)
    {
        // `VEC4` 只可能来自 `COLOR_0`（`TANGENT` 未落字段）⇒ 落点是 `Vec3Array`，alpha 无处存放
        //（唯一的例外 = 逐实例 `ROTATION`：它四个分量全都要 ⇒ 走 `keep_vec4`，见上）
        warn("read_gltf: accessor {} 是 VEC4 ⇒ 只取前三分量（顶点色 alpha 本引擎无处存放；"
             "本提示只出现一次）",
             index);
        warned_vec4_attribute_ = true;
    }

    const std::size_t element = layout.component_count * layout.component_size;
    const AccessorTarget target = type == "VEC2"                                      ? AccessorTarget::Vec2
                                  : (type == "VEC4" && keep_vec4)                     ? AccessorTarget::Vec4
                                  : type != "SCALAR"                                  ? AccessorTarget::Vec3
                                  : component == kComponentUnsignedInt                ? AccessorTarget::UInt32
                                                                                      : AccessorTarget::UInt16;

    // 基底：`bufferView` **可缺省**（G9 的 `sparse` 合法形态 ⇒ 全零基底，再由补丁覆盖）
    const std::uint8_t* base = nullptr;
    std::size_t stride = element;
    if (accessor.HasMember("bufferView"))
    {
        if (!accessor["bufferView"].IsUint())
        {
            warn("read_gltf: accessor {} 的 `bufferView` 不是无符号整数", index);
            return nullptr;
        }
        const rapidjson::SizeType view_index = accessor["bufferView"].GetUint();
        if (!doc_.HasMember("bufferViews") || view_index >= doc_["bufferViews"].Size())
        {
            warn("read_gltf: accessor {} 的 bufferView 索引 {} 越界", index, view_index);
            return nullptr;
        }
        const rapidjson::Value& view = doc_["bufferViews"][view_index];
        // `byteStride`（G1）：顶点属性视图规范要求显式给间距；缺省 / 0 = 紧凑（间距 = 元素大小）
        const std::size_t stride_raw = view.HasMember("byteStride") ? view["byteStride"].GetUint64() : 0u;
        stride = stride_raw != 0u ? stride_raw : element;
        if (stride < element)
        {
            warn("read_gltf: accessor {} 的 byteStride {} 小于元素大小 {} ⇒ 已拒绝", index, stride, element);
            return nullptr;
        }
        const std::size_t byte_offset =
            accessor.HasMember("byteOffset") ? accessor["byteOffset"].GetUint64() : 0u;
        // 真正用到的尾字节 = 末元素起点 + 该元素大小（交错时按 stride 递进，不是 count × 元素大小）
        if (!view_region(view_index, byte_offset, (count - 1u) * stride + element, base, index))
        {
            return nullptr;
        }
    }
    else if (!accessor.HasMember("sparse"))
    {
        warn("read_gltf: accessor {} 既无 `bufferView` 也无 `sparse` ⇒ 拒绝", index);
        return nullptr;
    }

    // 落点：顶点属性 ⇒ float 数组（`VEC4` 取前三分量）；索引 ⇒ 整数数组（`UNSIGNED_BYTE` 拓宽到 `uint16`）
    const auto container = static_cast<std::uint32_t>(count);
    if (target == AccessorTarget::Vec2)
    {
        auto array = Vec2Array::create(container, vec2(0.0f, 0.0f));
        if (base != nullptr)
        {
            for (std::size_t i = 0; i < count; ++i)
            {
                float values[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                read_element_float(base + i * stride, layout, component, values);
                (*array)[i] = vec2(values[0], values[1]);
            }
        }
        if (accessor.HasMember("sparse") && !apply_sparse(accessor, index, layout, component, *array, target, count))
        {
            return nullptr;
        }
        return array;
    }
    if (target == AccessorTarget::Vec3)
    {
        auto array = Vec3Array::create(container, vec3(0.0f, 0.0f, 0.0f));
        if (base != nullptr)
        {
            for (std::size_t i = 0; i < count; ++i)
            {
                float values[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                read_element_float(base + i * stride, layout, component, values);
                (*array)[i] = vec3(values[0], values[1], values[2]);
            }
        }
        if (accessor.HasMember("sparse") && !apply_sparse(accessor, index, layout, component, *array, target, count))
        {
            return nullptr;
        }
        return array;
    }
    if (target == AccessorTarget::Vec4)
    {
        auto array = Vec4Array::create(container, vec4(0.0f, 0.0f, 0.0f, 0.0f));
        if (base != nullptr)
        {
            for (std::size_t i = 0; i < count; ++i)
            {
                float values[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                read_element_float(base + i * stride, layout, component, values);
                (*array)[i] = vec4(values[0], values[1], values[2], values[3]);
            }
        }
        if (accessor.HasMember("sparse") && !apply_sparse(accessor, index, layout, component, *array, target, count))
        {
            return nullptr;
        }
        return array;
    }
    if (target == AccessorTarget::UInt32)
    {
        auto array = UIntArray::create(container, 0u);
        if (base != nullptr)
        {
            for (std::size_t i = 0; i < count; ++i)
            {
                (*array)[i] = read_uint_component(base + i * stride, component);
            }
        }
        if (accessor.HasMember("sparse") && !apply_sparse(accessor, index, layout, component, *array, target, count))
        {
            return nullptr;
        }
        return array;
    }
    auto array = UShortArray::create(container, static_cast<std::uint16_t>(0u));
    if (base != nullptr)
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            (*array)[i] = static_cast<std::uint16_t>(read_uint_component(base + i * stride, component));
        }
    }
    if (accessor.HasMember("sparse") && !apply_sparse(accessor, index, layout, component, *array, target, count))
    {
        return nullptr;
    }
    return array;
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
        const rapidjson::SizeType buffer_index = view.HasMember("buffer") ? view["buffer"].GetUint() : 0u;
        if (buffer_index >= buffers_.size())
        {
            warn("read_gltf: images[{}] 的 bufferView 指向越界的 buffer {} ⇒ 该贴图已跳过",
                 index,
                 buffer_index);
            return nullptr;
        }
        const std::vector<std::uint8_t>& buffer = buffers_[buffer_index];
        const std::uint64_t offset =
            view.HasMember("byteOffset") ? view["byteOffset"].GetUint64() : 0u;
        const std::uint64_t length = view["byteLength"].GetUint64();
        if (offset + length > buffer.size())
        {
            warn("read_gltf: images[{}] 的 bufferView 超出 buffer（{} + {} > {}）⇒ 该贴图已跳过",
                 index,
                 offset,
                 length,
                 buffer.size());
            return nullptr;
        }
        const auto first = buffer.begin() + static_cast<std::ptrdiff_t>(offset);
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

ref_ptr<Shape> Reader::build_shape(rapidjson::SizeType index)
{
    if (index < shapes_.size() && shapes_[index] != nullptr)
    {
        return shapes_[index];
    }
    if (!doc_.HasMember("shapes") || index >= doc_["shapes"].Size())
    {
        warn("read_gltf: shape 索引 {} 越界", index);
        return nullptr;
    }
    const rapidjson::Value& value = doc_["shapes"][index];
    if (!value.HasMember("type") || !value["type"].IsString())
    {
        warn("read_gltf: shapes[{}] 缺 type", index);
        return nullptr;
    }
    const std::string type = value["type"].GetString();

    ref_ptr<Shape> shape;
    if (type == "box")
    {
        auto box = BoxShape::create();
        if (value.HasMember("box") && value["box"].IsObject() && value["box"].HasMember("size"))
        {
            const rapidjson::Value& size = value["box"]["size"];
            if (size.IsArray() && size.Size() >= 3u && size[0].IsNumber() && size[1].IsNumber()
                && size[2].IsNumber())
            {
                box->size = vec3(size[0].GetFloat(), size[1].GetFloat(), size[2].GetFloat());
            }
        }
        shape = box;
    }
    else if (type == "sphere")
    {
        auto sphere = SphereShape::create();
        if (value.HasMember("sphere") && value["sphere"].IsObject() && value["sphere"].HasMember("radius")
            && value["sphere"]["radius"].IsNumber())
        {
            sphere->radius = value["sphere"]["radius"].GetFloat();
        }
        shape = sphere;
    }
    else if (type == "capsule")
    {
        auto capsule = CapsuleShape::create();
        if (value.HasMember("capsule") && value["capsule"].IsObject())
        {
            const rapidjson::Value& c = value["capsule"];
            if (c.HasMember("height") && c["height"].IsNumber())
            {
                capsule->height = c["height"].GetFloat();
            }
            if (c.HasMember("radiusBottom") && c["radiusBottom"].IsNumber())
            {
                capsule->radius_bottom = c["radiusBottom"].GetFloat();
            }
            if (c.HasMember("radiusTop") && c["radiusTop"].IsNumber())
            {
                capsule->radius_top = c["radiusTop"].GetFloat();
            }
        }
        shape = capsule;
    }
    else if (type == "cylinder")
    {
        auto cylinder = CylinderShape::create();
        if (value.HasMember("cylinder") && value["cylinder"].IsObject())
        {
            const rapidjson::Value& c = value["cylinder"];
            if (c.HasMember("height") && c["height"].IsNumber())
            {
                cylinder->height = c["height"].GetFloat();
            }
            if (c.HasMember("radiusBottom") && c["radiusBottom"].IsNumber())
            {
                cylinder->radius_bottom = c["radiusBottom"].GetFloat();
            }
            if (c.HasMember("radiusTop") && c["radiusTop"].IsNumber())
            {
                cylinder->radius_top = c["radiusTop"].GetFloat();
            }
        }
        shape = cylinder;
    }
    else if (type == "plane")
    {
        auto plane = PlaneShape::create();
        if (value.HasMember("plane") && value["plane"].IsObject())
        {
            const rapidjson::Value& p = value["plane"];
            if (p.HasMember("sizeX") && p["sizeX"].IsNumber())
            {
                plane->size_x = p["sizeX"].GetFloat();
            }
            if (p.HasMember("sizeZ") && p["sizeZ"].IsNumber())
            {
                plane->size_z = p["sizeZ"].GetFloat();
            }
        }
        shape = plane;
    }
    else
    {
        warn("read_gltf: shapes[{}] 的 type '{}' 未知 ⇒ 已忽略", index, type);
        return nullptr;
    }

    shapes_[index] = shape;
    return shape;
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
        if (!texture.IsObject())
        {
            warn("read_gltf: textures[{}] 不是对象 ⇒ 该贴图已忽略", t);
            return {};
        }
        // 源解析顺序 = **第二源优先（basisu → webp）→ 回退核心 `source`（PNG / JPEG）**。
        // 这是两个容器扩展共同的规范语义（注册表：'纹理上的第二源 + 原 `source` 作回退'）⇒ 第二源
        // **坏掉也要能退回**，所以这里用 `image_at()` 的 nullptr 当回退触发条件，而不是只看 JSON
        // 字段齐不齐（"字段齐但字节坏"是真实情形：`decode_image` 返回 nullptr）。
        const auto source_image = [this, &texture, t]() -> ref_ptr<Image> {
            const rapidjson::Value* extensions = nullptr;
            if (texture.HasMember("extensions") && texture["extensions"].IsObject())
            {
                extensions = &texture["extensions"];
            }
            for (const char* extension_name : kSecondSourceExtensions)
            {
                if (extensions == nullptr)
                {
                    break;
                }
                // ⚠️ 必须先用 `HasMember` 判：rapidjson 对**缺失键**取 `operator[]` 会 assert/abort
                //（实测踩到：basisu 第二源坏掉、回退去查 `EXT_texture_webp` 而该键不存在 ⇒ 崩进程）。
                if (!extensions->HasMember(extension_name))
                {
                    continue;
                }
                const rapidjson::Value& extension = (*extensions)[extension_name];
                if (!extension.IsObject() || !extension.HasMember("source") || !extension["source"].IsUint())
                {
                    continue;
                }
                const rapidjson::SizeType second_source = extension["source"].GetUint();
                if (ref_ptr<Image> second_image = image_at(second_source); second_image != nullptr)
                {
                    return second_image;
                }
                warn("read_gltf: textures[{}] 的 `{}` 第二源（images[{}]）不可用 ⇒ 继续回退", t, extension_name,
                     second_source);
            }
            if (!texture.HasMember("source") || !texture["source"].IsUint())
            {
                // 实测：`textures` 缺 `source` 校验器报 **0 error**（不把关）⇒ 必须本侧拦。
                // 无回退的 `KHR_texture_basisu` 文件也会走到这里（那是"第二源坏掉且无回退"）。
                warn("read_gltf: textures[{}] 既无可用第二源、也无核心 `source`"
                     "（实测校验器不把关 ⇒ 本侧自查）⇒ 该贴图已忽略", t);
                return {};
            }
            return image_at(texture["source"].GetUint());
        };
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
        return source_image();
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
        // glTF 规范：`metallicFactor` / `roughnessFactor` **缺省均为 1.0** ⇒ 这里显式落默认值。
        // ⚠️ **不能靠 `Material` 的类默认值兜底**：那里的 `metallic_factor = 0.0f` 是为"完全没有
        //    PBR 信息的程序化材质"刻意取的（见 material.h）。凡**省略该键**的资产
        //    （MetalRoughSpheres / DamagedHelmet …）会被读成**全电介质** ⇒ 金属的镜面响应整条消失、
        //    渲染成哑光"石头"（实测：DamagedHelmet 面罩本应是光泽深色，读出来是均匀哑光）。
        //    此前没有任何用例走过"省略该键"这条路 —— ToyCar 显式写了两个 factor，`t1`/`t1mr`
        //    是显式赋值 ⇒ 这个缺口一路漏过了全部门禁。
        material->metallic_factor = pbr.HasMember("metallicFactor")
                                        ? static_cast<float>(pbr["metallicFactor"].GetDouble())
                                        : 1.0f;
        material->roughness_factor = pbr.HasMember("roughnessFactor")
                                         ? static_cast<float>(pbr["roughnessFactor"].GetDouble())
                                         : 1.0f;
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
    // v6 批次 3 步 1：遮蔽贴图（glTF `occlusionTexture`，**核心键**、非扩展）—— `R` 通道为遮蔽因子。
    // 缺省 ⇒ 保持 `Material` 构造默认（无贴图 + 强度 1.0 = 规范默认）。
    // `strength`（规范 `minimum: 0`）非法 / NaN ⇒ **不采用**并提示（不静默吃非法值，同 `emissiveStrength` 域校验）。
    if (value.HasMember("occlusionTexture"))
    {
        const rapidjson::Value& occlusion = value["occlusionTexture"];
        material->occlusion_image = texture_image(occlusion, "occlusionTexture");
        if (occlusion.IsObject() && occlusion.HasMember("strength") && occlusion["strength"].IsNumber())
        {
            const double strength = occlusion["strength"].GetDouble();
            if (strength >= 0.0) // 反向判断同时拦住 NaN
            {
                material->occlusion_strength = static_cast<float>(strength);
            }
            else
            {
                warn("read_gltf: materials[{}] 的 occlusionTexture.strength = {} 非法（规范 minimum 0）"
                     "⇒ 按默认 1.0 处理",
                     index,
                     strength);
            }
        }
    }
    // v6 批次 3 步 2：法线贴图（glTF `normalTexture`，**核心键**）—— 切线空间扰动法线（`2·rgb − 1`）。
    // 缺省 ⇒ 保持 `Material` 构造默认（无贴图 + 强度 1.0 = 规范默认）。
    // ⚠️ `scale` 规范**未设下限**（与 `occlusionTexture.strength` 的 `minimum: 0` **不同**）⇒ 负值**合法**
    //    （等价于翻转扰动方向），故此处**不做** >= 0 校验，只拦 NaN（`v == v` 为假即 NaN）。
    if (value.HasMember("normalTexture"))
    {
        const rapidjson::Value& normal = value["normalTexture"];
        material->normal_image = texture_image(normal, "normalTexture");
        if (normal.IsObject() && normal.HasMember("scale") && normal["scale"].IsNumber())
        {
            const double scale = normal["scale"].GetDouble();
            // 仅拦 NaN：`NaN` 是唯一既不 `>= 0` 也不 `<= 0` 的值（规范无下限 ⇒ 负值合法，不校验符号）。
            if (scale >= 0.0 || scale <= 0.0)
            {
                material->normal_scale = static_cast<float>(scale);
            }
            else
            {
                warn("read_gltf: materials[{}] 的 normalTexture.scale = {} 非法（NaN）⇒ 按默认 1.0 处理",
                     index,
                     scale);
            }
        }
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
    // ---- P2 材质级扩展（2026-10-13 素材库兼容性审计后补；**读取侧完整接**，着色层分期）---------
    // `KHR_texture_transform`：规则挂在 **textureInfo** 上 ⇒ 逐通道读一份（7 个通道）。
    // 规范要点：扩展里的 `texCoord` 若出现则**覆盖** `textureInfo` 自己的 `texCoord`（核心键）⇒
    // 这里把两者折成**一个有效值**存进 `TextureTransform::tex_coord`（缺省 0 = TEXCOORD_0）。
    // 扩展键**全部可选**（各自有规范默认值）⇒ 逐键判存在，缺省即保持默认。
    const auto read_transform = [](const rapidjson::Value& parent, const char* key) -> TextureTransform {
        TextureTransform transform;
        if (!parent.IsObject() || !parent.HasMember(key))
        {
            return transform;
        }
        const rapidjson::Value& info = parent[key];
        if (!info.IsObject())
        {
            return transform;
        }
        if (info.HasMember("texCoord") && info["texCoord"].IsUint()) // 核心键（规范默认 0）
        {
            transform.tex_coord = info["texCoord"].GetUint();
        }
        if (!info.HasMember("extensions") || !info["extensions"].IsObject()
            || !info["extensions"].HasMember(kTextureTransformExtension))
        {
            return transform;
        }
        const rapidjson::Value& extension = info["extensions"][kTextureTransformExtension];
        if (!extension.IsObject())
        {
            return transform;
        }
        if (extension.HasMember("offset") && extension["offset"].IsArray() && extension["offset"].Size() == 2u)
        {
            transform.offset = vec2(static_cast<float>(extension["offset"][0].GetDouble()),
                                    static_cast<float>(extension["offset"][1].GetDouble()));
        }
        if (extension.HasMember("rotation") && extension["rotation"].IsNumber())
        {
            transform.rotation = static_cast<float>(extension["rotation"].GetDouble());
        }
        if (extension.HasMember("scale") && extension["scale"].IsArray() && extension["scale"].Size() == 2u)
        {
            transform.scale = vec2(static_cast<float>(extension["scale"][0].GetDouble()),
                                   static_cast<float>(extension["scale"][1].GetDouble()));
        }
        if (extension.HasMember("texCoord") && extension["texCoord"].IsUint())
        {
            transform.tex_coord = extension["texCoord"].GetUint(); // 扩展覆盖核心键
        }
        return transform;
    };

    if (value.HasMember("pbrMetallicRoughness") && value["pbrMetallicRoughness"].IsObject())
    {
        const rapidjson::Value& pbr = value["pbrMetallicRoughness"];
        material->base_color_transform = read_transform(pbr, "baseColorTexture");
        material->metallic_roughness_transform = read_transform(pbr, "metallicRoughnessTexture");
    }
    material->emissive_transform = read_transform(value, "emissiveTexture");
    material->occlusion_transform = read_transform(value, "occlusionTexture");
    material->normal_transform = read_transform(value, "normalTexture");

    // `KHR_materials_unlit` / `KHR_materials_sheen`（材质级扩展；与上面 `emissive_strength` 同一处
    // `extensions` 对象，这里**另起一块**是因为要复用上面刚定义的 `read_transform`）。
    if (value.HasMember("extensions") && value["extensions"].IsObject())
    {
        const rapidjson::Value& extensions = value["extensions"];
        // `unlit`：**扩展对象存在即生效**（规范形态为空对象 `{}`）。
        material->unlit = extensions.HasMember(kUnlitExtension);
        // `sheen`：两个 factor（规范默认 sheenColorFactor = (0,0,0) ⇒ 无光泽层、
        // sheenRoughnessFactor = 0）+ 两张可选贴图（各自可带 textureInfo / 变换）。
        if (extensions.HasMember(kSheenExtension) && extensions[kSheenExtension].IsObject())
        {
            const rapidjson::Value& sheen = extensions[kSheenExtension];
            if (sheen.HasMember("sheenColorFactor") && sheen["sheenColorFactor"].IsArray()
                && sheen["sheenColorFactor"].Size() == 3u)
            {
                auto* out = reinterpret_cast<float*>(&material->sheen_color_factor);
                for (rapidjson::SizeType i = 0; i < 3u; ++i)
                {
                    out[i] = static_cast<float>(sheen["sheenColorFactor"][i].GetDouble());
                }
            }
            if (sheen.HasMember("sheenRoughnessFactor") && sheen["sheenRoughnessFactor"].IsNumber())
            {
                material->sheen_roughness_factor = static_cast<float>(sheen["sheenRoughnessFactor"].GetDouble());
            }
            if (sheen.HasMember("sheenColorTexture"))
            {
                material->sheen_color_image = texture_image(sheen["sheenColorTexture"], "sheenColorTexture");
            }
            if (sheen.HasMember("sheenRoughnessTexture"))
            {
                material->sheen_roughness_image =
                    texture_image(sheen["sheenRoughnessTexture"], "sheenRoughnessTexture");
            }
            material->sheen_color_transform = read_transform(sheen, "sheenColorTexture");
            material->sheen_roughness_transform = read_transform(sheen, "sheenRoughnessTexture");
        }
        // v8 主线二（2026-11-05）：`KHR_materials_clearcoat` —— 清漆层（数据承载，着色未接）。
        // 规范默认 clearcoatFactor = 0、clearcoatRoughnessFactor = 0 ⇒ 缺键时保持默认即可。
        if (extensions.HasMember(kClearcoatExtension) && extensions[kClearcoatExtension].IsObject())
        {
            const rapidjson::Value& coat = extensions[kClearcoatExtension];
            if (coat.HasMember("clearcoatFactor") && coat["clearcoatFactor"].IsNumber())
            {
                material->clearcoat_factor = static_cast<float>(coat["clearcoatFactor"].GetDouble());
            }
            if (coat.HasMember("clearcoatRoughnessFactor") && coat["clearcoatRoughnessFactor"].IsNumber())
            {
                material->clearcoat_roughness_factor =
                    static_cast<float>(coat["clearcoatRoughnessFactor"].GetDouble());
            }
            if (coat.HasMember("clearcoatTexture"))
            {
                material->clearcoat_image = texture_image(coat["clearcoatTexture"], "clearcoatTexture");
            }
            if (coat.HasMember("clearcoatRoughnessTexture"))
            {
                material->clearcoat_roughness_image =
                    texture_image(coat["clearcoatRoughnessTexture"], "clearcoatRoughnessTexture");
            }
            if (coat.HasMember("clearcoatNormalTexture"))
            {
                material->clearcoat_normal_image =
                    texture_image(coat["clearcoatNormalTexture"], "clearcoatNormalTexture");
            }
            material->clearcoat_transform = read_transform(coat, "clearcoatTexture");
            material->clearcoat_roughness_transform = read_transform(coat, "clearcoatRoughnessTexture");
            material->clearcoat_normal_transform = read_transform(coat, "clearcoatNormalTexture");
        }
        // `KHR_materials_ior`：折射率。规范默认 1.5 ⇒ 缺键时保持默认。
        if (extensions.HasMember(kIorExtension) && extensions[kIorExtension].IsObject())
        {
            const rapidjson::Value& ior_ext = extensions[kIorExtension];
            if (ior_ext.HasMember("ior") && ior_ext["ior"].IsNumber())
            {
                material->ior = static_cast<float>(ior_ext["ior"].GetDouble());
            }
        }
        // `KHR_materials_specular`：电介质镜面强度 / 色相。规范默认
        // specularFactor = 1、specularColorFactor = (1,1,1) ⇒ 缺键时保持默认。
        if (extensions.HasMember(kSpecularExtension) && extensions[kSpecularExtension].IsObject())
        {
            const rapidjson::Value& spec = extensions[kSpecularExtension];
            if (spec.HasMember("specularFactor") && spec["specularFactor"].IsNumber())
            {
                material->specular_factor = static_cast<float>(spec["specularFactor"].GetDouble());
            }
            if (spec.HasMember("specularColorFactor") && spec["specularColorFactor"].IsArray()
                && spec["specularColorFactor"].Size() == 3u)
            {
                auto* out = reinterpret_cast<float*>(&material->specular_color_factor);
                for (rapidjson::SizeType i = 0; i < 3u; ++i)
                {
                    out[i] = static_cast<float>(spec["specularColorFactor"][i].GetDouble());
                }
            }
            if (spec.HasMember("specularTexture"))
            {
                material->specular_image = texture_image(spec["specularTexture"], "specularTexture");
            }
            if (spec.HasMember("specularColorTexture"))
            {
                material->specular_color_image =
                    texture_image(spec["specularColorTexture"], "specularColorTexture");
            }
            material->specular_transform = read_transform(spec, "specularTexture");
            material->specular_color_transform = read_transform(spec, "specularColorTexture");
        }
    }

    // 本引擎几何只有**一套** `tex_coord_array`，shader 里所有贴图共用同一个 `uv` ⇒ 要求
    // TEXCOORD_1+ 的通道**无法正确采样**。逐材质提示一次（有界：每材质一条），不静默吞掉。
    const bool needs_extra_tex_coord =
        material->base_color_transform.tex_coord != 0u || material->emissive_transform.tex_coord != 0u
        || material->metallic_roughness_transform.tex_coord != 0u || material->occlusion_transform.tex_coord != 0u
        || material->normal_transform.tex_coord != 0u || material->sheen_color_transform.tex_coord != 0u
        || material->sheen_roughness_transform.tex_coord != 0u
        // v8 主线二（2026-11-05）：clearcoat / specular 的新通道同样要计入（否则不提示）。
        || material->clearcoat_transform.tex_coord != 0u
        || material->clearcoat_roughness_transform.tex_coord != 0u
        || material->clearcoat_normal_transform.tex_coord != 0u
        || material->specular_transform.tex_coord != 0u || material->specular_color_transform.tex_coord != 0u;
    if (needs_extra_tex_coord)
    {
        warn("read_gltf: materials[{}] 有通道要求 TEXCOORD_1+ 的 UV 集，而本引擎几何只有一套 UV"
             " ⇒ 该通道按 TEXCOORD_0 采样（画面可能不准）",
             index);
    }
    apply_extras(*material, value);

    materials_[index] = material;
    return material;
}

// `KHR_texture_transform` 的**材质级有效变换**（`TT1` = A 路线：折进唯一一条 UV）。
// 降级口径（`TT3`）：只在**实际存在的贴图**（该通道有 `image`）之间变换**完全一致**且
// `texCoord == 0` 时折入；否则 `transform` 保持恒等并置 `dropped`（调用方据此 warn 一次）。
struct EffectiveUv
{
    TextureTransform transform;
    bool dropped = false;
};

EffectiveUv effective_uv_transform(const Material& material)
{
    const TextureTransform* candidates[5] = {&material.base_color_transform, &material.emissive_transform,
                                             &material.metallic_roughness_transform, &material.occlusion_transform,
                                             &material.normal_transform};
    const void* images[5] = {material.base_color_image.get(), material.emissive_image.get(),
                             material.metallic_roughness_image.get(), material.occlusion_image.get(),
                             material.normal_image.get()};

    EffectiveUv result;
    const TextureTransform* chosen = nullptr;
    bool non_identity_seen = false;
    for (std::size_t i = 0; i < 5; ++i)
    {
        if (images[i] == nullptr)
        {
            continue; // 该通道无贴图 ⇒ 不参与
        }
        if (candidates[i]->tex_coord != 0u)
        {
            // 多套 UV 集（本引擎只有一套）⇒ 一律不折（UV 保持原样）。
            result.dropped = non_identity_seen || !candidates[i]->is_identity();
            return result;
        }
        if (candidates[i]->is_identity())
        {
            continue;
        }
        non_identity_seen = true;
        if (chosen == nullptr)
        {
            chosen = candidates[i];
            result.transform = *chosen;
        }
        else if (chosen->offset.x != candidates[i]->offset.x || chosen->offset.y != candidates[i]->offset.y
                 || chosen->rotation != candidates[i]->rotation || chosen->scale.x != candidates[i]->scale.x
                 || chosen->scale.y != candidates[i]->scale.y)
        {
            // 各通道变换不一致 ⇒ 一条 UV 表达不了 ⇒ 不折（TT3）。
            result.transform = TextureTransform{};
            result.dropped = true;
            return result;
        }
    }
    return result; // 无贴图 / 全恒等 ⇒ 恒等（构造性零扰动）
}

// 把材质级 UV 变换折进几何 UV：`uv' = offset + R(rotation) · (scale ⊙ uv)`（glTF 规范围绕原点
// 逆时针）。**新建数组**而非就改源数组（源可能被多个 geometry 共享；且新指针天然让顶点缓存键区分）。
void apply_material_uv_transform(Geometry& geometry, const TextureTransform& transform)
{
    const ref_ptr<Vec2Array> source = geometry.tex_coord_array.cast<Vec2Array>();
    if (source == nullptr)
    {
        return;
    }
    const float c = std::cos(transform.rotation);
    const float s = std::sin(transform.rotation);
    auto transformed = Vec2Array::create(static_cast<std::uint32_t>(source->value_count()));
    for (std::size_t i = 0; i < source->value_count(); ++i)
    {
        const vec2 uv = (*source)[i];
        const float sx = uv.x * transform.scale.x;
        const float sy = uv.y * transform.scale.y;
        (*transformed)[i] = vec2{transform.offset.x + c * sx - s * sy, transform.offset.y + s * sx + c * sy};
    }
    geometry.tex_coord_array = transformed;
}

ref_ptr<Geometry> Reader::build_primitive(const rapidjson::Value& mesh, rapidjson::SizeType primitive_index,
                                         rapidjson::SizeType mesh_index)
{
    const rapidjson::Value& primitive = mesh["primitives"][primitive_index];
    if (!primitive.IsObject())
    {
        warn("read_gltf: mesh {} 的 primitive {} 不是对象 ⇒ 已跳过", mesh_index, primitive_index);
        return nullptr;
    }
    // `mode`（G6）：缺省 = 4（TRIANGLES）。
    //   5 = TRIANGLE_STRIP / 6 = TRIANGLE_FAN ⇒ 按规范**精确三角面片化**（无损变换，不是猜拓扑）；
    //   0~3（点 / 线）不是三角拓扑 ⇒ 跳过（不按三角形错连）。
    const int mode = primitive.HasMember("mode") && primitive["mode"].IsInt()
                         ? primitive["mode"].GetInt()
                         : kPrimitiveModeTriangles;
    const bool needs_triangulation =
        mode == kPrimitiveModeTriangleStrip || mode == kPrimitiveModeTriangleFan;
    if (mode != kPrimitiveModeTriangles && !needs_triangulation)
    {
        warn("read_gltf: mesh {} 的 primitive {} 的 mode = {} 不是三角拓扑（本引擎只读 4 = TRIANGLES，"
             "5/6 = STRIP/FAN 会被精确三角面片化）⇒ 已跳过（不按三角形错连）",
             mesh_index,
             primitive_index,
             mode);
        return nullptr;
    }
    if (!primitive.HasMember("attributes") || !primitive["attributes"].IsObject())
    {
        warn("read_gltf: mesh {} 的 primitive {} 缺 attributes ⇒ 已跳过", mesh_index, primitive_index);
        return nullptr;
    }
    const rapidjson::Value& attributes = primitive["attributes"];
    if (!attributes.HasMember("POSITION"))
    {
        warn("read_gltf: mesh {} 的 primitive {} 无 POSITION ⇒ 已跳过", mesh_index, primitive_index);
        return nullptr;
    }

    // `KHR_draco_mesh_compression`：属性与拓扑**都在 Draco 流里**，对应 accessor 没有
    // `bufferView` ⇒ `build_accessor` 会直接拒绝 ⇒ 走专用分支（放在 POSITION 检查之后、
    // 常规建几何之前；Draco 必给三角拓扑，故上面的 `mode` 检查对它同样适用）。
    if (primitive.HasMember("extensions") && primitive["extensions"].IsObject()
        && primitive["extensions"].HasMember(kDracoExtension))
    {
        return build_draco_primitive(primitive, mesh_index, primitive_index);
    }

    auto geometry = Geometry::create();
    geometry->vertex_array = build_accessor(attributes["POSITION"].GetUint());
    if (geometry->vertex_array == nullptr)
    {
        warn("read_gltf: mesh {} 的 primitive {} 的 POSITION 读取失败 ⇒ 已跳过",
             mesh_index,
             primitive_index);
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
    // v7 `V7.5` 蒙皮：`JOINTS_0`（关节索引，UINT8/USHORT 的 VEC4）与 `WEIGHTS_0`（权重）都读成
    // `Vec4Array`（float 承载）——关节索引 0~255 用 float 可精确表示，打包时再转回 `UINT8`。
    // `keep_vec4 = true`：这两个属性必须保留第 4 分量（与 `COLOR_0` 的"只取前三分量"规则不同）。
    if (attributes.HasMember("JOINTS_0") && attributes["JOINTS_0"].IsUint())
    {
        geometry->joints_array = build_accessor(attributes["JOINTS_0"].GetUint(), /*keep_vec4=*/true);
    }
    if (attributes.HasMember("WEIGHTS_0") && attributes["WEIGHTS_0"].IsUint())
    {
        geometry->weights_array = build_accessor(attributes["WEIGHTS_0"].GetUint(), /*keep_vec4=*/true);
    }

    // v7 `V7.5`：**morph targets 尚未实现** —— 这里**明确告警**，而不是静默忽略。
    //
    // 为什么必须告警：morph 是 glTF **核心**特性（不是扩展）⇒ 既不进 `extensionsRequired`（不会被拒读），
    // 也不会触发 `extensionsUsed` 的"不支持的扩展"提示。过去的做法是静默按**基础形状**渲染，
    // 表现为"模型看起来不对、但没有任何错误信息"，是最难排查的一类（见 `planning/morph.md` §8.2）。
    if (primitive.HasMember("targets") && primitive["targets"].IsArray() && !primitive["targets"].Empty())
    {
        auto morph = MorphData::create();
        for (const auto& target : primitive["targets"].GetArray())
        {
            if (!target.IsObject() || !target.HasMember("POSITION") || !target["POSITION"].IsUint())
            {
                continue; // 规范要求每 target 必须有 POSITION；缺了就是作者数据坏了
            }
            auto delta = build_accessor(target["POSITION"].GetUint()).cast<Vec3Array>();
            if (delta == nullptr)
            {
                warn("read_gltf: morph target 的 POSITION 增量读不出来 ⇒ 该 target 跳过");
                continue;
            }
            morph->position_deltas.push_back(std::move(delta));
        }

        const std::size_t targets = morph->target_count();
        if (targets > 0u)
        {
            // 缺省权重：`mesh.weights`（长度必须 == target 数；失配按本仓惯例 warn + 兜底）。
            if (mesh.HasMember("weights") && mesh["weights"].IsArray())
            {
                const auto& weights = mesh["weights"];
                if (weights.Size() == targets)
                {
                    morph->default_weights.reserve(targets);
                    for (const auto& w : weights.GetArray())
                    {
                        morph->default_weights.push_back(w.IsNumber() ? w.GetFloat() : 0.0f);
                    }
                }
                else
                {
                    warn("read_gltf: `mesh.weights` 有 {} 个而 target 有 {} 个（规范要求相等）⇒ 按全 0 处理",
                         weights.Size(), targets);
                }
            }
            if (morph->default_weights.size() != targets)
            {
                morph->default_weights.assign(targets, 0.0f); // 缺省 = 全 0 ⇒ 基础形状
            }
            morph_targets_seen_ += targets;
            geometry->morph = std::move(morph);
        }
    }
    if (primitive.HasMember("indices"))
    {
        geometry->indices = build_accessor(primitive["indices"].GetUint());
    }
    if (primitive.HasMember("material"))
    {
        geometry->material = build_material(primitive["material"].GetUint());
    }
    // 三角面片化（`mode` = 5 / 6 且配置已开）—— 必须在补法线**之前**：补法线按三角形列表求面法线
    if (needs_triangulation && !triangulate_primitive(*geometry, mode, mesh_index, primitive_index))
    {
        return nullptr;
    }
    // 缺 `NORMAL` 的补法线（默认不生成 ⇒ 不改既有行为）
    if (geometry->normal_array == nullptr && options_.missing_normal != GltfNormalSource::None
        && !generate_normals(*geometry, mesh_index, primitive_index))
    {
        return nullptr;
    }
    // `KHR_texture_transform`（`TT1` = A 路线）：把**材质级有效 UV 变换**折进几何 UV（唯一一条 UV）。
    // 默认全恒等 ⇒ 不折（构造性零扰动）；不一致 / 多 UV 集 ⇒ warn + 不折（`TT3`）。
    if (geometry->material != nullptr && geometry->tex_coord_array != nullptr)
    {
        const EffectiveUv effective = effective_uv_transform(*geometry->material);
        if (effective.dropped)
        {
            warn("read_gltf: meshes[{}].primitives[{}] 的 `KHR_texture_transform` 各通道变换不一致或需要多套"
                 " UV ⇒ 该变换已忽略（UV 保持原样）",
                 mesh_index,
                 primitive_index);
        }
        if (!effective.transform.is_identity())
        {
            apply_material_uv_transform(*geometry, effective.transform);
        }
    }
    return geometry;
}

ref_ptr<Geometry> Reader::build_draco_primitive(const rapidjson::Value& primitive, rapidjson::SizeType mesh_index,
                                                rapidjson::SizeType primitive_index)
{
    const rapidjson::Value& extension = primitive["extensions"][kDracoExtension];
    if (!extension.IsObject() || !extension.HasMember("bufferView") || !extension["bufferView"].IsUint()
        || !extension.HasMember("attributes") || !extension["attributes"].IsObject() || !doc_.HasMember("accessors"))
    {
        warn("read_gltf: mesh {} 的 primitive {} 的 KHR_draco_mesh_compression 形态非法"
             "（缺 `bufferView` / `attributes` / 无 `accessors`）⇒ 已跳过",
             mesh_index,
             primitive_index);
        return nullptr;
    }

    const std::uint8_t* compressed = nullptr;
    std::size_t compressed_size = 0u;
    if (!view_payload(extension["bufferView"].GetUint(),
                      std::format("mesh {} 的 primitive {} 的 Draco 扩展 bufferView", mesh_index, primitive_index),
                      compressed,
                      compressed_size))
    {
        warn("read_gltf: mesh {} 的 primitive {} 的 Draco 载荷不可读 ⇒ 已跳过", mesh_index, primitive_index);
        return nullptr;
    }

    // 属性表：以 `primitive.attributes` 为准遍历，去扩展 `attributes` 里取 Draco unique id
    //（规范形态：扩展的 `attributes` 是"glTF 属性名 → Draco unique id"的映射）。
    // ⚠️ 对应 accessor **没有 `bufferView`**，但 `componentType` / `type` / `normalized` 仍必读
    // —— 分量数与是否反量化都以它为准（见 io/geometry_codec.h 的判据说明）。
    const rapidjson::Value& attributes = primitive["attributes"];
    const rapidjson::Value& draco_ids = extension["attributes"];
    std::vector<detail::DracoAttribute> draco_attributes;
    for (const auto& entry : attributes.GetObject())
    {
        const std::string semantic = entry.name.GetString();
        // 本引擎只落这四个字段；`TANGENT` / `TEXCOORD_1…` 读了也无处放 ⇒ 不入表（不视为错误）
        if (semantic != "POSITION" && semantic != "NORMAL" && semantic != "TEXCOORD_0" && semantic != "COLOR_0")
        {
            continue;
        }
        if (!draco_ids.HasMember(entry.name.GetString()) || !draco_ids[entry.name.GetString()].IsUint()
            || !entry.value.IsUint() || entry.value.GetUint() >= doc_["accessors"].Size())
        {
            warn("read_gltf: mesh {} 的 primitive {} 的属性 '{}' 缺 Draco unique id 或 accessor 越界 ⇒ 已跳过",
                 mesh_index,
                 primitive_index,
                 semantic);
            return nullptr;
        }
        const rapidjson::Value& accessor = doc_["accessors"][entry.value.GetUint()];
        detail::DracoAttribute attribute;
        attribute.semantic = semantic;
        attribute.unique_id = draco_ids[entry.name.GetString()].GetUint();
        attribute.type =
            (accessor.HasMember("type") && accessor["type"].IsString()) ? accessor["type"].GetString() : "VEC3";
        attribute.component_type = accessor.HasMember("componentType") && accessor["componentType"].IsInt()
                                       ? accessor["componentType"].GetInt()
                                       : 0;
        attribute.normalized = accessor.HasMember("normalized") && accessor["normalized"].IsBool()
                               && accessor["normalized"].GetBool();
        draco_attributes.push_back(attribute);
    }

    // 索引：Draco 只给拓扑（面表），但 `componentType` 决定落成 `UIntArray` 还是 `UShortArray`
    int index_component_type = 0;
    if (primitive.HasMember("indices") && primitive["indices"].IsUint()
        && primitive["indices"].GetUint() < doc_["accessors"].Size())
    {
        const rapidjson::Value& indices = doc_["accessors"][primitive["indices"].GetUint()];
        if (indices.HasMember("componentType") && indices["componentType"].IsInt())
        {
            index_component_type = indices["componentType"].GetInt();
        }
    }

    auto geometry = Geometry::create();
    if (!detail::decode_draco_primitive(compressed, compressed_size, draco_attributes, index_component_type,
                                        *geometry))
    {
        return nullptr; // 具体原因（流头坏 / 属性缺失 / 拓扑空）已由解码层 warn
    }
    if (primitive.HasMember("material") && primitive["material"].IsUint())
    {
        geometry->material = build_material(primitive["material"].GetUint());
    }
    // `KHR_texture_transform`（同 `build_primitive`）：材质级有效 UV 变换折进唯一一条 UV。
    if (geometry->material != nullptr && geometry->tex_coord_array != nullptr)
    {
        const EffectiveUv effective = effective_uv_transform(*geometry->material);
        if (effective.dropped)
        {
            warn("read_gltf: meshes[{}].primitives[{}]（Draco）的 `KHR_texture_transform` 各通道不一致或需要"
                 "多套 UV ⇒ 该变换已忽略（UV 保持原样）",
                 mesh_index,
                 primitive_index);
        }
        if (!effective.transform.is_identity())
        {
            apply_material_uv_transform(*geometry, effective.transform);
        }
    }
    return geometry;
}

std::vector<std::uint32_t> Reader::vertex_sequence(const Geometry& geometry) const
{
    std::vector<std::uint32_t> sequence;
    if (const auto ushort_indices = geometry.indices.cast<UShortArray>(); ushort_indices != nullptr)
    {
        sequence.resize(ushort_indices->size());
        for (std::size_t i = 0; i < ushort_indices->size(); ++i)
        {
            sequence[i] = (*ushort_indices)[i];
        }
        return sequence;
    }
    if (const auto uint_indices = geometry.indices.cast<UIntArray>(); uint_indices != nullptr)
    {
        sequence.resize(uint_indices->size());
        for (std::size_t i = 0; i < uint_indices->size(); ++i)
        {
            sequence[i] = (*uint_indices)[i];
        }
        return sequence;
    }
    // 非索引几何：顶点本身就是序列（`Draw` 路径，见 `modern_path.cpp` / `gl_compat_path.cpp`）
    const std::size_t count = geometry.vertex_array != nullptr ? geometry.vertex_array->value_count() : 0u;
    sequence.resize(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        sequence[i] = static_cast<std::uint32_t>(i);
    }
    return sequence;
}

bool Reader::triangulate_primitive(Geometry& geometry, int mode, rapidjson::SizeType mesh_index,
                                   rapidjson::SizeType primitive_index)
{
    const std::vector<std::uint32_t> sequence = vertex_sequence(geometry);
    if (sequence.size() < 3u)
    {
        warn("read_gltf: mesh {} 的 primitive {} 是 mode = {} 但顶点 / 索引不足 3 个 ⇒ 已跳过",
             mesh_index,
             primitive_index,
             mode);
        return false;
    }

    // 三角形绕序（规范）：扇形恒为 (0, i+1, i+2)；条带的绕序**逐面交替** —— 奇数项要换前两点。
    const std::size_t triangle_count = sequence.size() - 2u;
    std::vector<std::uint32_t> triangles(triangle_count * 3u);
    for (std::size_t i = 0; i < triangle_count; ++i)
    {
        const bool flip = mode == kPrimitiveModeTriangleStrip && (i % 2u) == 1u;
        triangles[i * 3u] = flip ? sequence[i + 1u] : (mode == kPrimitiveModeTriangleFan ? sequence[0] : sequence[i]);
        triangles[i * 3u + 1u] = flip ? sequence[i] : sequence[i + 1u];
        triangles[i * 3u + 2u] = sequence[i + 2u];
    }

    // 索引宽度：能塞进 `uint16` 就用 `uint16`（与写出器 / 绘制路径的宽度判定一致）
    const std::uint32_t max_index =
        *std::max_element(triangles.begin(), triangles.end());
    const auto count = static_cast<std::uint32_t>(triangles.size());
    if (max_index <= 0xFFFFu)
    {
        auto array = UShortArray::create(count);
        for (std::size_t i = 0; i < triangles.size(); ++i)
        {
            (*array)[i] = static_cast<std::uint16_t>(triangles[i]);
        }
        geometry.indices = array;
    }
    else
    {
        auto array = UIntArray::create(count);
        for (std::size_t i = 0; i < triangles.size(); ++i)
        {
            (*array)[i] = triangles[i];
        }
        geometry.indices = array;
    }
    return true;
}

bool Reader::generate_normals(Geometry& geometry, rapidjson::SizeType mesh_index,
                              rapidjson::SizeType primitive_index)
{
    const auto positions = geometry.vertex_array.cast<Vec3Array>();
    if (positions == nullptr || !positions->data_available())
    {
        warn("read_gltf: mesh {} 的 primitive {} 补法线失败（POSITION 不是 vec3 数组）", mesh_index,
             primitive_index);
        return false;
    }
    const std::size_t vertex_count = positions->size();
    const std::vector<std::uint32_t> sequence = vertex_sequence(geometry);
    const std::size_t triangle_count = sequence.size() / 3u;
    if (triangle_count == 0u)
    {
        warn("read_gltf: mesh {} 的 primitive {} 补法线失败（没有完整三角面）⇒ 已跳过", mesh_index,
             primitive_index);
        return false;
    }
    if (warned_missing_normal_generated_ == false)
    {
        warn("read_gltf: 按 `GltfReadOptions::missing_normal`（{}）为缺 NORMAL 的几何补了法线"
             "（本提示只出现一次）",
             options_.missing_normal == GltfNormalSource::Flat ? "面法线（拆点）" : "顶点法线（光滑）");
        warned_missing_normal_generated_ = true;
    }

    // 逐面法线（`cross` 的模 = 2 × 面积 ⇒ 累加即**面积加权**）
    std::vector<vec3> face_normals(triangle_count, vec3(0.0f, 0.0f, 1.0f));
    std::size_t degenerate = 0u;
    for (std::size_t t = 0; t < triangle_count; ++t)
    {
        const std::uint32_t a = sequence[t * 3u];
        const std::uint32_t b = sequence[t * 3u + 1u];
        const std::uint32_t c = sequence[t * 3u + 2u];
        if (a >= vertex_count || b >= vertex_count || c >= vertex_count)
        {
            ++degenerate;
            continue;
        }
        const vec3 face = cross((*positions)[b] - (*positions)[a], (*positions)[c] - (*positions)[a]);
        const float area2 = length(face);
        if (area2 <= 1e-12f)
        {
            ++degenerate; // 退化面：法线无定义 ⇒ 保留占位 (0, 0, 1)
            continue;
        }
        face_normals[t] = face * (1.0f / area2);
    }
    if (degenerate > 0u && warned_degenerate_normal_ == false)
    {
        warn("read_gltf: 补法线时遇到 {} 个退化三角面（面积 ≈ 0 或索引越界）⇒ 其法线按 (0, 0, 1) 占位"
             "（本提示只出现一次）",
             degenerate);
        warned_degenerate_normal_ = true;
    }

    if (options_.missing_normal == GltfNormalSource::Flat)
    {
        // **面法线**：每个三角面一个法线 ⇒ 必须拆点（`float3 normal` 是逐顶点属性，没有"平面着色"开关）
        const std::size_t flat_count = triangle_count * 3u;
        auto flat_positions = Vec3Array::create(static_cast<std::uint32_t>(flat_count));
        auto flat_normals = Vec3Array::create(static_cast<std::uint32_t>(flat_count));
        const auto source_uvs = geometry.tex_coord_array.cast<Vec2Array>();
        const auto source_colors = geometry.color_array.cast<Vec3Array>();
        auto flat_uvs = source_uvs != nullptr ? Vec2Array::create(static_cast<std::uint32_t>(flat_count))
                                              : ref_ptr<Vec2Array>();
        auto flat_colors = source_colors != nullptr ? Vec3Array::create(static_cast<std::uint32_t>(flat_count))
                                                    : ref_ptr<Vec3Array>();
        for (std::size_t t = 0; t < triangle_count; ++t)
        {
            for (std::size_t k = 0; k < 3u; ++k)
            {
                const std::uint32_t src = sequence[t * 3u + k];
                const std::size_t dst = t * 3u + k;
                (*flat_positions)[dst] = src < vertex_count ? (*positions)[src] : vec3(0.0f, 0.0f, 0.0f);
                (*flat_normals)[dst] = face_normals[t];
                if (flat_uvs != nullptr && src < source_uvs->size())
                {
                    (*flat_uvs)[dst] = (*source_uvs)[src];
                }
                if (flat_colors != nullptr && src < source_colors->size())
                {
                    (*flat_colors)[dst] = (*source_colors)[src];
                }
            }
        }
        geometry.vertex_array = flat_positions;
        geometry.normal_array = flat_normals;
        geometry.tex_coord_array = flat_uvs;
        geometry.color_array = flat_colors;
        geometry.indices = nullptr; // 拆点后即连续三角形 ⇒ 非索引几何（两条绘制路径都支持 `Draw`）
        return true;
    }

    // **顶点法线**：把逐面法线累加到共享顶点上（面积加权）再归一 —— 顶点数不变
    std::vector<vec3> accumulated(vertex_count, vec3(0.0f, 0.0f, 0.0f));
    for (std::size_t t = 0; t < triangle_count; ++t)
    {
        const vec3 weighted = face_normals[t];
        for (std::size_t k = 0; k < 3u; ++k)
        {
            const std::uint32_t v = sequence[t * 3u + k];
            if (v < vertex_count)
            {
                accumulated[v] += weighted;
            }
        }
    }
    auto smooth_normals = Vec3Array::create(static_cast<std::uint32_t>(vertex_count), vec3(0.0f, 0.0f, 1.0f));
    std::size_t zero_sum = 0u;
    for (std::size_t i = 0; i < vertex_count; ++i)
    {
        const float len = length(accumulated[i]);
        if (len > 1e-12f)
        {
            (*smooth_normals)[i] = accumulated[i] * (1.0f / len);
        }
        else
        {
            ++zero_sum; // 孤立 / 全退化顶点：无面法线可累 ⇒ 保留占位 (0, 0, 1)
        }
    }
    if (zero_sum > 0u && warned_degenerate_normal_ == false)
    {
        warn("read_gltf: 补顶点法线时有 {} 个顶点的面法线累加为零（孤立 / 全退化）⇒ 按 (0, 0, 1) 占位"
             "（本提示只出现一次）",
             zero_sum);
        warned_degenerate_normal_ = true;
    }
    geometry.normal_array = smooth_normals;
    return true;
}

ref_ptr<Node> Reader::build_mesh(rapidjson::SizeType index)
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

    // 多 primitive（G7）：glTF 的 mesh 是**按材质切分**的一组 primitive（各自有属性集 / 索引 /
    // 材质）⇒ 每个 primitive 建一个 `Geometry`；> 1 时包一层 `Group`（`Geometry` 是叶子，挂不了
    // 兄弟）。单 primitive（写出器唯一形态）⇒ 直接返回 `Geometry` ⇒ 节点树与逐字节往返**不变**。
    const rapidjson::SizeType primitive_count = mesh["primitives"].Size();
    std::vector<ref_ptr<Geometry>> geometries;
    geometries.reserve(primitive_count);
    for (rapidjson::SizeType p = 0; p < primitive_count; ++p)
    {
        if (auto geometry = build_primitive(mesh, p, index); geometry != nullptr)
        {
            geometries.push_back(geometry);
        }
    }
    if (geometries.empty())
    {
        warn("read_gltf: mesh {} 的 {} 个 primitive 全都没读出来 ⇒ 该 mesh 已跳过", index,
             primitive_count);
        return nullptr;
    }

    // ⚠️ 对称约定：写出器把**几何**的 extras 挂在 `mesh` 上（不是 node）。单 primitive ⇒ 1:1 落
    // geometry；多 primitive ⇒ 挂到 Mesh（物体节点，Asset），不再丢弃。
    ref_ptr<Node> result;
    if (primitive_count == 1u)
    {
        apply_extras(*geometries[0], mesh);
        result = geometries[0];
    }
    else
    {
        // v8 拆分：多 primitive → Mesh（物体节点），而非 Group 拆散。
        auto mesh_node = Mesh::create();
        for (const ref_ptr<Geometry>& geometry : geometries)
        {
            mesh_node->add_primitive(geometry);
        }
        apply_extras(*mesh_node, mesh);
        result = mesh_node;
    }
    meshes_[index] = result;
    return result;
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
        // 规范：`yfov` + `znear` **必填**，`aspectRatio` + `zfar` **可选**（G4）。
        //   - 缺 `aspectRatio` ⇒ 规范说应由**视口**决定 ⇒ 用 1.0 占位 + 提示一次；这不是"猜"：
        //     引擎已有对应机制（`Camera::set_aspect_ratio`，窗口 / View 绑定后按帧缓冲尺寸重算
        //     投影）⇒ 占位值有确定的覆盖路径。实测真实资产 ToyCar 的 8 个相机**全缺**该键。
        //   - 缺 `zfar` ⇒ 规范要求用**无限远平面**，而 `maths::perspective()` 表达不了
        //     （`z_far = ∞` 会算出 NaN，写出器还会把 `inf` 写进 JSON = 非法文件）⇒ 保持
        //     fail-closed（忽略该相机），不硬造远平面。
        // 取值域（规范：`yfov` > 0、`znear` > 0、`zfar` > `znear`）越界 ⇒ 同忽略（否则会静默
        // 产出一个退化投影矩阵）。
        if (!p.HasMember("yfov") || !p["yfov"].IsNumber() || !p.HasMember("znear") || !p["znear"].IsNumber()
            || !p.HasMember("zfar") || !p["zfar"].IsNumber())
        {
            warn("read_gltf: 相机 {} 缺 `yfov`/`znear`/`zfar` 之一（前两者规范必填；`zfar` 可选但缺省"
                 "意味着无限远平面，本引擎的投影构造表达不了）⇒ 已忽略",
                 i);
            continue;
        }
        const float yfov = static_cast<float>(p["yfov"].GetDouble());
        const float znear = static_cast<float>(p["znear"].GetDouble());
        const float zfar = static_cast<float>(p["zfar"].GetDouble());
        if (!(yfov > 0.0f) || !(znear > 0.0f) || !(zfar > znear))
        {
            warn("read_gltf: 相机 {} 的 `yfov`/`znear`/`zfar` 越界（yfov={} znear={} zfar={}；规范要求"
                 " yfov > 0、znear > 0、zfar > znear）⇒ 已忽略",
                 i,
                 yfov,
                 znear,
                 zfar);
            continue;
        }
        float aspect = 1.0f; // 缺 `aspectRatio` 的占位值（待视口纠正）
        if (p.HasMember("aspectRatio") && p["aspectRatio"].IsNumber() && p["aspectRatio"].GetDouble() > 0.0)
        {
            aspect = static_cast<float>(p["aspectRatio"].GetDouble());
        }
        else if (warned_aspect_ == false)
        {
            warn("read_gltf: 相机 {} 缺（或非正）`aspectRatio` —— 规范里该键可选、应由视口决定 ⇒ 暂用 "
                 "1.0 占位；绑定窗口 / View 后 `Camera::set_aspect_ratio` 会按帧缓冲尺寸重算投影"
                 "（本提示只出现一次）",
                 i);
            warned_aspect_ = true;
        }
        auto camera = Camera::create();
        camera->set_perspective(yfov, aspect, znear, zfar);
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

    // 实例化（`EXT_mesh_gpu_instancing`，v6 `V6.5` 步 1）：逐实例 TRS 在**内层**、节点自身 TRS 在
    // **外层**（规范 Transformation Order）⇒ 读侧**展开**成 N 个 `MatrixTransform` 子节点，各挂
    // **同一份** mesh（路线 C：零渲染改动，今天就画得对；写出器再反向折叠，见 `io/gltf.cpp`）。
    // ⚠️ 该扩展挂在**有 `mesh` 的**节点上才有意义 ⇒ `mesh` 缺失时只提示、不展开。
    // 读不出来（结构非法 / accessor 越界）⇒ `count == 0` ⇒ 按**单个实例**处理（已 warn）。
    InstanceAttributes instances;
    if (value.HasMember("extensions") && value["extensions"].IsObject()
        && value["extensions"].HasMember(kInstancingExtension))
    {
        if (!value.HasMember("mesh"))
        {
            warn("read_gltf: 节点 {} 带 `{}` 却没有 `mesh` ⇒ 该扩展无意义，已忽略", index, kInstancingExtension);
        }
        else
        {
            read_instance_attributes(value["extensions"][kInstancingExtension], index, instances);
        }
    }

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
            // 节点局部变换（`matrix` 或 TRS）= **相机→世界**（写出器口径，对齐 glTF：相机看本地 −Z）
            // ⇒ 引擎的视图矩阵是**世界空间**（world→view）⇒ 先把祖先乘回去得世界矩阵，再由
            // eye/center/up 三要素表达。
            mat4 local;
            local_matrix(value, index, local);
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
    else if (value.HasMember("matrix") || value.HasMember("translation") || value.HasMember("rotation")
             || value.HasMember("scale"))
    {
        // 变换形态：`matrix` 或 TRS（二选一，见 local_matrix）。两者都缺 ⇒ 不建变换节点。
        auto transform = MatrixTransform::create();
        local_matrix(value, index, transform->matrix);
        node = transform;
        group = transform;

        // v7 `V7.5`：登记「glTF 节点索引 → 变换节点 + 静止姿态」，供动画运行时使用。
        // `from_trs`：只有 TRS 形态的节点才能被动画改（`matrix` 形态没有 T/R/S 可改）。
        if (anim_nodes_.size() != nodes_.size())
        {
            anim_nodes_.assign(nodes_.size(), nullptr);
            anim_rest_.assign(nodes_.size(), NodeRestPose{});
        }
        anim_nodes_[index] = transform.get();
        {
            NodeRestPose& pose = anim_rest_[index];
            if (value.HasMember("matrix"))
            {
                // glTF 允许 `matrix` 形态，但动画通道按 **T/R/S** 驱动 ⇒ 必须把矩阵**分解**成静止姿态；
                // 否则这类节点的动画会被永远跳过（实测：读 → 写 → 再读 之后通道全失效，
                // 因为我们的写出器把 `MatrixTransform` 写成 `matrix`）。
                vec3 decomposed_t{};
                quat decomposed_r{};
                vec3 decomposed_s{};
                if (decompose(transform->matrix, decomposed_t, decomposed_r, decomposed_s))
                {
                    pose.translation = decomposed_t;
                    pose.rotation = vec4{decomposed_r[0], decomposed_r[1], decomposed_r[2], decomposed_r[3]};
                    pose.scale = decomposed_s;
                    pose.from_trs = true;
                }
            }
            else
            {
                pose.from_trs = true;
                if (value.HasMember("translation") && value["translation"].IsArray()
                    && value["translation"].Size() == 3u)
                {
                    const auto& a = value["translation"];
                    pose.translation = vec3{a[0].GetFloat(), a[1].GetFloat(), a[2].GetFloat()};
                }
                if (value.HasMember("rotation") && value["rotation"].IsArray()
                    && value["rotation"].Size() == 4u)
                {
                    const auto& a = value["rotation"];
                    pose.rotation =
                        vec4{a[0].GetFloat(), a[1].GetFloat(), a[2].GetFloat(), a[3].GetFloat()};
                }
                if (value.HasMember("scale") && value["scale"].IsArray() && value["scale"].Size() == 3u)
                {
                    const auto& a = value["scale"];
                    pose.scale = vec3{a[0].GetFloat(), a[1].GetFloat(), a[2].GetFloat()};
                }
            }
        }

        if (value.HasMember("mesh"))
        {
            // 规范允许 node 同时有变换与 mesh（写出器自己不出这种形态）⇒ 几何挂到该变换之下
            if (auto geometry = build_mesh(value["mesh"].GetUint()); geometry != nullptr)
            {
                transform->add_child(make_instance_node(geometry, instances));
            }
        }
    }
    else if (value.HasMember("mesh"))
    {
        auto geometry = build_mesh(value["mesh"].GetUint());
        // v8 拆分：读 boundingVolume.shape → 挂 Geometry::shape（glTF 2.1 包围体参数）。
        // 仅单 primitive（Geometry）有落点；多 primitive（Mesh）的 node 级包围体暂无落点（Mesh 无 shape 字段）。
        if (geometry != nullptr && value.HasMember("boundingVolume") && value["boundingVolume"].IsObject()
            && value["boundingVolume"].HasMember("shape") && value["boundingVolume"]["shape"].IsUint())
        {
            if (auto* g = geometry->cast<Geometry>(); g != nullptr)
            {
                g->shape = build_shape(value["boundingVolume"]["shape"].GetUint());
            }
        }
        if (geometry != nullptr && instances.count > 0u)
        {
            // 纯几何叶子 + 实例化：节点本身 = 产出的实例节点（`InstancingNode` 或 `Group` 包 N 个 MT）。
            // ⚠️ 若该节点**还有 children**，则包一层 `Group` 让实例与 children **平级**（children 不被
            // 实例化）；无 children 时**不**多套一层（否则写出会多出一个冗余 node）。
            auto instance_node = make_instance_node(geometry, instances);
            if (value.HasMember("children") && value["children"].IsArray() && !value["children"].Empty())
            {
                auto plain = Group::create();
                plain->add_child(instance_node);
                node = plain;
                group = plain;
            }
            else
            {
                node = instance_node;
                group = instance_node.cast<Group>(); // 供下方 children 循环（此处无 children）
            }
        }
        else if ((index < anim_target_nodes_.size() && anim_target_nodes_[index] != 0) || value.HasMember("skin"))
        {
            // v7 `V7.5`：该节点被动画驱动，但自身没有 TRS ⇒ 补一个**单位** `MatrixTransform`
            // 作为可写落点（否则通道无处可写，画面永远静止）。
            auto wrapper = MatrixTransform::create();
            wrapper->add_child(geometry);
            if (anim_nodes_.size() != nodes_.size())
            {
                anim_nodes_.assign(nodes_.size(), nullptr);
                anim_rest_.assign(nodes_.size(), NodeRestPose{});
            }
            anim_nodes_[index] = wrapper.get();
            anim_rest_[index] = NodeRestPose{};
            anim_rest_[index].from_trs = true;
            node = wrapper;
            group = wrapper;
        }
        else
        {
            node = geometry;
        }
    }
    else if (index < anim_target_nodes_.size() && anim_target_nodes_[index] != 0)
    {
        // v7 `V7.5`：节点既无 TRS 也无 mesh，但**被动画驱动**（典型：往返写出后
        // `matrix` 被省略的单位变换节点）⇒ 用单位 `MatrixTransform` 兜底，保证通道有落点。
        auto wrapper = MatrixTransform::create();
        if (anim_nodes_.size() != nodes_.size())
        {
            anim_nodes_.assign(nodes_.size(), nullptr);
            anim_rest_.assign(nodes_.size(), NodeRestPose{});
        }
        anim_nodes_[index] = wrapper.get();
        anim_rest_[index] = NodeRestPose{};
        anim_rest_[index].from_trs = true;
        node = wrapper;
        group = wrapper;
    }
    else
    {
        auto plain = Group::create();
        node = plain;
        group = plain;
    }

    // v7 `V7.5`：`skin` 是**节点级**（同 mesh 可被不同 node 用不同 skin）⇒ 挂在节点（`Group`）上，
    // 收集期随子树继承，再随绘制项送进渲染路径。
    if (value.HasMember("skin") && value["skin"].IsUint() && node != nullptr)
    {
        // 此时关节节点可能**还没建**（glTF 不保证 node 顺序）⇒ 这里只记下标，
        // 等 `build_animation_set()`（在 `build()` 之后）把 `SkeletonData` 挂上去。
        if (index < node_skin_.size())
        {
            node_skin_[index] = static_cast<std::int32_t>(value["skin"].GetUint());
        }
        else
        {
            warn("read_gltf: node {} 声明了 `skin` 但节点不是 Group ⇒ 蒙皮信息丢失", index);
        }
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
            // 祖先世界变换累积：相机视图矩阵要用它把**局部**变换还原成**世界**矩阵
            //（变换缺省即恒等 ⇒ 值不变）。
            const mat4 saved_ancestor = ancestor_world_;
            mat4 local;
            local_matrix(value, index, local);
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

    // v7 `V7.5`：先记下"哪些节点被动画指向" ⇒ `build_node` 据此决定是否补单位变换节点。
    anim_target_nodes_.assign(node_count, 0);
    node_skin_.assign(node_count, -1);
    if (doc_.HasMember("animations") && doc_["animations"].IsArray())
    {
        for (const auto& animation : doc_["animations"].GetArray())
        {
            if (!animation.IsObject() || !animation.HasMember("channels")
                || !animation["channels"].IsArray())
            {
                continue;
            }
            for (const auto& channel : animation["channels"].GetArray())
            {
                if (!channel.IsObject() || !channel.HasMember("target"))
                {
                    continue;
                }
                const rapidjson::Value& target = channel["target"];
                if (target.IsObject() && target.HasMember("node") && target["node"].IsUint()
                    && target["node"].GetUint() < anim_target_nodes_.size())
                {
                    anim_target_nodes_[target["node"].GetUint()] = 1;
                }
            }
        }
    }

    // 蒙皮的**关节**同样必须有变换节点（否则取不到关节矩阵）⇒ 一并纳入。
    if (doc_.HasMember("skins") && doc_["skins"].IsArray())
    {
        for (const auto& skin : doc_["skins"].GetArray())
        {
            if (!skin.IsObject() || !skin.HasMember("joints") || !skin["joints"].IsArray())
            {
                continue;
            }
            for (const auto& joint : skin["joints"].GetArray())
            {
                if (joint.IsUint() && joint.GetUint() < anim_target_nodes_.size())
                {
                    anim_target_nodes_[joint.GetUint()] = 1;
                }
            }
        }
    }
    if (doc_.HasMember("meshes") && doc_["meshes"].IsArray())
    {
        meshes_.assign(doc_["meshes"].Size(), nullptr);
    }
    if (doc_.HasMember("materials") && doc_["materials"].IsArray())
    {
        materials_.assign(doc_["materials"].Size(), nullptr);
    }
    if (doc_.HasMember("shapes") && doc_["shapes"].IsArray())
    {
        shapes_.assign(doc_["shapes"].Size(), nullptr);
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

ref_ptr<Object> read_gltf(const Path& filename, const GltfReadOptions& options,
                          AnimationSet* out_animations)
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

    // 二进制载荷（G7：**多 buffer** 逐个解析，索引与 `buffers[]` 一一对应）：
    //   `uri` 有 ⇒ **Data URI**（内联）或外部文件（相对**产物目录**）；
    //   `uri` 无 ⇒ GLB 的 BIN chunk —— 按规范只有 0 号 buffer 可以这样（GLB MUST 恰好一个 buffer）。
    std::vector<std::vector<std::uint8_t>> buffers;
    if (doc.HasMember("buffers") && doc["buffers"].IsArray() && doc["buffers"].Size() > 0u)
    {
        const rapidjson::Value& list = doc["buffers"];
        buffers.assign(list.Size(), {});
        for (rapidjson::SizeType i = 0; i < list.Size(); ++i)
        {
            const rapidjson::Value& buffer = list[i];
            std::vector<std::uint8_t>& payload = buffers[i];
            if (buffer.HasMember("uri"))
            {
                if (!buffer["uri"].IsString())
                {
                    warn("read_gltf: `buffers[{}].uri` 不是字符串", i);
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
                        warn("read_gltf: `buffers[{}].uri` 是 Data URI 但缺 `{}` 标记 ⇒ 拒绝读取",
                             i,
                             kBase64Marker);
                        return nullptr;
                    }
                    const std::size_t offset = marker + std::strlen(kBase64Marker);
                    if (!detail::base64_decode(uri.data() + offset, uri.size() - offset, payload))
                    {
                        warn("read_gltf: `buffers[{}].uri` 的 base64 载荷不合法"
                             "（长度 / 字符表 / 填充位）⇒ 拒绝读取",
                             i);
                        return nullptr;
                    }
                }
                else
                {
                    const Path bin_path = file_path(filename) / Path(uri);
                    if (!read_file_bytes(bin_path, payload))
                    {
                        return nullptr;
                    }
                }
            }
            else if (i == 0u && !bin_chunk.empty())
            {
                payload = std::move(bin_chunk);
            }
            else
            {
                warn("read_gltf: `buffers[{}]` 无 `uri`（只有 GLB 的 0 号 buffer 可用 BIN chunk）"
                     "⇒ 拒绝读取",
                     i);
                return nullptr;
            }
            if (buffer.HasMember("byteLength") && buffer["byteLength"].GetUint64() > payload.size())
            {
                warn("read_gltf: `buffers[{}].byteLength`（{}）超出实际载荷（{}）",
                     i,
                     buffer["byteLength"].GetUint64(),
                     payload.size());
                return nullptr;
            }
        }
    }

    Reader reader(std::move(doc), std::move(buffers), file_path(filename), options);
    // ⚠️ 顺序：**必须先 build()** 再取动画 —— 节点表（`anim_nodes_` / `anim_rest_`）是在
    // `build_node` 过程中填充的；先取会拿到空表（实测踩过）。
    ref_ptr<Object> root = reader.build();

    // ⚠️ **无条件**执行：`build_animation_set()` 除了返回动画数据，还有一个**副作用** ——
    // 把 `SkeletonData` 引用挂到声明了 `skin` 的节点上（骨架属于模型，见 `Group::set_skeleton`）。
    // 若只在调用方要动画时才跑，不传侧通道的读取路径会**丢掉骨架**（实测踩过）。
    AnimationSet set = reader.build_animation_set();

    // v7 `V7.5`：动画**随模型走**（对齐 `vsg::AnimationGroup`）——
    // 挂成一个节点，而不是只留在侧通道里。这样克隆/多模型/多视图都不需要 App 记账。
    // 侧通道仍然填充（标为兼容保留），但**读侧不再依赖它**。
    if (!set.animations.empty())
    {
        if (auto group_root = root.cast<Group>())
        {
            auto animation_group = AnimationGroup::create();
            // 组名 = 模型文件名（不含扩展名）：多模型场景里便于定位，零配置。
            {
                // `asg::Path` 没有 `filename()` ⇒ 直接从字符串取"不含目录、不含扩展名"的名字。
                std::string stem = filename.string();
                const std::size_t slash = stem.find_last_of("/\\");
                if (slash != std::string::npos)
                {
                    stem.erase(0, slash + 1u);
                }
                const std::size_t dot = stem.find_last_of('.');
                if (dot != std::string::npos)
                {
                    stem.erase(dot);
                }
                animation_group->name = std::move(stem);
            }
            animation_group->animations = set.animations;
            animation_group->nodes = set.nodes;
            animation_group->rest_poses = set.rest_poses;
            group_root->add_child(std::move(animation_group));
        }
        else
        {
            warn("read_gltf: 场景根不是 `Group` ⇒ 动画无法挂进场景图（只能通过侧通道取）");
        }
    }

    if (out_animations != nullptr)
    {
        *out_animations = std::move(set);
    }

    // v7 `V7.5`：morph 未实现 ⇒ **汇总告警一次**（不静默，也不逐个 primitive 刷屏）。
    // morph 是核心特性（非扩展）⇒ 既不进 `extensionsRequired`、也不会触发 `extensionsUsed` 的提示，
    // 没有这条告警就完全是"零信号"（见 `planning/morph.md` §8.2）。
    const std::size_t morph_targets = reader.morph_targets_seen();
    const std::size_t morph_weights = reader.morph_weights_channels();
    if (morph_targets > 0u || morph_weights > 0u)
    {
        warn("read_gltf: 该文件含 morph targets {} 个（已按**静态权重**展开）/ `weights` 通道 {} 条"
             "——见 docs/planning/morph.md",
             morph_targets, morph_weights);
    }

    return root;
}

// ===== v7 `V7.5` 步②：动画解析（节点 TRS）=====

bool Reader::read_float_accessor(rapidjson::SizeType index, std::size_t components, std::vector<float>& out)
{
    if (!doc_.HasMember("accessors") || index >= doc_["accessors"].Size())
    {
        warn("read_gltf: 动画 accessor {} 越界", index);
        return false;
    }
    const rapidjson::Value& accessor = doc_["accessors"][index];
    if (!accessor.IsObject() || !accessor.HasMember("componentType") || !accessor.HasMember("type") ||
        !accessor.HasMember("count"))
    {
        warn("read_gltf: 动画 accessor {} 缺 `componentType` / `type` / `count`", index);
        return false;
    }
    // 动画数据必须是 FLOAT（规范允许量化，但我们只支持最常见的 FLOAT，其余 warn + 跳过该通道）。
    if (accessor["componentType"].GetInt() != 5126)
    {
        warn("read_gltf: 动画 accessor {} 不是 FLOAT（componentType={}）⇒ 跳过", index,
             accessor["componentType"].GetInt());
        return false;
    }
    const std::string type = accessor["type"].GetString();
    const std::size_t comps = type == "SCALAR"   ? 1u
                              : type == "VEC2"   ? 2u
                              : type == "VEC3"   ? 3u
                              : type == "VEC4"   ? 4u
                              : type == "MAT4"   ? 16u
                                                 : 0u;
    if (comps != components)
    {
        warn("read_gltf: 动画 accessor {} 的分量数 {} 与期望 {} 不符 ⇒ 跳过", index, comps, components);
        return false;
    }
    const std::size_t count = accessor["count"].GetUint();
    out.assign(count * comps, 0.0f);
    if (count == 0u)
    {
        return true;
    }
    if (!accessor.HasMember("bufferView"))
    {
        // 无 `bufferView` 只合法于 `sparse`（我们未实现）⇒ 保持全零并 warn。
        warn("read_gltf: 动画 accessor {} 无 `bufferView`（sparse 未实现）⇒ 视为全零", index);
        return true;
    }

    const std::uint8_t* payload = nullptr;
    std::size_t payload_size = 0;
    if (!view_payload(accessor["bufferView"].GetUint(), "animation", payload, payload_size))
    {
        return false;
    }

    const std::size_t element = comps * sizeof(float);
    // `byteStride` 在 glTF 里挂在 **bufferView** 上（紧凑则缺省）。
    std::size_t stride = element;
    const rapidjson::Value& views = doc_["bufferViews"];
    const rapidjson::SizeType view_index = accessor["bufferView"].GetUint();
    if (view_index < views.Size() && views[view_index].IsObject() && views[view_index].HasMember("byteStride"))
    {
        stride = views[view_index]["byteStride"].GetUint();
    }
    const std::size_t offset = accessor.HasMember("byteOffset") ? accessor["byteOffset"].GetUint() : 0u;
    const std::size_t need = (count - 1u) * stride + element;
    if (offset + need > payload_size)
    {
        warn("read_gltf: 动画 accessor {} 越界（需要 {} 字节，视图只有 {}）", index, offset + need,
             payload_size);
        return false;
    }

    const std::uint8_t* src = payload + offset;
    for (std::size_t i = 0; i < count; ++i)
    {
        std::memcpy(out.data() + i * comps, src + i * stride, element);
    }
    return true;
}

AnimationSet Reader::build_animation_set()
{
    AnimationSet out;
    out.nodes = anim_nodes_;       // 节点索引 → 变换节点（供运行时把通道落到场景图上）
    out.rest_poses = anim_rest_;   // 静止姿态（动画基准值）

    // v7 `V7.5`：把骨架引用挂到**声明了 `skin` 的节点**上（对齐 `vsg::JointSampler` 的归属）。
    // 放在这里是因为关节节点可能比声明节点后建（glTF 不保证 node 顺序）⇒ 必须等 `build()` 结束。
    const auto attach_skeletons = [&out, this]() {
        for (std::size_t node = 0; node < node_skin_.size(); ++node)
        {
            const std::int32_t skin = node_skin_[node];
            // ⚠️ 用 `nodes_`（**建出来的任何节点**）而不是 `anim_nodes_`（只含变换节点）：
            // 带子节点的蒙皮节点会被建成普通 `Group`（不是 `MatrixTransform`）⇒
            // 用 `anim_nodes_` 会**静默漏挂**骨架（往返 R1 实测踩到：写出带了 `skin`，读回却无骨架）。
            if (skin < 0 || node >= nodes_.size() || nodes_[node] == nullptr
                || static_cast<std::size_t>(skin) >= out.skeletons.size())
            {
                continue;
            }
            auto target = nodes_[node].cast<Group>();
            if (target == nullptr)
            {
                warn("read_gltf: node {} 声明了 `skin` 但建出来的节点不是 Group ⇒ 蒙皮信息丢失", node);
                continue;
            }
            auto data = SkeletonData::create();
            data->skeleton = out.skeletons[static_cast<std::size_t>(skin)];
            target->set_skeleton(std::move(data));
        }
    };

    // v7 `V7.5` 蒙皮阶段：解析 `skins[]`（关节链 + 逆绑定矩阵）。
    // 放在"有无 animations 的早退"**之前** ⇒ 没有动画但有蒙皮的资产也能拿到骨架。
    if (doc_.HasMember("skins") && doc_["skins"].IsArray())
    {
        for (const auto& skin : doc_["skins"].GetArray())
        {
            if (!skin.IsObject() || !skin.HasMember("joints") || !skin["joints"].IsArray())
            {
                continue;
            }
            Skeleton skeleton;
            for (const auto& joint : skin["joints"].GetArray())
            {
                if (!joint.IsUint())
                {
                    continue;
                }
                const rapidjson::SizeType index = joint.GetUint();
                skeleton.joints.push_back(index < anim_nodes_.size() ? anim_nodes_[index] : nullptr);
            }
            if (skin.HasMember("inverseBindMatrices") && skin["inverseBindMatrices"].IsUint())
            {
                std::vector<float> flat;
                if (read_float_accessor(skin["inverseBindMatrices"].GetUint(), 16u, flat))
                {
                    skeleton.inverse_bind = std::move(flat);
                }
                else
                {
                    warn("read_gltf: skin 的 `inverseBindMatrices` 读不出来 ⇒ 该骨架不参与蒙皮");
                }
            }
            // ⚠️ **无条件** push：`node_skin_` 存的是 glTF `skins[]` 的**原始下标**，
            // 若跳过非法 skin 会让后续下标整体前移（评审指出的错位隐患）。
            out.skeletons.push_back(std::move(skeleton));
        }
    }

    // 骨架解析完 ⇒ 把引用挂到声明了 `skin` 的节点上（早退前也要执行，无动画的资产同样需要）。
    attach_skeletons();

    if (!doc_.HasMember("animations") || !doc_["animations"].IsArray())
    {
        return out;
    }

    for (const auto& node : doc_["animations"].GetArray())
    {
        if (!node.IsObject() || !node.HasMember("channels") || !node.HasMember("samplers"))
        {
            continue;
        }
        const rapidjson::Value& channels = node["channels"];
        const rapidjson::Value& samplers = node["samplers"];
        if (!channels.IsArray() || !samplers.IsArray())
        {
            continue;
        }

        Animation animation;
        if (node.HasMember("name") && node["name"].IsString())
        {
            animation.name = node["name"].GetString();
        }

        for (const auto& channel : channels.GetArray())
        {
            if (!channel.IsObject() || !channel.HasMember("sampler") || !channel.HasMember("target"))
            {
                continue;
            }
            const rapidjson::Value& target = channel["target"];
            if (!target.IsObject() || !target.HasMember("node") || !target.HasMember("path"))
            {
                continue; // `node` 缺省 = 作用于所有骨骼（蒙皮阶段再支持）⇒ 本刀跳过
            }

            AnimationChannel out_channel;
            out_channel.node = target["node"].GetUint();
            const std::string path = target["path"].GetString();
            if (path == "translation")
            {
                out_channel.path = AnimationPath::Translation;
            }
            else if (path == "rotation")
            {
                out_channel.path = AnimationPath::Rotation;
            }
            else if (path == "scale")
            {
                out_channel.path = AnimationPath::Scale;
            }
            else if (path == "weights")
            {
                // v7 `V7.5` P3：morph 权重动画。output 是 **SCALAR、count = 关键帧数 × target 数**（平铺）。
                // target 数由**该节点引用的 mesh** 决定（同一 node 的多个 primitive 取最大值）。
                out_channel.path = AnimationPath::Weights;
                const rapidjson::SizeType node_index = channel["target"]["node"].GetUint();
                // ⚠️ 通道可能指向**没有 mesh 的父节点**（典型：我们的写出器给"只有 mesh 的叶子"
                // 套了一层 `MatrixTransform`，通道仍指原节点）⇒ 必须**向下找**第一个带 targets 的 mesh。
                // 只在自身找会导致：写出的文件读回来 **weights 通道全丢**（往返 R2 实测踩到）。
                std::size_t targets = 0;
                std::vector<rapidjson::SizeType> pending{node_index};
                while (!pending.empty() && targets == 0u)
                {
                    const rapidjson::SizeType current = pending.back();
                    pending.pop_back();
                    if (!doc_.HasMember("nodes") || current >= doc_["nodes"].Size())
                    {
                        continue;
                    }
                    const auto& node_value = doc_["nodes"][current];
                    if (!node_value.IsObject())
                    {
                        continue;
                    }
                    if (node_value.HasMember("mesh") && node_value["mesh"].IsUint()
                        && doc_.HasMember("meshes") && node_value["mesh"].GetUint() < doc_["meshes"].Size())
                    {
                        const auto& mesh_value = doc_["meshes"][node_value["mesh"].GetUint()];
                        if (mesh_value.IsObject() && mesh_value.HasMember("primitives")
                            && mesh_value["primitives"].IsArray())
                        {
                            for (const auto& prim : mesh_value["primitives"].GetArray())
                            {
                                if (prim.IsObject() && prim.HasMember("targets") && prim["targets"].IsArray())
                                {
                                    targets = std::max<std::size_t>(targets, prim["targets"].Size());
                                }
                            }
                        }
                    }
                    if (node_value.HasMember("children") && node_value["children"].IsArray())
                    {
                        for (const auto& child : node_value["children"].GetArray())
                        {
                            if (child.IsUint())
                            {
                                pending.push_back(child.GetUint());
                            }
                        }
                    }
                }
                if (targets == 0u)
                {
                    continue; // 找不到 target 数 ⇒ 该通道没有意义
                }
                out_channel.weights_count = targets;
                ++morph_weights_channels_;
            }
            else
            {
                continue; // 未知 path
            }

            const rapidjson::SizeType sampler_index = channel["sampler"].GetUint();
            if (sampler_index >= samplers.Size() || !samplers[sampler_index].IsObject())
            {
                continue;
            }
            const rapidjson::Value& sampler = samplers[sampler_index];
            if (!sampler.HasMember("input") || !sampler.HasMember("output"))
            {
                continue;
            }

            if (sampler.HasMember("interpolation") && sampler["interpolation"].IsString())
            {
                const std::string interp = sampler["interpolation"].GetString();
                out_channel.interpolation = interp == "STEP"           ? AnimationInterpolation::Step
                                            : interp == "CUBICSPLINE" ? AnimationInterpolation::CubicSpline
                                                                      : AnimationInterpolation::Linear;
            }

            // 输入 = 时间轴（SCALAR float）；输出 = 值（T/S 是 VEC3，R 是 VEC4）。
            // `weights` 的 output 是 **SCALAR**（每关键帧平铺 N 个权重）；T/R/S 才是 vec3/vec4。
            const std::size_t comps = (out_channel.path == AnimationPath::Weights)
                                          ? 1u
                                          : (out_channel.path == AnimationPath::Rotation) ? 4u : 3u;
            if (!read_float_accessor(sampler["input"].GetUint(), 1u, out_channel.times))
            {
                continue;
            }
            if (!read_float_accessor(sampler["output"].GetUint(), comps, out_channel.values))
            {
                continue;
            }
            animation.channels.push_back(std::move(out_channel));
        }

        if (!animation.channels.empty())
        {
            out.animations.push_back(std::move(animation));
        }
    }

    if (!out.animations.empty())
    {
        info("read_gltf: 读了 {} 条动画", out.animations.size());
    }
    return out;
}

} // namespace asg
