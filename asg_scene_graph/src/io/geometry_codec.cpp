// 几何压缩解码实现（见 geometry_codec.h 的分工与反量化判据说明）。

#include "geometry_codec.h"

#include <asg/core/array.h>
#include <asg/io/logger.h>
#include <asg/maths/vec2.h>
#include <asg/maths/vec3.h>

// 第三方头**只在本文**出现（与 io/image_codec.cpp 隔离 stb 同一手法）。
#include <draco/attributes/point_attribute.h>
#include <draco/compression/decode.h>
#include <draco/core/decoder_buffer.h>
#include <draco/mesh/mesh.h>
#include <meshoptimizer.h>

#include <algorithm>

namespace asg::detail
{
namespace
{
// glTF accessor 的 `componentType` 取值（与 gltf_read.cpp 同一套数值；那边是文件内常量）
constexpr int k_component_byte = 5120;
constexpr int k_component_unsigned_byte = 5121;
constexpr int k_component_short = 5122;
constexpr int k_component_unsigned_short = 5123;
constexpr int k_component_unsigned_int = 5125;

// meshopt 的 `mode` / `filter`（字符串 → 数值由调用方解析；取自 EXT_meshopt_compression 规范）
constexpr int k_meshopt_mode_attributes = 0;
constexpr int k_meshopt_mode_triangles = 1;
constexpr int k_meshopt_mode_indices = 2;

constexpr int k_meshopt_filter_none = 0;
constexpr int k_meshopt_filter_octahedral = 1;
constexpr int k_meshopt_filter_quaternion = 2;
constexpr int k_meshopt_filter_exponential = 3;

// 归一化整数的反量化 —— 与 gltf_read.cpp 的 `read_element_float` **同一公式**（先按 double 算
// 再收成 float）。Draco 侧给的是"原始整数值的浮点表示"，故这里只补归一化这一步。
float denormalize(float raw, int component)
{
    const double value = static_cast<double>(raw);
    switch (component)
    {
    case k_component_byte: return static_cast<float>(std::max(value / 127.0, -1.0));
    case k_component_unsigned_byte: return static_cast<float>(value / 255.0);
    case k_component_short: return static_cast<float>(std::max(value / 32767.0, -1.0));
    case k_component_unsigned_short: return static_cast<float>(value / 65535.0);
    default: return raw;
    }
}

// 分量数：以 glTF accessor 的 `type` 为准（不信任 Draco 侧的 `num_components`）
std::size_t component_count_of(const std::string& type)
{
    if (type == "VEC2")
    {
        return 2u;
    }
    if (type == "VEC4")
    {
        return 4u;
    }
    return 3u;
}

// 逐点铺开的属性值 ⇒ `Geometry` 的对应成员。本引擎未落字段的属性（`TANGENT` / `TEXCOORD_1`…）
// 直接忽略但**不失败**（与 `build_primitive` 只认这四个属性口径一致）。
void assign_attribute(const std::string& semantic, const std::vector<float>& values, std::size_t components,
                      Geometry& geometry)
{
    const auto container = static_cast<std::uint32_t>(values.size() / components);
    if (semantic == "POSITION" || semantic == "NORMAL" || semantic == "COLOR_0")
    {
        // `COLOR_0` 的 `VEC4` 也取前三分量（alpha 本引擎无处存放，与 `build_accessor` 同策略）
        auto array = Vec3Array::create(container, vec3(0.0f, 0.0f, 0.0f));
        for (std::uint32_t i = 0; i < container; ++i)
        {
            const float* value = values.data() + static_cast<std::size_t>(i) * components;
            (*array)[i] = vec3(value[0], value[1], components > 2u ? value[2] : 0.0f);
        }
        if (semantic == "POSITION")
        {
            geometry.vertex_array = array;
        }
        else if (semantic == "NORMAL")
        {
            geometry.normal_array = array;
        }
        else
        {
            geometry.color_array = array;
        }
        return;
    }
    if (semantic == "TEXCOORD_0")
    {
        auto array = Vec2Array::create(container, vec2(0.0f, 0.0f));
        for (std::uint32_t i = 0; i < container; ++i)
        {
            const float* value = values.data() + static_cast<std::size_t>(i) * components;
            (*array)[i] = vec2(value[0], components > 1u ? value[1] : 0.0f);
        }
        geometry.tex_coord_array = array;
    }
}

// 面表 ⇒ 索引数组（点序号即顶点序号）。`unsigned_int` = accessor 声明 5125 ⇒ `UIntArray`。
void assign_indices(const draco::Mesh& mesh, bool unsigned_int, Geometry& geometry)
{
    const std::size_t face_count = mesh.num_faces();
    const auto index_count = static_cast<std::uint32_t>(face_count * 3u);
    if (unsigned_int)
    {
        auto indices = UIntArray::create(index_count, 0u);
        for (std::size_t f = 0; f < face_count; ++f)
        {
            const draco::Mesh::Face& face = mesh.face(draco::FaceIndex(static_cast<std::uint32_t>(f)));
            for (std::size_t c = 0; c < 3u; ++c)
            {
                (*indices)[static_cast<std::uint32_t>(f * 3u + c)] = face[c].value();
            }
        }
        geometry.indices = indices;
        return;
    }
    auto indices = UShortArray::create(index_count, static_cast<std::uint16_t>(0u));
    for (std::size_t f = 0; f < face_count; ++f)
    {
        const draco::Mesh::Face& face = mesh.face(draco::FaceIndex(static_cast<std::uint32_t>(f)));
        for (std::size_t c = 0; c < 3u; ++c)
        {
            (*indices)[static_cast<std::uint32_t>(f * 3u + c)] = static_cast<std::uint16_t>(face[c].value());
        }
    }
    geometry.indices = indices;
}
} // namespace

bool decode_draco_primitive(const void* data, std::size_t size, const std::vector<DracoAttribute>& attributes,
                           int index_component_type, Geometry& geometry)
{
    if (data == nullptr || size == 0u)
    {
        warn("read_gltf: KHR_draco_mesh_compression 的 bufferView 为空 ⇒ 已跳过");
        return false;
    }

    draco::DecoderBuffer buffer;
    buffer.Init(static_cast<const char*>(data), size);

    const draco::StatusOr<draco::EncodedGeometryType> geometry_type = draco::Decoder::GetEncodedGeometryType(&buffer);
    if (!geometry_type.ok() || geometry_type.value() != draco::TRIANGULAR_MESH)
    {
        warn("read_gltf: Draco 载荷不是三角网格（或流头损坏）⇒ 已跳过");
        return false;
    }

    draco::Decoder decoder;
    const draco::StatusOr<std::unique_ptr<draco::Mesh>> decoded = decoder.DecodeMeshFromBuffer(&buffer);
    if (!decoded.ok() || decoded.value() == nullptr)
    {
        warn("read_gltf: Draco 解码失败（{}）⇒ 已跳过", decoded.status().error_msg_string());
        return false;
    }

    const draco::Mesh& mesh = *decoded.value();
    const std::size_t point_count = mesh.num_points();
    if (point_count == 0u)
    {
        warn("read_gltf: Draco 解码出 0 个点 ⇒ 已跳过");
        return false;
    }

    for (const DracoAttribute& entry : attributes)
    {
        const draco::PointAttribute* attribute = mesh.GetAttributeByUniqueId(entry.unique_id);
        if (attribute == nullptr)
        {
            warn("read_gltf: Draco 流里找不到属性 '{}'（unique id {}）⇒ 已跳过", entry.semantic, entry.unique_id);
            return false;
        }
        const std::size_t components = component_count_of(entry.type);
        // 只在"accessor 声明归一化"**且**"Draco 侧存的确实是整数"时才反量化：若编码器用的是
        // Draco 自身的量化变换，解码时已还原成 FLOAT32，此时再除一次就错了。
        const bool need_denormalize = entry.normalized && attribute->data_type() != draco::DT_FLOAT32;

        std::vector<float> values(point_count * components, 0.0f);
        for (std::size_t i = 0; i < point_count; ++i)
        {
            float raw[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            const draco::AttributeValueIndex value_index =
                attribute->mapped_index(draco::PointIndex(static_cast<std::uint32_t>(i)));
            if (!attribute->ConvertValue<float>(value_index, raw))
            {
                warn("read_gltf: Draco 属性 '{}' 取值失败 ⇒ 已跳过", entry.semantic);
                return false;
            }
            for (std::size_t c = 0; c < components; ++c)
            {
                values[i * components + c] = need_denormalize ? denormalize(raw[c], entry.component_type) : raw[c];
            }
        }
        assign_attribute(entry.semantic, values, components, geometry);
    }

    if (geometry.vertex_array == nullptr)
    {
        warn("read_gltf: Draco 流里没有 POSITION ⇒ 已跳过");
        return false;
    }
    if (mesh.num_faces() == 0u)
    {
        warn("read_gltf: Draco 网格无三角面 ⇒ 已跳过");
        return false;
    }
    assign_indices(mesh, index_component_type == k_component_unsigned_int, geometry);
    return true;
}

bool decode_meshopt_view(const MeshoptView& view, std::vector<std::uint8_t>& out, std::uint32_t view_index)
{
    if (view.data == nullptr || view.size == 0u || view.count == 0u || view.stride == 0u)
    {
        warn("read_gltf: bufferViews[{}] 的 EXT_meshopt_compression 参数非法（count={} byteStride={}）⇒ 已拒绝",
             view_index,
             view.count,
             view.stride);
        return false;
    }
    // 解压后长度对三种 mode 都是 count × stride（TRIANGLES / INDICES 下 count 是索引数）
    out.assign(view.count * view.stride, 0u);

    const auto* source = static_cast<const unsigned char*>(view.data);
    int result = -1;
    switch (view.mode)
    {
    case k_meshopt_mode_attributes:
        result = meshopt_decodeVertexBuffer(out.data(), view.count, view.stride, source, view.size);
        break;
    case k_meshopt_mode_triangles:
        result = meshopt_decodeIndexBuffer(out.data(), view.count, view.stride, source, view.size);
        break;
    case k_meshopt_mode_indices:
        result = meshopt_decodeIndexSequence(out.data(), view.count, view.stride, source, view.size);
        break;
    default:
        warn("read_gltf: bufferViews[{}] 的 EXT_meshopt_compression mode = {} 未知"
             "（0=ATTRIBUTES/1=TRIANGLES/2=INDICES）⇒ 已拒绝",
             view_index,
             view.mode);
        return false;
    }
    if (result != 0)
    {
        warn("read_gltf: bufferViews[{}] 的 EXT_meshopt_compression 解压失败（mode={}）⇒ 已拒绝",
             view_index,
             view.mode);
        return false;
    }
    // 过滤器只对 ATTRIBUTES 有意义（规范：其余 mode 的 `filter` 必须缺省或 NONE）
    if (view.mode == k_meshopt_mode_attributes)
    {
        switch (view.filter)
        {
        case k_meshopt_filter_none: break;
        case k_meshopt_filter_octahedral: meshopt_decodeFilterOct(out.data(), view.count, view.stride); break;
        case k_meshopt_filter_quaternion: meshopt_decodeFilterQuat(out.data(), view.count, view.stride); break;
        case k_meshopt_filter_exponential: meshopt_decodeFilterExp(out.data(), view.count, view.stride); break;
        default:
            warn("read_gltf: bufferViews[{}] 的 EXT_meshopt_compression filter = {} 未知（0=NONE/"
                 "1=OCTAHEDRAL/2=QUATERNION/3=EXPONENTIAL）⇒ 已拒绝",
                 view_index,
                 view.filter);
            return false;
        }
    }
    return true;
}

} // namespace asg::detail
