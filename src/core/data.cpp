#include <pls/core/auxiliary.h>
#include <pls/core/data.h>
#include <pls/core/mipmap_layout.h>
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

void Data::_copy(const Data& rhs)
{
    properties = rhs.properties;
    // 不复制 Auxiliary 元数据（含 mipmap 布局引用）：PLS Auxiliary 无整表
    // 拷贝接口且元数据当前无消费者；需要时再给 Auxiliary 加 copy 接口（同
    // Options 阶段 5 先例，记录于 08_io_mapping.md）。
}

void Data::_clear()
{
    if (auxiliary()) auxiliary()->clear();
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

void Data::set_mipmap_layout(MipmapLayout* mipmap_layout)
{
    if (mipmap_layout)
        set_object("mipmapLayout", ref_ptr<MipmapLayout>(mipmap_layout));
    else if (auxiliary())
        remove_object("mipmapLayout");
}

const MipmapLayout* Data::get_mipmap_layout() const
{
    if (auto obj = object("mipmapLayout")) return obj->cast<MipmapLayout>();
    return nullptr;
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

    if (auto mipmap_layout = get_mipmap_layout())
    {
        for (const auto& mipmap : *mipmap_layout)
        {
            // 向上取整到压缩块尺寸。
            std::size_t w = (mipmap.x + properties.block_width - 1) / properties.block_width;
            std::size_t h = (mipmap.y + properties.block_height - 1) / properties.block_height;
            std::size_t d = (mipmap.z + properties.block_depth - 1) / properties.block_depth;

            count += w * h * d;
        }
        count *= face_count;
    }
    else
    {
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
    }

    return count;
}

std::tuple<uint32_t, uint32_t, uint32_t, uint32_t> Data::pixel_extents() const
{
    auto [face_depth, face_count] = face_depth_and_count();

    uint32_t w = width() * properties.block_width;
    uint32_t h = height() * properties.block_height;
    uint32_t d = face_depth * properties.block_depth;

    if (auto mipmap_layout = get_mipmap_layout())
    {
        auto mipmap = mipmap_layout->at(0);
        w = mipmap.x;
        h = mipmap.y;
        d = mipmap.z;
    }

    return {w, h, d, face_count};
}

} // namespace pls
