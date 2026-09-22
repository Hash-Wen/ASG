#include <pls/core/data.h>
#include <pls/io/input.h>
#include <pls/io/output.h>

#include <algorithm>
#include <cstring>

namespace pls
{

int Data::Properties::compare(const Properties& rhs) const noexcept
{
    // 三态比较：按成员出现顺序逐项比较（PLS 无 compare_memory，手写）。
    if (format != rhs.format) return format < rhs.format ? -1 : 1;
    if (stride != rhs.stride) return stride < rhs.stride ? -1 : 1;
    if (mip_levels != rhs.mip_levels) return mip_levels < rhs.mip_levels ? -1 : 1;
    if (block_width != rhs.block_width) return block_width < rhs.block_width ? -1 : 1;
    if (block_height != rhs.block_height) return block_height < rhs.block_height ? -1 : 1;
    if (block_depth != rhs.block_depth) return block_depth < rhs.block_depth ? -1 : 1;
    if (origin != rhs.origin) return static_cast<uint8_t>(origin) < static_cast<uint8_t>(rhs.origin) ? -1 : 1;
    if (image_view_type != rhs.image_view_type) return static_cast<int8_t>(image_view_type) < static_cast<int8_t>(rhs.image_view_type) ? -1 : 1;
    if (data_variance != rhs.data_variance) return static_cast<uint8_t>(data_variance) < static_cast<uint8_t>(rhs.data_variance) ? -1 : 1;
    if (allocator_type != rhs.allocator_type) return static_cast<uint8_t>(allocator_type) < static_cast<uint8_t>(rhs.allocator_type) ? -1 : 1;
    return 0;
}

Data::Properties& Data::Properties::operator=(const Properties& rhs)
{
    if (&rhs == this) return *this;

    format = rhs.format;
    if (rhs.stride != 0) stride = rhs.stride;
    mip_levels = rhs.mip_levels;
    block_width = rhs.block_width;
    block_height = rhs.block_height;
    block_depth = rhs.block_depth;
    origin = rhs.origin;
    image_view_type = rhs.image_view_type;
    data_variance = rhs.data_variance;
    allocator_type = rhs.allocator_type;

    return *this;
}

int Data::compare(const Object& rhs_object) const
{
    int result = Object::compare(rhs_object);
    if (result != 0) return result;

    auto& rhs = static_cast<const Data&>(rhs_object);

    if ((result = properties.compare(rhs.properties))) return result;

    // 数据更短的视为更小。
    if (data_size() < rhs.data_size()) return -1;
    if (data_size() > rhs.data_size()) return 1;

    // 双方皆空则相等。
    if (data_size() == 0) return 0;

    // 逐字节比较数据内容。
    return std::memcmp(data_pointer(), rhs.data_pointer(), data_size());
}

int Data::compare_value(const Data& rhs) const
{
    // 默认策略（M4）：先比长度，再逐字节 = 「`data_size()` 序 + `memcmp`」。
    // 对 POD 单值（`Value<T>`）与数组都能给出**一致的全序**；等值语义 = 内容相等。
    // ⚠️ 顺序是**字节序**（不跨端可移植）；需要内容语义的类型（如 `std::string`）自行覆写。
    const size_t lhs_size = data_size();
    const size_t rhs_size = rhs.data_size();
    if (lhs_size != rhs_size)
    {
        return lhs_size < rhs_size ? -1 : 1;
    }
    if (lhs_size == 0)
    {
        return 0;
    }
    const int result = std::memcmp(data_pointer(), rhs.data_pointer(), lhs_size);
    return result < 0 ? -1 : (result > 0 ? 1 : 0);
}

void Data::_copy(const Data& rhs)
{
    properties = rhs.properties;
    // 元数据不在复制范围内 —— `Data` 本来就不携带元数据（D93：只挂 `Asset` 派生类型）。
}

void Data::_clear()
{
    // D93（2026-09-18）：`Data` **不再持有元数据**（元数据只挂在 `Asset` 派生类型上；
    // `Data` / `Array*` / `Value<T>` 都不是）⇒ 本函数**退化为空操作**。
    // 保留它是为了不打断 `Array` / `Array2D` / `Array3D` 在 `_delete()` 收尾处的调用点。
    //（M2 期间这里曾是 `if (metadata()) metadata()->clear();` —— 随挂载点下移而消失。）
}

// 序列化（io 阶段 6 回补）：读写 Properties 元数据。PLS 无历史版本，故无
// VSG 的 0.6.1 版本分支（dataVariance 直接写）。allocator_type 为分配策略
// 不落盘（VSG 同款）；数据载荷由派生类（Array 等）继续覆写。
void Data::read(Input& input)
{
    Object::read(input);
    input.read_value<uint32_t>("format", properties.format);
    input.read_value<uint32_t>("stride", properties.stride);
    input.read_value<uint32_t>("mip_levels", properties.mip_levels);
    input.read_value<uint32_t>("block_width", properties.block_width);
    input.read_value<uint32_t>("block_height", properties.block_height);
    input.read_value<uint32_t>("block_depth", properties.block_depth);
    input.read_value<uint32_t>("origin", properties.origin);
    input.read_value<uint32_t>("image_view_type", properties.image_view_type);
    input.read_value<uint32_t>("data_variance", properties.data_variance);
}

void Data::write(Output& output) const
{
    Object::write(output);
    output.write_value<uint32_t>("format", properties.format);
    output.write_value<uint32_t>("stride", properties.stride);
    output.write_value<uint32_t>("mip_levels", properties.mip_levels);
    output.write_value<uint32_t>("block_width", properties.block_width);
    output.write_value<uint32_t>("block_height", properties.block_height);
    output.write_value<uint32_t>("block_depth", properties.block_depth);
    output.write_value<uint32_t>("origin", properties.origin);
    output.write_value<uint32_t>("image_view_type", properties.image_view_type);
    output.write_value<uint32_t>("data_variance", properties.data_variance);
}

std::pair<uint32_t, uint32_t> Data::face_depth_and_count() const
{
    // 依据 image_view_type 计算面深度与面数
    //（参考 Vulkan VkImageViewType 语义，见 08_io_mapping.md）。
    switch (properties.image_view_type)
    {
    case ImageViewType::Cube:
    case ImageViewType::CubeArray:
        return {depth() / 6, 6};
    case ImageViewType::Type1DArray:
    case ImageViewType::Type2DArray:
        return {1, depth()};
    default:
        return {depth(), 1};
    }
}

std::size_t Data::compute_value_count_including_mipmaps() const
{
    std::size_t count = 0;

    auto [face_depth, face_count] = face_depth_and_count();

    std::size_t x = width() * properties.block_width;
    std::size_t y = height() * properties.block_height;
    std::size_t z = face_depth * properties.block_depth;

    auto mip_levels = std::max(properties.mip_levels, uint8_t(1));
    for (uint8_t level = 0; level < mip_levels; ++level)
    {
        std::size_t w = (x + properties.block_width - 1) / properties.block_width;
        std::size_t h = (y + properties.block_height - 1) / properties.block_height;
        std::size_t d = (z + properties.block_depth - 1) / properties.block_depth;

        count += w * h * d;

        if (x > 1) x = x / 2;
        if (y > 1) y = y / 2;
        if (z > 1) z = z / 2;
    }

    count *= face_count;

    return count;
}

std::tuple<uint32_t, uint32_t, uint32_t, uint32_t> Data::pixel_extents() const
{
    auto [face_depth, face_count] = face_depth_and_count();

    uint32_t w = width() * properties.block_width;
    uint32_t h = height() * properties.block_height;
    uint32_t d = face_depth * properties.block_depth;

    return {w, h, d, face_count};
}

} // namespace pls
