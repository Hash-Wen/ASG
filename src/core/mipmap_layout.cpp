#include <pls/core/mipmap_layout.h>

#include <pls/io/input.h>
#include <pls/io/output.h>

namespace pls
{

MipmapLayout::MipmapLayout() = default;

MipmapLayout::MipmapLayout(std::size_t size) :
    mipmaps(size) {}

MipmapLayout::~MipmapLayout() = default;

void MipmapLayout::read(Input& input)
{
    Object::read(input);

    uint32_t count = 0;
    input.read_value<uint32_t>("mipmap_count", count);
    mipmaps.resize(count);
    for (auto& mipmap : mipmaps)
    {
        // Mipmap 为 POD 结构无 read/write 成员，逐字段读取（同 Data::Properties
        // 逐字段序列化的先例）。
        uint32_t x = 0;
        uint32_t y = 0;
        uint32_t z = 0;
        input.read("mipmap", x, y, z);
        mipmap = Mipmap{x, y, z};
    }
}

void MipmapLayout::write(Output& output) const
{
    Object::write(output);

    output.write_value<uint32_t>("mipmap_count", static_cast<uint32_t>(mipmaps.size()));
    for (const auto& mipmap : mipmaps)
    {
        uint32_t x = mipmap.x;
        uint32_t y = mipmap.y;
        uint32_t z = mipmap.z;
        output.write("mipmap", x, y, z);
    }
}

const char* MipmapLayout::class_name() const noexcept
{
    return "pls::MipmapLayout";
}

} // namespace pls
