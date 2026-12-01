#pragma once

// backend 私有共享：Geometry 材质解析辅助（E.3）。
//
// 决策 D3：Material 显式挂 Geometry.material；为空时回退旧 image/sampler 字段。
// 渲染用贴图统一取「material 有效 ? material->base_color_image : geometry.image」，
// 保证 TextureBank（collect/resolve）与 GeometryCache（打包 image_key）解析一致。

#include <asg/nodes/geometry.h>
#include <asg/state/image.h>
#include <asg/state/material.h>
#include <asg/state/sampler.h> // address_mode()：材质采样器的寻址模式（v5 G3 收尾）

namespace asg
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
inline asg::vec4 base_color_factor(const Geometry& geometry)
{
    return geometry.material ? geometry.material->base_color_factor : asg::vec4{1.0f, 1.0f, 1.0f, 1.0f};
}

// 返回某几何的自发光贴图（v4 F.2）：仅 material 显式挂载时有值，无则 nullptr。
inline const Image* emissive_image(const Geometry& geometry)
{
    return geometry.material ? geometry.material->emissive_image.get() : nullptr;
}

// 返回某几何的自发光系数（v4 F.2）：无 material 时为黑 0（不自发光，保持既有画面）。
//
// ⚠️ **已含强度**（v6 批次 2 步骤 1：glTF 2.1 `KHR_materials_emissive_strength`）：在**这里**把
//    `emissive_strength` 乘进 rgb —— 本函数是两条路径**唯一的自发光取值口**（现代端
//    `draw_item.h::fill_draw_item`、GL 端 `geometry_cache.cpp` 折入 ATTRIB6 都调它）⇒ 折在这里
//    = 两条路径同时生效，而 shader / 顶点布局 / per-draw 槽位 / 缓存键**一行都不用改**
//    （GL 端每多折一个 float 要 +4 B/顶点，能省则省）。`Material` 数据仍**分开存**两个字段
//    （glTF 落盘需要），见 `material.h` 的字段注释。
inline asg::vec4 emissive_factor(const Geometry& geometry)
{
    if (geometry.material == nullptr)
    {
        return asg::vec4{0.0f, 0.0f, 0.0f, 1.0f};
    }
    const asg::vec4 factor = geometry.material->emissive_factor;
    const float strength = geometry.material->emissive_strength;
    return asg::vec4{factor.x * strength, factor.y * strength, factor.z * strength, factor.w};
}

// 返回某几何的金属度系数（v5 G2 PBR）：无 material 时为 **0.0（电介质，安全默认）**。
// 消费：现代端随 per-draw 槽送达 PS；GL 端折进顶点属性（见 draw_item.h / geometry_cache.cpp）——
// 两条路径共用本函数，勿各写一份解析（双轨漂移）。
inline float metallic_factor(const Geometry& geometry)
{
    return geometry.material ? geometry.material->metallic_factor : 0.0f;
}

// 返回某几何的粗糙度系数（v5 G2 PBR）：无 material 时为 glTF 规范默认 **1.0**。
inline float roughness_factor(const Geometry& geometry)
{
    return geometry.material ? geometry.material->roughness_factor : 1.0f;
}

// 返回某几何的金属度-粗糙度贴图（**G = roughness，B = metallic**）：无 material/无贴图 → nullptr。
// ⚠️ 与 base_color / emissive 贴图**不是同一条通道**：该贴图按材质独立绑定（现代端）
//    或占用 texture array 的独立 slice（GL 端），见 texture_cache / texture_array。
inline const Image* metallic_roughness_image(const Geometry& geometry)
{
    return geometry.material ? geometry.material->metallic_roughness_image.get() : nullptr;
}

// 返回某几何的遮蔽贴图（v6 批次 3 步 1；glTF `occlusionTexture`，**R 通道**为遮蔽因子）：
// 无 material / 无贴图 → nullptr（消费方兜底白纹理 ⇒ 采样 .r = 1 ⇒ 不遮蔽）。
// ⚠️ 该贴图是**线性数据**（非颜色）⇒ 现代端 `ensure_srv_linear`、GL 端独立 UNORM array
//    （与 MR 同款，不能与 base / emissive 的 sRGB array 合并）。
inline const Image* occlusion_image(const Geometry& geometry)
{
    return geometry.material ? geometry.material->occlusion_image.get() : nullptr;
}

// 返回某几何的遮蔽**强度**（v6 批次 3 步 1；glTF `occlusionTexture.strength`，规范默认 1.0）：
// 无 material → 1.0（= 不改变遮蔽项 ⇒ 与"没有 AO"等效）。
// 消费：现代端写进 per-draw 槽的 `g_surface.x`（经 AsgPSInput 传给 PS）；GL 端折进顶点（GL 侧）。
// **两条路径共用本函数**，勿各写一份（双轨漂移）。
inline float occlusion_factor(const Geometry& geometry)
{
    return geometry.material ? geometry.material->occlusion_strength : 1.0f;
}

