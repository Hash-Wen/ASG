// TextureBank 实现：base / emissive 两个 texture array + slice 映射（见 texture_array.h）。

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
void bilinear_resize_rgba8(const uint8_t* src, uint32_t src_w, uint32_t src_h, uint8_t* dst,
                           uint32_t dst_w, uint32_t dst_h)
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

bool TextureBank::rebuild_bank(const char* name, const std::vector<const void*>& keys, Bank& bank)
{
    // 目标尺寸：所有贴图最大宽高，再向上对齐到 2 的幂（仅全白层时退回 1×1）。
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

    // 为每个 slice 准备初始数据（先全白填充，再对真实贴图缩放覆盖）。
    std::vector<std::vector<std::uint8_t>> slices(num_layers, std::vector<std::uint8_t>(layer_bytes, 255));
    for (Diligent::Uint32 i = 0; i < num_images; ++i)
    {
        const auto* pixel = static_cast<const pls::Data*>(keys[i]);
        bilinear_resize_rgba8(static_cast<const uint8_t*>(pixel->data_pointer()), pixel->width(),
                              pixel->height(), slices[i].data(), target_w, target_h);
    }

    Diligent::TextureDesc td;
    td.Name = name;
    td.Type = Diligent::RESOURCE_DIM_TEX_2D_ARRAY;
    td.Width = target_w;
    td.Height = target_h;
    td.ArraySize = num_layers;
    td.MipLevels = 1; // 无 mip 约定（sampler mipmap 强制组合会采样未初始化 level）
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

    bank.texture.Release();
    bank.srv.Release();
    bank.texture = std::move(new_array);
    bank.srv = std::move(new_srv);
    bank.slice_of_image.clear();
    for (Diligent::Uint32 i = 0; i < num_images; ++i)
    {
        bank.slice_of_image[keys[i]] = i;
    }
    bank.white_slice = num_images; // 末层全白兜底
    bank.ready = true;
    return true;
}

bool TextureBank::rebuild(View& view)
{
    std::vector<const void*> base_keys = collect_base_color_keys(view);
    std::sort(base_keys.begin(), base_keys.end());
    std::vector<const void*> emissive_keys = collect_emissive_keys(view);
    std::sort(emissive_keys.begin(), emissive_keys.end());

    if (!rebuild_bank("SceneTextureArray", base_keys, base_))
    {
        return false;
    }
    if (!rebuild_bank("SceneEmissiveTextureArray", emissive_keys, emissive_))
    {
        return false;
    }
    images_dirty_ = false;
    return true;
}

float TextureBank::resolve_slice(Bank& bank, const Image* image)
{
    if (image == nullptr || !image->data || !image->data->data_available())
    {
        return static_cast<float>(bank.white_slice);
    }
    auto it = bank.slice_of_image.find(image->data.get());
    if (it != bank.slice_of_image.end())
    {
        return static_cast<float>(it->second);
    }
    // 运行期新出现的贴图：标记重建，本帧先采白层（不闪错贴图）。
    images_dirty_ = true;
    return static_cast<float>(bank.white_slice);
}

float TextureBank::resolve_base_slice(Geometry& geometry)
{
    return resolve_slice(base_, base_color_image(geometry));
}

float TextureBank::resolve_emissive_slice(Geometry& geometry)
{
    return resolve_slice(emissive_, emissive_image(geometry));
}

} // namespace backend
} // namespace pls
