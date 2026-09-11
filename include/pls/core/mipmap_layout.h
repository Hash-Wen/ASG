#pragma once

// ---------------------------------------------------------------------------
// MipmapLayout：mipmap 布局（各级尺寸），挂在 Data 的 auxiliary 上。
//
// 对齐 VSG vsg/core/MipmapLayout.h。差异（记录于 docs/reference/vsg_migration/
// 08_io_mapping.md「Data 体系（core 域）」）：
//   - VSG 用 vsg::uivec4 存每级尺寸；PLS maths 无 uivec4，改为自定 Mipmap
//     结构（x/y/z 三级尺寸，w 分量无消费者故裁剪）。
//   - read()/write() 于 2026-09（P1-1 审计补全）：VSG 用 readValues/writeValues
//     容器模板（PLS io 阶段 6 已裁），按 PLS 显式循环模式读写。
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

    // 序列化（照 VSG MipmapLayout::read/write，P1-1 审计补全）：VSG 用
    // readValues/writeValues 容器模板（PLS 已裁），此处按 PLS 显式循环模式
    // 读写 mipmap_count + 逐级 Mipmap 的 x/y/z（属性 "mipmap"）。
    void read(Input& input) override;
    void write(Output& output) const override;

    // 类名（完整名 "pls::MipmapLayout"）：序列化写对象按 class_name() 标识
    // 类型（AsciiOutput::write 调用），缺此会写成 Object 导致读回失败。
    const char* class_name() const noexcept override;

protected:
    ~MipmapLayout() override;
};

} // namespace pls
