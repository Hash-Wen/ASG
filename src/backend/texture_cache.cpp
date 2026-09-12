// TextureCache 实现：per-image 独立纹理 + CPU box-filter mip 链（见 texture_cache.h）。

#include "texture_cache.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include <pls/core/array2d.h>
#include <pls/io/logger.h>
#include <pls/maths/vec4.h>
#include <pls/state/image.h>

namespace pls
{
namespace backend
{

namespace
{
using namespace Diligent;

// RGBA8 单级 box filter 降采样（2×2 平均；奇数尺寸用 clamp 采样边界，最小 1×1）。
void box_filter_rgba8(const std::uint8_t* src, std::uint32_t sw, std::uint32_t sh, std::uint8_t* dst,
                      std::uint32_t dw, std::uint32_t dh)
{
    for (std::uint32_t y = 0; y < dh; ++y)
    {
        const std::uint32_t y0 = std::min(y * 2, sh - 1);
        const std::uint32_t y1 = std::min(y * 2 + 1, sh - 1);
        for (std::uint32_t x = 0; x < dw; ++x)
        {
            const std::uint32_t x0 = std::min(x * 2, sw - 1);
            const std::uint32_t x1 = std::min(x * 2 + 1, sw - 1);
            const std::uint8_t* p00 = src + (static_cast<size_t>(y0) * sw + x0) * 4;
            const std::uint8_t* p01 = src + (static_cast<size_t>(y0) * sw + x1) * 4;
            const std::uint8_t* p10 = src + (static_cast<size_t>(y1) * sw + x0) * 4;
            const std::uint8_t* p11 = src + (static_cast<size_t>(y1) * sw + x1) * 4;
            std::uint8_t* o = dst + (static_cast<size_t>(y) * dw + x) * 4;
            for (int c = 0; c < 4; ++c)
            {
                const int sum = p00[c] + p01[c] + p10[c] + p11[c];
                o[c] = static_cast<std::uint8_t>((sum + 2) / 4);
            }
        }
    }
}

} // namespace

TextureCache::TextureCache(Diligent::IRenderDevice* device) : device_(device) {}

TextureCache::~TextureCache() = default;

bool TextureCache::create_texture(const pls::Image& image, Cached& out)
{
    const auto* pixels = dynamic_cast<const pls::Array2D<pls::ubvec4>*>(image.data.get());
    if (pixels == nullptr)
    {
        return false;
    }
    const std::uint32_t width = pixels->width();
    const std::uint32_t height = pixels->height();
    if (width == 0 || height == 0)
    {
        return false;
    }

    // 逐级 box filter 生成 mip 链（level 0 = 原图；直到 1×1）。
    std::vector<std::vector<std::uint8_t>> levels;
    levels.emplace_back(static_cast<size_t>(width) * height * 4);
    std::memcpy(levels[0].data(), pixels->data(), levels[0].size());
    std::uint32_t level_w = width;
    std::uint32_t level_h = height;
    while (level_w > 1 || level_h > 1)
    {
        const std::uint32_t next_w = std::max<std::uint32_t>(1, level_w / 2);
        const std::uint32_t next_h = std::max<std::uint32_t>(1, level_h / 2);
        levels.emplace_back(static_cast<size_t>(next_w) * next_h * 4);
        box_filter_rgba8(levels[levels.size() - 2].data(), level_w, level_h, levels.back().data(),
                         next_w, next_h);
        level_w = next_w;
        level_h = next_h;
    }

    TextureDesc td;
    td.Name = "IndependentTexture";
    td.Type = RESOURCE_DIM_TEX_2D;
    td.Width = width;
    td.Height = height;
    td.MipLevels = static_cast<Uint32>(levels.size());
    // 与 GL 路径的 texture array 一致标 sRGB：采样时自动 decode → 输出还原正确。
    td.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
    td.BindFlags = BIND_SHADER_RESOURCE;
    td.Usage = USAGE_DEFAULT;

    std::vector<TextureSubResData> sub_res(levels.size());
    std::uint32_t sub_w = width;
    for (size_t i = 0; i < levels.size(); ++i)
    {
        sub_res[i].pData = levels[i].data();
        sub_res[i].Stride = static_cast<Uint64>(sub_w) * 4; // row pitch = w × 4B
        sub_w = std::max<std::uint32_t>(1, sub_w / 2);
    }
    TextureData tex_data;
    tex_data.NumSubresources = static_cast<Uint32>(sub_res.size());
    tex_data.pSubResources = sub_res.data();

    device_->CreateTexture(td, &tex_data, &out.texture);
    if (!out.texture)
    {
        return false;
    }
    out.srv = out.texture->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
    return out.srv != nullptr;
}

Diligent::ITextureView* TextureCache::white_srv()
{
    if (!white_.srv)
    {
        // 1×1 白（sRGB）：无贴图几何的兜底（采样值 = 1.0，不改变颜色）。
        const std::uint8_t white_pixel[4] = {255, 255, 255, 255};
        TextureDesc td;
        td.Name = "WhiteTexture";
        td.Type = RESOURCE_DIM_TEX_2D;
        td.Width = 1;
        td.Height = 1;
        td.MipLevels = 1;
        td.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
        td.BindFlags = BIND_SHADER_RESOURCE;
        td.Usage = USAGE_DEFAULT;
        TextureSubResData sub_res;
        sub_res.pData = white_pixel;
        sub_res.Stride = 4;
        TextureData tex_data;
        tex_data.NumSubresources = 1;
        tex_data.pSubResources = &sub_res;
        device_->CreateTexture(td, &tex_data, &white_.texture);
        if (white_.texture)
        {
            white_.srv = white_.texture->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
        }
    }
    return white_.srv;
}

Diligent::ITextureView* TextureCache::ensure_srv(const pls::Image* image)
{
    if (image == nullptr || !image->data || !image->data->data_available())
    {
        return white_srv();
    }
    auto it = cache_.find(image);
    if (it != cache_.end())
    {
        return it->second.srv;
    }
    Cached created;
    if (!create_texture(*image, created))
    {
        pls::warn("[modern] failed to create independent texture ({}x{}); using white fallback",
                  image->width(), image->height());
        cache_[image] = Cached{}; // 记空，避免每帧重试
        return white_srv();
    }
    auto& stored = cache_[image];
    stored = std::move(created);
    return stored.srv;
}

} // namespace backend
} // namespace pls
