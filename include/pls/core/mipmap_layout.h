#pragma once

// ---------------------------------------------------------------------------
// MipmapLayout：mipmap 布局（各级尺寸），挂在 Data 的 auxiliary 上。
//
// 对齐 VSG vsg/core/MipmapLayout.h。差异（记录于 docs/road_mappings/
// 08_io_mapping.md「Data 体系（core 域）」）：
//   - VSG 用 vsg::uivec4 存每级尺寸；PLS maths 无 uivec4，改为自定 Mipmap
//     结构（x/y/z 三级尺寸，w 分量无消费者故裁剪）。
//   - read()/write() 推迟到 io 阶段 6（同 Options 先例）。
// ---------------------------------------------------------------------------

#include <pls/core/inherit.h>
#include <pls/core/object.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace pls
{

// 单个 mipmap 级别的尺寸（宽/高/深）。
struct Mipmap
{
    uint32_t x = 1;
    uint32_t y = 1;
    uint32_t z = 1;
};

// mipmap 布局：各级尺寸的列表。Data::compute_value_count_including_mipmaps
// 与 pixel_extents 依据它计算（块压缩 + mipmap 场景）。
class PLS_API MipmapLayout : public Inherit<Object, MipmapLayout>
{
public:
    MipmapLayout();
    explicit MipmapLayout(std::size_t size);

    using Mipmaps = std::vector<Mipmap>;

    // 各级 mipmap 尺寸（直接读写，与 VSG 生态一致）。
    Mipmaps mipmaps;

    std::size_t size() const { return mipmaps.size(); }
    Mipmap& at(std::size_t i) { return mipmaps[i]; }
    const Mipmap& at(std::size_t i) const { return mipmaps[i]; }

    void set(std::size_t i, const Mipmap& value) { mipmaps[i] = value; }

    Mipmaps::iterator begin() { return mipmaps.begin(); }
    Mipmaps::iterator end() { return mipmaps.end(); }
    Mipmaps::const_iterator begin() const { return mipmaps.begin(); }
    Mipmaps::const_iterator end() const { return mipmaps.end(); }

    // TODO(io 阶段 6)：回补 read()/write()（见 08_io_mapping.md）。

protected:
    ~MipmapLayout() override;
};

} // namespace pls
