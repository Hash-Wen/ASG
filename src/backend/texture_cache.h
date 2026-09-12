#pragma once

// backend 私有组件（v4 F.2b 现代端）：per-image 独立纹理 + CPU 生成的 mip 链。
//
// 与 TextureBank（GL 兼容路径：单 Texture2DArray + 顶点 slice）相对：现代端为每张贴图建一张
// 独立 ITexture（`TEX_FORMAT_RGBA8_UNORM_SRGB`，含 mip 链），由 per-material SRB 直接绑定
//（现代端支持按 draw 切换绑定；GL 不重放绑定故走 array + slice 折入）。无贴图几何统一用
// 共享的 1×1 白纹理兜底。
//
// mip 用 **CPU box filter** 生成（不用 DG GenerateMips）：四端算法一致、对拍可控，
// 且不要求纹理带 RENDER_TARGET 绑定。
//
// 解耦：本组件只产纹理与 SRV，不认识材质/SRB（绑定由 ModernPipeline/ModernPath 负责）。

#include <map>

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/Texture.h"
#include "Graphics/GraphicsEngine/interface/TextureView.h"

namespace pls
{

class Image;

namespace backend
{

class TextureCache
{
public:
    // device：DG 渲染设备观察指针（生命周期归 RenderEngine）。
    explicit TextureCache(Diligent::IRenderDevice* device);
    ~TextureCache();
    TextureCache(const TextureCache&) = delete;
    TextureCache& operator=(const TextureCache&) = delete;

    // 取 image 的 SRV（含 mip；按 Image 指针缓存）。image 为空 / 无数据 / 非 RGBA8 /
    // 创建失败 → 返回白纹理 SRV（调用方无需再判空）。
    Diligent::ITextureView* ensure_srv(const pls::Image* image);

    // 共享 1×1 白纹理 SRV（无贴图几何兜底；sRGB 白 = 采样返回 1.0）。
    Diligent::ITextureView* white_srv();

private:
    struct Cached
    {
        Diligent::RefCntAutoPtr<Diligent::ITexture> texture;
        Diligent::RefCntAutoPtr<Diligent::ITextureView> srv;
    };

    // 创建含 mip 链的独立纹理（CPU box filter；失败返回 false）。
    bool create_texture(const pls::Image& image, Cached& out);

    Diligent::IRenderDevice* device_ = nullptr;
    // key = Image 对象指针（贴图数据生命周期由场景持有）。
    std::map<const void*, Cached> cache_;
    Cached white_;
};

} // namespace backend
} // namespace pls
