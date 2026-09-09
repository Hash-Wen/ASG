#pragma once

// backend 私有共享：Geometry 材质解析辅助（E.3）。
//
// 决策 D3：Material 显式挂 Geometry.material；为空时回退旧 image/sampler 字段。
// 渲染用贴图统一取「material 有效 ? material->base_color_image : geometry.image」，
// 保证 TextureBank（collect/resolve）与 GeometryCache（打包 image_key）解析一致。

#include <pls/nodes/geometry.h>
#include <pls/state/image.h>
#include <pls/state/material.h>

namespace pls
{
namespace backend
{

// 返回某几何应采样的主色贴图（nullptr = 无贴图 → 白层兜底）。
inline const Image* base_color_image(const Geometry& geometry)
{
    if (geometry.material && geometry.material->base_color_image)
    {
        return geometry.material->base_color_image.get();
    }
    return geometry.image.get(); // 旧隐式材质兼容（C4 image 字段）
}

} // namespace backend
} // namespace pls
