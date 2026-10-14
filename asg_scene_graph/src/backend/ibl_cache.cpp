// IblCache 实现（v5 G3）：FX 烘焙 → 三张 IBL 图。设计说明见 ibl_cache.h。

#include "ibl_cache.h"

#include <algorithm>
#include <cstring>
#include <vector>

// DiligentFX：**只在本翻译单元** include（头文件不外泄，见 ibl_cache.h 的 Impl 说明）。
#include <PBR/interface/PBR_Renderer.hpp>

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"

#include <asg/core/array2d.h>
#include <asg/io/logger.h>
#include <asg/maths/vec4.h>
#include <asg/state/image.h>

namespace asg
{
namespace backend
{

namespace
{

// 环境图（等距柱状）尺寸：256×128 已足够承载"天空梯度"这类低频内容
// （prefiltered 最粗 mip 只有 1×1，irradiance 也只有 64²）。
constexpr Diligent::Uint32 k_env_width = 256;
constexpr Diligent::Uint32 k_env_height = 128;

// 三张图的尺寸沿用 FX 默认（`PBR_Renderer::IrradianceCubeDim` / `PrefilteredEnvMapDim`）：
// irradiance 64²（漫反射极低频）、prefiltered 256²（镜面，mip 链 = 9 级）。
constexpr Diligent::Uint32 k_irradiance_dim = 64;

Diligent::float4 lerp4(const float a[3], const float b[3], float t, float alpha)
{
    return Diligent::float4{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t,
                            alpha};
}

} // namespace

struct IblCache::Impl
{
    // FX 的烘焙器。**只用来烘焙**：`InitSignature=false` ⇒ 不建材质签名/PBR 资源，
    // 与我们的 SRB 布局完全无关（见 ibl_cache.h「DiligentFX 的角色」）。
    std::unique_ptr<Diligent::PBR_Renderer> renderer;
};

IblCache::IblCache(Diligent::IRenderDevice* device, Diligent::IDeviceContext* context) :
    device_(device),
    context_(context),
    impl_(std::make_unique<Impl>())
{
}

IblCache::~IblCache() = default;

bool IblCache::ensure_fallbacks()
{
    if (fallback_irradiance_.srv != nullptr)
    {
        return true; // 已建
    }
    if (device_ == nullptr)
    {
        return false;
    }

    const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};

    Diligent::TextureSubResData cube_sub[6];
    for (int i = 0; i < 6; ++i)
    {
        cube_sub[i].pData = black;
        cube_sub[i].Stride = sizeof(black);
    }
    Diligent::TextureData cube_data;
    cube_data.NumSubresources = 6;
    cube_data.pSubResources = cube_sub;

    Diligent::TextureDesc cube_desc;
    cube_desc.Name = "IBL fallback cube (1x1 black)";
    cube_desc.Type = Diligent::RESOURCE_DIM_TEX_CUBE;
    cube_desc.Width = 1;
    cube_desc.Height = 1;
    cube_desc.ArraySize = 6;
    cube_desc.Format = Diligent::TEX_FORMAT_RGBA32_FLOAT;
    cube_desc.BindFlags = Diligent::BIND_SHADER_RESOURCE;
    cube_desc.Usage = Diligent::USAGE_IMMUTABLE;

    device_->CreateTexture(cube_desc, &cube_data, &fallback_irradiance_.texture);
    device_->CreateTexture(cube_desc, &cube_data, &fallback_prefiltered_.texture);

    Diligent::TextureSubResData sub;
    sub.pData = black;
    sub.Stride = sizeof(black);
    Diligent::TextureData data;
    data.NumSubresources = 1;
    data.pSubResources = &sub;

    Diligent::TextureDesc brdf_desc = cube_desc;
    brdf_desc.Name = "IBL fallback BRDF (1x1 black)";
    brdf_desc.Type = Diligent::RESOURCE_DIM_TEX_2D;
    brdf_desc.ArraySize = 1;
    device_->CreateTexture(brdf_desc, &data, &fallback_brdf_.texture);

