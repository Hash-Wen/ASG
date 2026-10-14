// TextureCache 实现：per-image 独立纹理 + CPU box-filter mip 链（见 texture_cache.h）。

#include "texture_cache.h"

#include <cstdint>
#include <cstring>
#include <vector>

#include <asg/core/array2d.h>
#include <asg/io/logger.h>
#include <asg/maths/vec4.h>
#include <asg/state/image.h>

// v5 G3 续（2026-09-15）：box filter 与 mip 链构建抽到 `mipmap_util.h` —— 与 GL 端 texture array
// **共用同一套实现**（避免"两套 mip 算法悄悄不一致"换成新的跨端差异；见该文件头注释）。
#include "mipmap_util.h"
#include "upload_stats.h"

namespace asg
{
namespace backend
{

namespace
{
using namespace Diligent;

} // namespace

TextureCache::TextureCache(Diligent::IRenderDevice* device) : device_(device) {}

TextureCache::~TextureCache() = default;

bool TextureCache::create_texture(const asg::Image& image, Cached& out, bool srgb)
{
    const auto* pixels = dynamic_cast<const asg::Array2D<asg::ubvec4>*>(image.data.get());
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

    // v6 V6.3 M1：本段 = 纹理的 CPU 准备（mip 链 box filter）+ GPU 创建（上行耗时口径之一）。
    const UploadScope upload_scope;

    // 逐级 box filter 生成 mip 链（level 0 = 原图；直到 1×1）。**单点实现**见 `mipmap_util.h`。
    const std::vector<std::vector<std::uint8_t>> levels =
        build_mip_chain_rgba8(reinterpret_cast<const std::uint8_t*>(pixels->data()), width, height);

    TextureDesc td;
    td.Name = "IndependentTexture";
    td.Type = RESOURCE_DIM_TEX_2D;
    td.Width = width;
    td.Height = height;
    td.MipLevels = static_cast<Uint32>(levels.size());
    // 颜色贴图标 sRGB（与 GL 路径的 texture array 一致：采样自动 decode）；MR 贴图走线性
    // （UNORM）——它是数据不是颜色，sRGB 解码会把 G/B 提亮。
    td.Format = srgb ? TEX_FORMAT_RGBA8_UNORM_SRGB : TEX_FORMAT_RGBA8_UNORM;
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
    return white_srv_impl(/*linear=*/false);
}

Diligent::ITextureView* TextureCache::white_srv_linear()
{
    return white_srv_impl(/*linear=*/true);
}

Diligent::ITextureView* TextureCache::white_srv_impl(bool linear)
{
    Cached& slot = linear ? white_linear_ : white_;
    if (!slot.srv)
    {
        // 1×1 白：无贴图几何的兜底（采样值 = 1.0，不改变颜色）。
        // UNORM 与 sRGB 下 255 都解码为 **1.0f（精确）** → 无 MR 贴图时 factor × 1.0f 零扰动。
        const std::uint8_t white_pixel[4] = {255, 255, 255, 255};
        TextureDesc td;
        td.Name = linear ? "WhiteTextureLinear" : "WhiteTexture";
        td.Type = RESOURCE_DIM_TEX_2D;
        td.Width = 1;
        td.Height = 1;
        td.MipLevels = 1;
        td.Format = linear ? TEX_FORMAT_RGBA8_UNORM : TEX_FORMAT_RGBA8_UNORM_SRGB;
        td.BindFlags = BIND_SHADER_RESOURCE;
        td.Usage = USAGE_DEFAULT;
        TextureSubResData sub_res;
        sub_res.pData = white_pixel;
        sub_res.Stride = 4;
        TextureData tex_data;
        tex_data.NumSubresources = 1;
        tex_data.pSubResources = &sub_res;
        device_->CreateTexture(td, &tex_data, &slot.texture);
        if (slot.texture)
        {
            slot.srv = slot.texture->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
        }
    }
    return slot.srv;
}

Diligent::ITextureView* TextureCache::ensure_srv(const asg::Image* image)
{
    return ensure_srv_impl(image, /*linear=*/false);
}

Diligent::ITextureView* TextureCache::ensure_srv_linear(const asg::Image* image)
{
    return ensure_srv_impl(image, /*linear=*/true);
}

Diligent::ITextureView* TextureCache::ensure_srv_impl(const asg::Image* image, bool linear)
{
    if (image == nullptr || !image->data || !image->data->data_available())
    {
        return white_srv_impl(linear);
    }
    auto& cache = linear ? cache_linear_ : cache_;
    auto it = cache.find(image);
    if (it != cache.end())
    {
        return it->second.srv;
    }
    Cached created;
    if (!create_texture(*image, created, /*srgb=*/!linear))
    {
        asg::warn("[modern] failed to create independent texture ({}x{}); using white fallback",
                  image->width(), image->height());
        cache[image] = Cached{}; // 记空，避免每帧重试
        return white_srv_impl(linear);
    }
    auto& stored = cache[image];
    stored = std::move(created);
    return stored.srv;
}

} // namespace backend
} // namespace asg
