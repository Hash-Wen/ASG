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

bool TextureCache::create_texture(const asg::Image& image, bool srgb,
                                  const std::vector<std::vector<std::uint8_t>>& levels, Cached& out)
{
    const std::uint32_t width = image.width();
    const std::uint32_t height = image.height();
    if (width == 0 || height == 0 || levels.empty())
    {
        return false;
    }

    // v6 V6.3 M1：本段 = 纹理的 **GPU 创建**（上行耗时口径之一）。CPU 侧的 mip 链已由阶段 B
    // 算好（`prepare_texture`）—— 它的墙钟由编排器在 `parallel_for` 外面记，见 texture_cache.h
    // 的三段式说明；同步路径则在 `ensure_srv_impl` 里为阶段 B 单独记一次。
    const UploadScope upload_scope;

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

TextureCache::TextureStage TextureCache::begin_texture(const asg::Image* image, bool linear,
                                                       TextureJob& out_job)
{
    out_job = TextureJob{};
    if (image == nullptr || !image->data || !image->data->data_available())
    {
        return TextureStage::Invalid;
    }
    auto& cache = linear ? cache_linear_ : cache_;
    if (cache.find(image) != cache.end())
    {
        return TextureStage::Ready; // 含"此前建失败"的空条目（避免每帧重试，见 commit_texture）
    }
    const auto* pixels = dynamic_cast<const asg::Array2D<asg::ubvec4>*>(image->data.get());
    if (pixels == nullptr)
    {
        return TextureStage::Invalid;
    }
    const std::uint32_t width = pixels->width();
    const std::uint32_t height = pixels->height();
    if (width == 0 || height == 0)
    {
        return TextureStage::Invalid;
    }
    out_job.image = image;
    out_job.srgb = !linear;
    out_job.level0 = reinterpret_cast<const std::uint8_t*>(pixels->data());
    out_job.width = width;
    out_job.height = height;
    return TextureStage::NeedPrep;
}

void TextureCache::prepare_texture(TextureJob& job) const
{
    // ⚠️ 只允许纯数据：不碰 `device_`、不碰缓存表、不记账（见 texture_cache.h 的三段式说明）。
    job.levels = build_mip_chain_rgba8(job.level0, job.width, job.height);
}

Diligent::ITextureView* TextureCache::commit_texture(TextureJob& job)
{
    auto& cache = job.srgb ? cache_ : cache_linear_;
    Cached created;
    if (!create_texture(*job.image, job.srgb, job.levels, created))
    {
        asg::warn("[modern] failed to create independent texture ({}x{}); using white fallback",
                  job.image->width(), job.image->height());
        // v6 V6.3 M2 保活：失败也持源 `Image` —— 键留在表里（避免每帧重试）就必须保证
        // 键指针有效，否则上游 release 后新对象复用同一地址会**误命中**这条空条目。
        auto& stored = cache[job.image];
        stored = Cached{};
        stored.source = job.image;
        return white_srv_impl(/*linear=*/!job.srgb);
    }
    auto& stored = cache[job.image];
    stored = std::move(created);
    stored.source = job.image; // 保活（见 Cached::source 注释）
    return stored.srv;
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

Diligent::ITextureView* TextureCache::find_srv(const asg::Image* image)
{
    return find_srv_impl(image, /*linear=*/false);
}

Diligent::ITextureView* TextureCache::find_srv_linear(const asg::Image* image)
{
    return find_srv_impl(image, /*linear=*/true);
}

Diligent::ITextureView* TextureCache::find_srv_impl(const asg::Image* image, bool linear)
{
    // **只查不建**（v6 V6.3 M3b）：与 `ensure_srv_impl` 只差 `NeedPrep` 那一步 —— 未命中时
    // 不建纹理、不算 mip、不记账（见 texture_cache.h 的说明），直接给白纹理兜底。
    TextureJob job;
    const TextureStage stage = begin_texture(image, linear, job);
    if (stage == TextureStage::Ready)
    {
        auto& cache = linear ? cache_linear_ : cache_;
        return cache[image].srv; // 空条目（此前建失败）⇒ nullptr，与 ensure_srv_impl 一致
    }
    return white_srv_impl(linear); // Invalid（无像素 / 非 RGBA8）或 NeedPrep（本帧不建）⇒ 兜底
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
    // v6 V6.3 M3a：三段式的**同步等价串联**（录制路径与任何非预热路径仍走这里；预热已完成
    // ⇒ 命中即返回，与拆分前逐位一致）。
    TextureJob job;
    const TextureStage stage = begin_texture(image, linear, job);
    if (stage == TextureStage::Invalid)
    {
        return white_srv_impl(linear);
    }
    if (stage == TextureStage::Ready)
    {
        auto& cache = linear ? cache_linear_ : cache_;
        return cache[image].srv; // 空条目（此前建失败）⇒ nullptr，与拆分前一致
    }
    {
        // v6 V6.3 M1：本段 = 纹理的 **CPU 准备**（mip 链 box filter）。同步路径在此记账；
        // 并行路径同一段墙钟由编排器在 `parallel_for` 外面记（阶段 B 本身不记账）。
        const UploadScope upload_scope;
        prepare_texture(job);
    }
    return commit_texture(job);
}

} // namespace backend
} // namespace asg
