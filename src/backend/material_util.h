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

// 返回某几何的主色系数（E3-b）：material 有效取 base_color_factor；无 material（旧
// 隐式材质/纯几何）为白 1，保证不改变既有行为。
// 消费方式（attribute 路线，DG GL 无法按 draw 改 uniform）：GeometryCache 打包时把
// factor.rgb 乘进每顶点的 color 属性——per-geometry 常量按顶点冗余表达，四后端一致。
inline pls::vec4 base_color_factor(const Geometry& geometry)
{
    return geometry.material ? geometry.material->base_color_factor : pls::vec4{1.0f, 1.0f, 1.0f, 1.0f};
}

} // namespace backend
} // namespace pls
