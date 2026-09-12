#pragma once

// backend 私有共享（v4 F.2b）：pls::Sampler（state 纯数据）→ Diligent::SamplerDesc。
//
// pls::Sampler 的枚举值对齐 Vk 数值（见 state/sampler.h），此处 1:1 映射到 DG 枚举。
// 现代端把采样器作为 per-material SRB 的变量绑定（DG 允许按 draw 切换 sampler）；
// GL 兼容路径仍用 PSO 内烘焙的 immutable 采样器（DG GL 不按 draw 重放绑定状态）。
// 空 Sampler → 默认 linear + clamp + 三线性 mip（与 GL 路径的 immutable 采样器口径一致）。

#include <pls/state/sampler.h>

#include "Graphics/GraphicsEngine/interface/GraphicsTypes.h"

namespace pls
{
namespace backend
{

inline Diligent::FILTER_TYPE to_dg_filter(pls::Filter filter)
{
    // DG 的枚举名是 FILTER_TYPE_POINT（对应 Vk 的 VK_FILTER_NEAREST）。
    return filter == pls::Filter::Nearest ? Diligent::FILTER_TYPE_POINT : Diligent::FILTER_TYPE_LINEAR;
}

inline Diligent::TEXTURE_ADDRESS_MODE to_dg_address(pls::AddressMode mode)
{
    switch (mode)
    {
        case pls::AddressMode::Repeat: return Diligent::TEXTURE_ADDRESS_WRAP;
        case pls::AddressMode::MirrorRepeat: return Diligent::TEXTURE_ADDRESS_MIRROR;
        case pls::AddressMode::ClampToEdge: return Diligent::TEXTURE_ADDRESS_CLAMP;
    }
    return Diligent::TEXTURE_ADDRESS_CLAMP;
}

// 默认采样器（无 Material.sampler 时）：linear + clamp + 三线性 mip。
inline Diligent::SamplerDesc default_sampler_desc()
{
    Diligent::SamplerDesc desc;
    desc.MinFilter = Diligent::FILTER_TYPE_LINEAR;
    desc.MagFilter = Diligent::FILTER_TYPE_LINEAR;
    desc.MipFilter = Diligent::FILTER_TYPE_LINEAR;
    desc.AddressU = Diligent::TEXTURE_ADDRESS_CLAMP;
    desc.AddressV = Diligent::TEXTURE_ADDRESS_CLAMP;
    desc.AddressW = Diligent::TEXTURE_ADDRESS_CLAMP;
    return desc;
}

// pls::Sampler → DG SamplerDesc（MipFilter 跟随 min_filter；max_anisotropy > 0 即启用各向异性）。
inline Diligent::SamplerDesc make_sampler_desc(const pls::Sampler* sampler)
{
    if (sampler == nullptr)
    {
        return default_sampler_desc();
    }
    Diligent::SamplerDesc desc;
    desc.MinFilter = to_dg_filter(sampler->min_filter);
    desc.MagFilter = to_dg_filter(sampler->mag_filter);
    desc.MipFilter = desc.MinFilter;
    desc.AddressU = to_dg_address(sampler->address_mode_u);
    desc.AddressV = to_dg_address(sampler->address_mode_v);
    desc.AddressW = to_dg_address(sampler->address_mode_w);
    if (sampler->max_anisotropy > 0.0f)
    {
        desc.MaxAnisotropy = static_cast<Diligent::Uint32>(sampler->max_anisotropy);
    }
    return desc;
}

} // namespace backend
} // namespace pls