// 返回某几何的法线贴图（v6 批次 3 步 2；glTF `normalTexture`，**切线空间**扰动法线，`2·rgb − 1`）：
// 无 material / 无贴图 → nullptr。
// ⚠️ 该贴图是**线性数据**（非颜色）⇒ 现代端 `ensure_srv_linear`、GL 端独立 UNORM array
//    （与 MR / 遮蔽同款；按 sRGB 采会误解码扰动方向）。
inline const Image* normal_image(const Geometry& geometry)
{
    return geometry.material ? geometry.material->normal_image.get() : nullptr;
}

// 返回某几何的**清漆层强度**贴图（v8 ②c；glTF `clearcoatTexture`，**R 通道**）：
// 无 material / 无贴图 → nullptr（消费方兜底白纹理 ⇒ 采样 .r = 1 ⇒ 强度 = factor）。
// ⚠️ 线性数据（非颜色）⇒ 现代端 `ensure_srv_linear` / `find_srv_linear`。
inline const Image* clearcoat_image(const Geometry& geometry)
{
    return geometry.material ? geometry.material->clearcoat_image.get() : nullptr;
}

// 返回某几何的**清漆层粗糙度**贴图（v8 ②c-2；glTF `clearcoatRoughnessTexture`，**G 通道**）：
// 无 material / 无贴图 → nullptr（消费方兜底白纹理 ⇒ 采样 .g = 1 ⇒ 粗糙度 = factor）。
// ⚠️ 线性数据（非颜色）⇒ 现代端 `ensure_srv_linear` / `find_srv_linear`。
inline const Image* clearcoat_roughness_image(const Geometry& geometry)
{
    return geometry.material ? geometry.material->clearcoat_roughness_image.get() : nullptr;
}

// 返回某几何的 specular **强度**贴图（v8 ②c-3；glTF `specularTexture`，**A 通道**）：
// 无 material / 无贴图 → nullptr（兜底白纹理 ⇒ .a = 1 ⇒ 强度 = factor）。线性数据。
inline const Image* specular_image(const Geometry& geometry)
{
    return geometry.material ? geometry.material->specular_image.get() : nullptr;
}

// 返回某几何的 specular **颜色**贴图（v8 ②c-4；glTF `specularColorTexture`，**RGB**）：
// 无 material / 无贴图 → nullptr（兜底白纹理 ⇒ .rgb = 1 ⇒ 颜色 = factor）。
// ⚠️ 这张是**颜色**数据 ⇒ 走 `ensure_srv` / `find_srv`（sRGB 解码），与上面几张线性贴图不同。
inline const Image* specular_color_image(const Geometry& geometry)
{
    return geometry.material ? geometry.material->specular_color_image.get() : nullptr;
}

// 返回某几何的**清漆层法线**贴图（v8 ②c-5；glTF `clearcoatNormalTexture`）：
// 无 material / 无贴图 → nullptr。线性数据（切线空间法线）。
inline const Image* clearcoat_normal_image(const Geometry& geometry)
{
    return geometry.material ? geometry.material->clearcoat_normal_image.get() : nullptr;
}

// 返回清漆层法线的**有效强度**（`clearcoatNormalTexture.scale`，规范默认 1.0）：
//   = (material 存在 且 **有**清漆法线贴图) ? `clearcoat_normal_scale` : **0.0f**
// 与 `effective_normal_scale` 同一手法：无贴图 ⇒ 0 ⇒ `asg_normal_map` 首行短路 ⇒ 逐位不变。
inline float effective_clearcoat_normal_scale(const Geometry& geometry)
{
    if (geometry.material && geometry.material->clearcoat_normal_image)
    {
        // ⚠️ glTF `clearcoatNormalTexture.scale` **暂未读入**（`Material` 没有该字段）⇒ 用**规范默认 1.0**。
        //    要支持非 1 值需给 `Material` 加字段并同步 5 处（copy / serialize / deserialize / compare /
        //    `gltf_read`），属独立小任务；先按默认值走通链路（`0`/`1` 已覆盖"无贴图/有贴图"两种语义）。
        return 1.0f;
    }
    return 0.0f;
}

// 返回某几何的**有效法线强度**（v6 批次 3 步 2，对齐 glTF `normalTexture.scale`，规范默认 1.0）：
//   = (material 存在 且 **有**法线贴图) ? `normal_scale` : **0.0f**
//
// 为什么是「有效值」而不是原字段（本档**零扰动**的支点，同 `effective_alpha_cutoff` 的手法）：
//   - 无法线贴图（或无 material）⇒ **0.0f** ⇒ shader 对切线空间扰动的 xy 乘 0 ⇒
//     `normalize(T*0 + B*0 + N*1)` == `normalize(N)` == 原 `nrm`（构造性 ⇒ 逐位不变）；
//   - 有贴图 ⇒ 取 `normal_scale`（**负值合法**：等价翻转扰动方向，规范对该键无下限）。
// 消费方：现代端写进 per-draw 槽的 `g_surface.y`；GL 端折进顶点（ATTRIB12.y）。
// **两条路径共用本函数**，勿各写一份（双轨漂移）。
inline float effective_normal_scale(const Geometry& geometry)
{
    if (geometry.material && geometry.material->normal_image)
    {
        return geometry.material->normal_scale;
    }
    return 0.0f;
}

