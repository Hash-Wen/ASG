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

// 返回某几何的自发光贴图（v4 F.2）：仅 material 显式挂载时有值，无则 nullptr。
inline const Image* emissive_image(const Geometry& geometry)
{
    return geometry.material ? geometry.material->emissive_image.get() : nullptr;
}

// 返回某几何的自发光系数（v4 F.2）：无 material 时为黑 0（不自发光，保持既有画面）。
inline pls::vec4 emissive_factor(const Geometry& geometry)
{
    return geometry.material ? geometry.material->emissive_factor : pls::vec4{0.0f, 0.0f, 0.0f, 1.0f};
}

// 返回某几何的用户自定义 shader 参数（v4 F.4 收尾验证实例）：无 material 时为恒等 (1,1,1,1)。
// 消费：现代端写进 per-draw 槽、GL 端折进顶点（见 draw_item.h / geometry_cache.cpp）——
// 两条路径共用本函数，勿各写一份解析（双轨漂移）。
inline pls::vec4 shader_params(const Geometry& geometry)
{
    return geometry.material ? geometry.material->shader_params : pls::vec4{1.0f, 1.0f, 1.0f, 1.0f};
}

// 返回某几何是否**双面渲染**（v4 收官欠账；承接 glTF `material.doubleSided`）。
//   - 无 material（旧隐式材质 / 纯几何）→ **true（双面）**：保持既有行为（此前 CullMode 恒为 NONE），
//     避免"无材质几何突然消失"；这是**安全默认**，不是 glTF 语义（glTF 的默认在 material 里）；
//   - 有 material → 取字段（默认 false，与 glTF 规范默认一致）。
// ⚠️ 消费方式 = **PSO 状态**（`RasterizerDesc.CullMode`），**不是** per-draw 数据 —— 两条路径各按
//    (shader, double_sided) 缓存两份 PSO，见 modern_pipeline / scene_pipeline。两条路径共用本函数，
//    勿各写一份解析（双轨漂移）。
inline bool double_sided(const Geometry& geometry)
{
    return geometry.material ? geometry.material->double_sided : true;
}

// 返回某几何指定的自定义着色程序文件名（v4 F.4b-2，T2a）：**空串 = 使用 PLS 内置材质**。
// 消费方（ModernPath）按该名加载用户 PS 并建立独立 PSO/SRB；GL 端不支持（GlCompatPath 显式拒绝）。
inline const std::string& shader_name(const Geometry& geometry)
{
    static const std::string empty;
    if (geometry.material && !geometry.material->shader.empty())
    {
        return geometry.material->shader;
    }
    return empty;
}

} // namespace backend
} // namespace pls