    if (fallback_irradiance_.texture != nullptr)
    {
        fallback_irradiance_.srv =
            fallback_irradiance_.texture->GetDefaultView(Diligent::TEXTURE_VIEW_SHADER_RESOURCE);
    }
    if (fallback_prefiltered_.texture != nullptr)
    {
        fallback_prefiltered_.srv =
            fallback_prefiltered_.texture->GetDefaultView(Diligent::TEXTURE_VIEW_SHADER_RESOURCE);
    }
    if (fallback_brdf_.texture != nullptr)
    {
        fallback_brdf_.srv = fallback_brdf_.texture->GetDefaultView(Diligent::TEXTURE_VIEW_SHADER_RESOURCE);
    }
    return fallback_irradiance_.srv != nullptr && fallback_prefiltered_.srv != nullptr &&
           fallback_brdf_.srv != nullptr;
}

bool IblCache::create_environment(const Sky& sky, Cached& out)
{
    if (device_ == nullptr)
    {
        last_error_ = "no device";
        return false;
    }

    // CPU 生成等距柱状天空：v=0 天顶 → v=0.5 地平线 → v=1 地面（RGBA32F，线性浮点）。
    // 只做**垂直梯度**（方位向各向同性）是刻意的：这样"上半亮 / 下半暗"可用来验证
    // 烘焙后的方向没搞反，且不会给四端引入任何新的差异源。
    std::vector<float> pixels(static_cast<size_t>(k_env_width) * k_env_height * 4);
    for (Diligent::Uint32 y = 0; y < k_env_height; ++y)
    {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(k_env_height);
        const float t = v * 2.0f - 1.0f; // -1 天顶 → 0 地平线 → +1 地面
        const Diligent::float4 c = (t <= 0.0f) ? lerp4(sky.zenith, sky.horizon, -t, 1.0f)
                                               : lerp4(sky.horizon, sky.ground, t, 1.0f);
        for (Diligent::Uint32 x = 0; x < k_env_width; ++x)
        {
            float* px = pixels.data() + (static_cast<size_t>(y) * k_env_width + x) * 4;
            px[0] = c.x;
            px[1] = c.y;
            px[2] = c.z;
            px[3] = c.w;
        }
    }

    // 源纹理 + **完整 mip 链**（必需，见 create_environment_texture 的说明）。
    return create_environment_texture(pixels.data(), k_env_width, k_env_height,
                                      "IBL environment (procedural sky)", out);
}

bool IblCache::create_environment_from_image(const asg::Image& image, Cached& out)
{
    if (device_ == nullptr)
    {
        last_error_ = "no device";
        return false;
    }

    // float 像素识别用 dynamic_cast（**不看 `Image::format` 数值**，与 TextureCache 的做法一致：
    // 那个 VkFormat 数值只是描述性元数据，本机也无 Vulkan 头可逐字校验）。
    const auto* pixels = dynamic_cast<const asg::Vec4Array2D*>(image.data.get());
    if (pixels == nullptr)
    {
        last_error_ = "environment image is not float (Array2D<vec4>) pixels";
        return false;
    }
    const Diligent::Uint32 width = pixels->width();
    const Diligent::Uint32 height = pixels->height();
    if (width == 0 || height == 0)
    {
        last_error_ = "environment image is empty";
        return false;
    }

    // 源纹理 + **完整 mip 链**（必需，见 create_environment_texture 的说明）。
    // `Vec4<float>` 是 union{value[4]} 且内存连续 ⇒ 可安全按 float* 取（同 Array2D 的 data() 约定）。
    return create_environment_texture(reinterpret_cast<const float*>(pixels->data()), width, height,
                                      "IBL environment (HDR equirect)", out);
}

bool IblCache::create_environment_texture(const float* pixels, Diligent::Uint32 width,
                                          Diligent::Uint32 height, const char* name, Cached& out)
{
    if (device_ == nullptr || pixels == nullptr || width == 0 || height == 0)
    {
        last_error_ = "create_environment_texture: bad args";
        return false;
    }

    // 完整 mip 链（2×2 box，算法与 texture_cache 的 box_filter_rgba8 同构，只是 float 通道）——
    // 为什么必需见头文件（FX 会对源图做 SampleLevel）。
    std::vector<std::vector<float>> levels;
    levels.emplace_back(pixels, pixels + static_cast<size_t>(width) * height * 4);
    Diligent::Uint32 level_w = width;
    Diligent::Uint32 level_h = height;
    while (level_w > 1 || level_h > 1)
    {
        const Diligent::Uint32 next_w = std::max<Diligent::Uint32>(1, level_w / 2);
        const Diligent::Uint32 next_h = std::max<Diligent::Uint32>(1, level_h / 2);
        std::vector<float> next(static_cast<size_t>(next_w) * next_h * 4);
        const std::vector<float>& src = levels.back();
        for (Diligent::Uint32 y = 0; y < next_h; ++y)
        {
            const Diligent::Uint32 y0 = std::min(y * 2, level_h - 1);
            const Diligent::Uint32 y1 = std::min(y * 2 + 1, level_h - 1);
            for (Diligent::Uint32 x = 0; x < next_w; ++x)
            {
                const Diligent::Uint32 x0 = std::min(x * 2, level_w - 1);
                const Diligent::Uint32 x1 = std::min(x * 2 + 1, level_w - 1);
                const float* p00 = src.data() + (static_cast<size_t>(y0) * level_w + x0) * 4;
                const float* p01 = src.data() + (static_cast<size_t>(y0) * level_w + x1) * 4;
                const float* p10 = src.data() + (static_cast<size_t>(y1) * level_w + x0) * 4;
                const float* p11 = src.data() + (static_cast<size_t>(y1) * level_w + x1) * 4;
                float* dst = next.data() + (static_cast<size_t>(y) * next_w + x) * 4;
                for (int c = 0; c < 4; ++c)
                {
                    dst[c] = 0.25f * (p00[c] + p01[c] + p10[c] + p11[c]);
                }
            }
        }
        levels.push_back(std::move(next));
        level_w = next_w;
        level_h = next_h;
    }

    Diligent::TextureDesc desc;
    desc.Name = name;
    desc.Type = Diligent::RESOURCE_DIM_TEX_2D;
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = static_cast<Diligent::Uint32>(levels.size());
    // RGBA32F：HDR 亮度**不 clamp**（太阳附近可达几十上百 —— 这正是 HDR 的意义）。
    desc.Format = Diligent::TEX_FORMAT_RGBA32_FLOAT;
    desc.BindFlags = Diligent::BIND_SHADER_RESOURCE;
    desc.Usage = Diligent::USAGE_IMMUTABLE;

    std::vector<Diligent::TextureSubResData> sub(levels.size());
    Diligent::Uint32 sub_w = width;
    for (size_t i = 0; i < levels.size(); ++i)
    {
        sub[i].pData = levels[i].data();
        // Stride 是**行距**（row pitch）而非元素步长 —— 历史上踩过 Vulkan 断言
        // "stride is too small"（roadmap_v2 §5.7），务必 width × 每像素字节数。
        sub[i].Stride = static_cast<Diligent::Uint64>(sub_w) * 4 * sizeof(float);
        sub_w = std::max<Diligent::Uint32>(1, sub_w / 2);
    }
    Diligent::TextureData data;
    data.NumSubresources = static_cast<Diligent::Uint32>(sub.size());
    data.pSubResources = sub.data();

    device_->CreateTexture(desc, &data, &out.texture);
    if (out.texture == nullptr)
    {
        last_error_ = std::string{"CreateTexture("} + name + ") failed";
        return false;
    }
    out.srv = out.texture->GetDefaultView(Diligent::TEXTURE_VIEW_SHADER_RESOURCE);
    if (out.srv == nullptr)
    {
        last_error_ = std::string{"environment SRV is null ("} + name + ")";
        return false;
    }
    return true;
}

IblCache::BakeResult IblCache::bake_if_changed(const asg::Image* environment_image)
{
    // 变更检测：同一张环境图（含"两次都为空 = 程序天空"）→ 不重烘（每帧调用 = 一次指针比较）。
    if (ever_baked_ && baked_from_.get() == environment_image)
    {
        return BakeResult::Unchanged;
    }

    if (device_ == nullptr || context_ == nullptr)
    {
        last_error_ = "no device/context";
        return BakeResult::Failed;
    }

    // 先备好兜底：任何早退路径下 accessor 都应返回**可绑定**的 SRV（理由见头文件）。
    ensure_fallbacks();

    ever_baked_ = true;
    // v6 V6.3 M2 保活：持强引用（见 ibl_cache.h 注释）——下次变更检测比较的是**有效指针**。
    baked_from_ = environment_image;

    // 幂等：重烘时先释放旧产物（三张图整体替换）。
    irradiance_ = Cached{};
    prefiltered_ = Cached{};
    brdf_ = Cached{};
    prefiltered_mip_count_ = 0;

    // 输入选择：① 显式环境图（HDR 等距柱状）；② 无图 / 像素类型不符 → 程序生成的渐变天空。
    environment_ = Cached{};
    bool env_ready = false;
    if (environment_image != nullptr)
    {
        env_ready = create_environment_from_image(*environment_image, environment_);
        if (!env_ready)
        {
            // "给了图但用不了"（像素不是 float）→ 警告后回退程序天空（**不中断渲染**）。
            asg::warn("[ibl] environment image unusable ({}); falling back to procedural sky",
                      last_error_);
        }
    }
    if (!env_ready && !create_environment(sky_, environment_))
    {
        return BakeResult::Failed;
    }

    // 烘焙器（懒建一次）。CreateInfo 只开 IBL 必需的项，其余全关 → 缩小 shader 组合面、
    // 缩短构建时间。`InitSignature=false` 是"只用它烘焙"的关键（不建材质签名）。
    if (impl_->renderer == nullptr)
    {
        Diligent::PBR_Renderer::CreateInfo ci;
        ci.EnableIBL = true;
        ci.EnableAO = false;
        ci.EnableEmissive = false;
        ci.EnableShadows = false;
        ci.CreateDefaultTextures = false;
        try
        {
            // IRenderStateCache* 传 nullptr：DG 的缓存是可选的（四端实测均未崩，见
            // verification/diligentfx_ibl.md §4）。
            impl_->renderer = std::make_unique<Diligent::PBR_Renderer>(
                device_, nullptr, context_, ci, /*InitSignature=*/false);
        }
        catch (const std::exception& ex)
        {
            last_error_ = std::string{"PBR_Renderer ctor threw: "} + ex.what();
            return BakeResult::Failed;
        }
    }

    // 两张 cube：irradiance（漫反射，项1）+ prefiltered（镜面，项1 + mip 链 = roughness）。
    irradiance_.texture = impl_->renderer->CreateIrradianceCube(context_, "IBL irradiance",
                                                                Diligent::PBR_Renderer::IrradianceCubeFmt,
                                                                k_irradiance_dim);
    prefiltered_.texture = impl_->renderer->CreatePrefilteredEnvMap(
        context_, "IBL prefiltered env", Diligent::PBR_Renderer::PrefilteredEnvMapFmt,
        Diligent::PBR_Renderer::PrefilteredEnvMapDim);
    if (irradiance_.texture == nullptr || prefiltered_.texture == nullptr)
    {
        last_error_ = "cube render target creation failed";
        return BakeResult::Failed;
    }

    // 烘焙：FX 逐面渲染（无 compute / 无 GS / 无 SV_RenderTargetArrayIndex —— 这正是它
    // 四端都能跑的原因，含 GL）。三张图里 BRDF LUT 已在 renderer 构造时产出。
    Diligent::PBR_Renderer::PrecomputeCubemapsAttribs attribs;
    attribs.pEnvironmentMapSRV = environment_.srv;
    attribs.pIrradianceCube = irradiance_.texture;
    attribs.pPrefilteredEnvMap = prefiltered_.texture;
    try
    {
        impl_->renderer->PrecomputeCubemaps(context_, attribs);
    }
    catch (const std::exception& ex)
    {
        last_error_ = std::string{"PrecomputeCubemaps threw: "} + ex.what();
        return BakeResult::Failed;
    }
    context_->WaitForIdle(); // 烘焙是一次性启动开销，这里求确定性，不求吞吐

    irradiance_.srv = irradiance_.texture->GetDefaultView(Diligent::TEXTURE_VIEW_SHADER_RESOURCE);
    prefiltered_.srv = prefiltered_.texture->GetDefaultView(Diligent::TEXTURE_VIEW_SHADER_RESOURCE);
    if (irradiance_.srv == nullptr || prefiltered_.srv == nullptr)
    {
        last_error_ = "cube SRV is null";
        return BakeResult::Failed;
    }

    // BRDF LUT 由 FX 持有：把它的 SRV 一并取来（**只取视图**，纹理生命周期仍归 renderer，
    // 故这里不放进 Cached::texture —— 避免我们持有一个"渲染器内部对象"的强引用）。
    if (impl_->renderer != nullptr)
    {
        brdf_.srv = impl_->renderer->GetPreintegratedGGX_SRV();
    }

    prefiltered_mip_count_ = prefiltered_.texture->GetDesc().MipLevels;

    // 契约常量漂移检查：shader 侧用**编译期常量**（`ASG_IBL_PREFILTERED_MIP_LEVELS`）做
    // "粗糙度 → mip"映射，两边必须相等。不等时**四端会一致地错**（画面整体偏镜面或偏糊），
    // 对拍发现不了 ⇒ 只能靠这里报警。改 FX 的预过滤尺寸时务必同步这两个常量。
    if (prefiltered_mip_count_ != k_ibl_prefiltered_mip_levels)
    {
        asg::warn("[ibl] prefiltered mip count {} != shader constant {} — sync "
                  "ASG_IBL_PREFILTERED_MIP_LEVELS (asg_ibl.hlsli) with ibl_cache.h",
                  prefiltered_mip_count_, k_ibl_prefiltered_mip_levels);
    }
    return BakeResult::Baked;
}

} // namespace backend
} // namespace asg