// 返回某几何的用户自定义 shader 参数（v4 F.4 收尾验证实例）：无 material 时为恒等 (1,1,1,1)。
// 消费：现代端写进 per-draw 槽、GL 端折进顶点（见 draw_item.h / geometry_cache.cpp）——
// 两条路径共用本函数，勿各写一份解析（双轨漂移）。
inline asg::vec4 shader_params(const Geometry& geometry)
{
    return geometry.material ? geometry.material->shader_params : asg::vec4{1.0f, 1.0f, 1.0f, 1.0f};
}

// 返回某几何的**有效 alpha 裁剪阈值**（v6 批次 1「半透明 · MASK 档」，对齐 glTF
// `alphaMode = MASK` + `alphaCutoff`）：
//   = (material 存在 且 `alpha_mode == AlphaMode::Mask`) ? `alpha_cutoff` : **0.0f**
//
// 为什么是「有效值」而不是原字段（这是本档**零扰动**的支点）：
//   - 非 MASK 材质（Opaque / Blend / 无材质）⇒ 0.0f ⇒ shader 里 `clip(alpha - 0.0f)`
//     **永不触发**（alpha ≥ 0）⇒「既有不透明场景逐位不变」是**构造性**保证，不靠"记得别开"；
//   - MASK 材质 ⇒ 取 `alpha_cutoff`（glTF 默认 0.5）⇒ 二值裁剪。
// 消费方：现代端写进 per-draw 槽的 `g_alpha.x`（record.hlsl 的 VS 经 AsgPSInput 传给 PS）；
// GL 端折进顶点（ATTRIB10.x）。**两条路径共用本函数**，勿各写一份（双轨漂移）。
inline float effective_alpha_cutoff(const Geometry& geometry)
{
    if (geometry.material && geometry.material->alpha_mode == AlphaMode::Mask)
    {
        return geometry.material->alpha_cutoff;
    }
    return 0.0f;
}

// 该几何是否走 **BLEND 档**（v6 批次 1 步骤 2；glTF `alphaMode = BLEND`）。
//
// BLEND 与 MASK 互斥：`BLEND` **不裁剪**（阈值保持 0，见上），改为「PS 输出真 alpha + PSO 开混合
// + 进透明队列（远→近排序）」。这是**渲染路径的分叉开关**，故取布尔而非数值：
//   - `true`  ⇒ 该 draw 用 transparent PSO（BlendEnable + 深度写关）并被排到透明队列；
//   - `false` ⇒ OPAQUE / MASK 一律按既有不透明路径提交 ⇒ **既有场景逐位不变**。
// ⚠️ 判定必须**只看材质**（不看 `base_color_factor.a < 1`）：OBJ/FBX 的 opacity < 1 不等于 glTF
//    的 BLEND（口径见 `alpha_blending.md` §5 A3），混用会把"带 alpha 系数的不透明材质"误判成透明。
inline bool uses_alpha_blend(const Geometry& geometry)
{
    return geometry.material != nullptr && geometry.material->alpha_mode == AlphaMode::Blend;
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

// 返回某几何的纹理**寻址模式**（材质级常量；v5 G3 收尾 2026-09-15）。
//   - 无 material / 无 sampler → **ClampToEdge**：与后端默认采样器 `default_sampler_desc()`
//     （sampler_util.h：linear + clamp + 三线性 mip）**取值一致**，两条路径必须同源；
//   - 有 sampler → 取 `address_mode_u`。
//
// ⚠️ 为什么必须成为 GL 的 **PSO 变体维度**（与 double_sided 同一套路，见 scene_pipeline）：
//     DG GL 的 combined 模式下采样器**烤在 PSO 里**、不按 draw 重放 ⇒ 材质带 Repeat 时无法按
//     draw 切。若拿 CLAMP 顶替 Repeat，**UV 超出 [0,1] 的材质会被采成"边沿那一个纹素"**：
//     2026-09-15 实测 female02 头发（UV 达 110，平铺贴图）在 GL 端整片发黑，现代三端正常
//     （`[cross-impl] vk vs gl` 六视角全部 FAIL，maxblob 1222~3884；把材质阵列采样器切 WRAP 后
//     六视角全 PASS、over(8) → 0.0000%）。**门禁原本抓不到**：所有门禁用例的 UV 都在 [0,1] 内，
//     那里 CLAMP ≡ REPEAT 恒等 —— 结构性盲区。
//
// ⚠️ 三轴不同（U/V/W 各异）是罕见情形：GL 侧只能烤**一个**三轴同值的采样器，故按 U 轴取；
//    现代端按材质三轴各绑（不受影响）。该限制记在 docs/troubleshooting/gl_backend.md。
inline asg::AddressMode address_mode(const Geometry& geometry) noexcept
{
    const asg::Sampler* sampler = geometry.material ? geometry.material->sampler.get() : nullptr;
    return sampler != nullptr ? sampler->address_mode_u : asg::AddressMode::ClampToEdge;
}

// 返回某几何指定的自定义着色程序文件名（v4 F.4b-2，T2a）：**空串 = 使用 asg 内置材质**。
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
} // namespace asg
