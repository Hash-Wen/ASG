// TextureBank 实现：场景贴图打包为单个 texture array + slice 映射（见 texture_array.h）。

#include "texture_array.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>

#include <pls/app/view.h>
#include <pls/core/data.h>
#include <pls/nodes/geometry.h>

#include "scene_collect.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"

namespace pls
{
namespace backend
{
namespace
{

// RGBA8 双线性缩放：把源图（src_w×src_h）重采样到 dst_w×dst_h，用于把不同尺寸贴图
// 统一成 texture array 的 slice 尺寸。行主序、每像素 4 字节。同尺寸时直接 memcpy。
// 像素中心对齐（(x+0.5)*sw/dw - 0.5），边界 clamp。
void bilinear_resize_rgba8(const uint8_t* src, uint32_t src_w, uint32_t src_h,
                           uint8_t* dst, uint32_t dst_w, uint32_t dst_h)
{
    if (dst_w == 0 || dst_h == 0)
    {
        return;
    }
    if (src_w == dst_w && src_h == dst_h)
    {
        std::memcpy(dst, src, static_cast<size_t>(dst_w) * dst_h * 4);
        return;
    }
    const auto clamp = [](int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); };
    for (uint32_t y = 0; y < dst_h; ++y)
    {
        float sy = (static_cast<float>(y) + 0.5f) * static_cast<float>(src_h) /
                       static_cast<float>(dst_h) -
                   0.5f;
        const int y0 = clamp(static_cast<int>(std::floor(sy)), 0, static_cast<int>(src_h) - 1);
        const int y1 = clamp(y0 + 1, 0, static_cast<int>(src_h) - 1);
        const float fy = sy - static_cast<float>(y0);
        for (uint32_t x = 0; x < dst_w; ++x)
        {
            float sx = (static_cast<float>(x) + 0.5f) * static_cast<float>(src_w) /
                           static_cast<float>(dst_w) -
                       0.5f;
            const int x0 = clamp(static_cast<int>(std::floor(sx)), 0, static_cast<int>(src_w) - 1);
            const int x1 = clamp(x0 + 1, 0, static_cast<int>(src_w) - 1);
            const float fx = sx - static_cast<float>(x0);

            const uint8_t* p00 = src + (static_cast<size_t>(y0) * src_w + static_cast<uint32_t>(x0)) * 4;
            const uint8_t* p01 = src + (static_cast<size_t>(y0) * src_w + static_cast<uint32_t>(x1)) * 4;
            const uint8_t* p10 = src + (static_cast<size_t>(y1) * src_w + static_cast<uint32_t>(x0)) * 4;
            const uint8_t* p11 = src + (static_cast<size_t>(y1) * src_w + static_cast<uint32_t>(x1)) * 4;

            uint8_t* o = dst + (static_cast<size_t>(y) * dst_w + x) * 4;
            for (int c = 0; c < 4; ++c)
            {
                const float v = (1.0f - fx) * ((1.0f - fy) * p00[c] + fy * p10[c]) +
                                fx * ((1.0f - fy) * p01[c] + fy * p11[c]);
                o[c] = static_cast<uint8_t>(v + 0.5f);
            }
        }
    }
}

} // namespace

TextureBank::TextureBank(Diligent::IRenderDevice* device) : device_(device) {}

TextureBank::~TextureBank() = default;

bool TextureBank::rebuild(View& view)
{
    // 1) 收集全部贴图像素数据指针（去重）→ 定层序。
    std::vector<const void*> keys = collect_image_keys(view);
    std::sort(keys.begin(), keys.end());

    // 目标尺寸：所有贴图最大宽高，再向上对齐到 2 的幂（仅全白层时退回 1×1）。
    // 对齐动机：老 GL 对 2 的幂纹理的优化路径友好；常见贴图本为 256/512/1024 等
    // 2 的幂，max 本身即 POT → 无任何实际变化，但可避免混入 NPOT 图时整个 array
    // 意外变 NPOT。
    uint32_t target_w = 1;
    uint32_t target_h = 1;
    for (const void* key : keys)
    {
        const auto* pixel = static_cast<const pls::Data*>(key);
        target_w = std::max(target_w, pixel->width());
        target_h = std::max(target_h, pixel->height());
    }
    const auto next_pow2 = [](uint32_t v) {
        uint32_t p = 1;
        while (p < v)
        {
            p <<= 1;
        }
        return p;
    };
    target_w = next_pow2(target_w);
    target_h = next_pow2(target_h);

    const Diligent::Uint32 num_images = static_cast<Diligent::Uint32>(keys.size());
    const Diligent::Uint32 num_layers = num_images + 1; // +1 全白兜底层
    const size_t layer_bytes = static_cast<size_t>(target_w) * target_h * 4;

    // 2) 为每个 slice 准备初始数据（先全白填充，再对真实贴图缩放覆盖）。
    std::vector<std::vector<std::uint8_t>> slices(num_layers, std::vector<std::uint8_t>(layer_bytes, 255));
    for (Diligent::Uint32 i = 0; i < num_images; ++i)
    {
        const auto* pixel = static_cast<const pls::Data*>(keys[i]);
        const uint32_t src_w = pixel->width();
        const uint32_t src_h = pixel->height();
        bilinear_resize_rgba8(static_cast<const uint8_t*>(pixel->data_pointer()),
                              src_w, src_h, slices[i].data(), target_w, target_h);
    }

    // 3) 创建 2D array 纹理。采样器（immutable linear）已随 PSO 烘焙（ScenePipeline）。
    Diligent::TextureDesc td;
    td.Name = "SceneTextureArray";
    td.Type = Diligent::RESOURCE_DIM_TEX_2D_ARRAY;
    td.Width = target_w;
    td.Height = target_h;
    td.ArraySize = num_layers;
    td.MipLevels = 1; // 无 mip 约定（sampler mipmap 强制组合会采样未初始化 level）
    // 格式标 sRGB：交换链是 sRGB surface，标 sRGB 后采样自动 decode → 输出还原正确。
    td.Format = Diligent::TEX_FORMAT_RGBA8_UNORM_SRGB;
    td.BindFlags = Diligent::BIND_SHADER_RESOURCE;
    td.Usage = Diligent::USAGE_DEFAULT;

    std::vector<Diligent::TextureSubResData> sub_res(num_layers);
    for (Diligent::Uint32 i = 0; i < num_layers; ++i)
    {
        sub_res[i].pData = slices[i].data();
        sub_res[i].Stride = static_cast<Diligent::Uint64>(target_w) * 4; // row pitch = w × 4B
    }
    Diligent::TextureData tex_data;
    tex_data.NumSubresources = num_layers;
    tex_data.pSubResources = sub_res.data();

    Diligent::RefCntAutoPtr<Diligent::ITexture> new_array;
    device_->CreateTexture(td, &tex_data, &new_array);
    if (!new_array)
    {
        return false;
    }
    Diligent::RefCntAutoPtr<Diligent::ITextureView> new_srv(
        new_array->GetDefaultView(Diligent::TEXTURE_VIEW_SHADER_RESOURCE));
    if (!new_srv)
    {
        return false;
    }

    // 4) 换新纹理/映射（旧 SRB 由 ScenePipeline::bind_texture 重建，顶点缓存由
    //    编排器失效——slice 层序变化时须重打）。
    texture_array_.Release();
    texture_array_srv_.Release();
    texture_array_ = std::move(new_array);
    texture_array_srv_ = std::move(new_srv);
    slice_of_image_.clear();
    for (Diligent::Uint32 i = 0; i < num_images; ++i)
    {
        slice_of_image_[keys[i]] = i;
    }
    white_slice_ = num_images; // 末层全白兜底
    texture_array_ready_ = true;
    images_dirty_ = false;
    return true;
}

float TextureBank::resolve_slice(Geometry& geometry)
{
    const Image* img = base_color_image(geometry);
    if (!img || !img->data || !img->data->data_available())
    {
        return static_cast<float>(white_slice_);
    }
    const void* key = img->data.get();
    auto it = slice_of_image_.find(key);
    if (it != slice_of_image_.end())
    {
        return static_cast<float>(it->second);
    }
    // 运行期新出现的贴图：标记重建，本帧先采白层（不闪错贴图）。
    images_dirty_ = true;
    return static_cast<float>(white_slice_);
}

} // namespace backend
} // namespace pls
