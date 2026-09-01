#include <pls/core/mipmap_layout.h>

namespace pls
{

MipmapLayout::MipmapLayout() = default;

MipmapLayout::MipmapLayout(std::size_t size) :
    mipmaps(size) {}

MipmapLayout::~MipmapLayout() = default;

} // namespace pls
