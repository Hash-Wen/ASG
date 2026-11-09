#pragma once

// ---------------------------------------------------------------------------
// 材质纯数据（roadmap_v3 E.3，对齐 VSG vsg/state/Material 语义切片）：
//   主色贴图 + 采样器 + 着色参数，显式挂 Geometry.material（决策 D3：不引入
//   StateGroup/状态栈，obj/glTF 材质均 per-mesh）。纯数据对象，资源/绑定在
//   backend 域按需消费。
// 裁剪项：vsg 的 Material 层级（PBRMaterial/PhysicalMaterial…）、Vulkan 资源字段
// 一律不引入；当前承载 diffuse（base_color）/ emissive（v4 F.2）/**PBR metallicRoughness
// （v5 G2）** 语义与通用着色参数槽。PBR 参数走 glTF 2.0 `pbrMetallicRoughness` 约定。
// ---------------------------------------------------------------------------

#include <asg/core/asset.h>
#include <asg/core/copy_op.h>
#include <asg/maths/vec2.h>
#include <asg/maths/vec3.h>
#include <asg/maths/vec4.h>
#include <asg/state/image.h>
#include <asg/state/sampler.h>

#include <cstdint>
#include <string>

namespace asg
{

// `KHR_texture_transform`（2026-10-13，P2 素材库兼容性审计后补）：**挂在 textureInfo 上**的
// UV 变换 —— `uv' = offset + (rotation 矩阵 · (scale × uv))`。
//
// ⚠️ 为什么是"每个贴图通道各一份"（而不是材质一个）：规范把该扩展挂在 **textureInfo**
//    （`baseColorTexture` / `normalTexture` / …）上 ⇒ 同一材质的各张贴图可以有**不同的**变换，
//    甚至可以指向不同的 `texCoord` 集。字段按通道平铺，不做聚合。
// ⚠️ 规范默认全恒等（`offset` = (0,0) / `rotation` = 0 / `scale` = (1,1) / `texCoord` = 0）
//    ⇒ 缺扩展时"不改变既有画面"是构造性的。
// ⚠️ 本引擎的 `Geometry` 只有**一套** `tex_coord_array`，而 shader 里所有贴图共用同一个 `uv`
//    ⇒ "各通道不同变换 / 不同 texCoord 集"这类资产**无法完整表达**（架构性限制，非本档引入；
//    详见 docs/decisions/decisions.md 的 P2 条目）。本结构先把数据无损读进来。
struct TextureTransform
{
    vec2 offset{0.0f, 0.0f};
    float rotation = 0.0f; // 弧度（glTF 规范围绕 U 轴逆时针）
    vec2 scale{1.0f, 1.0f};
    std::uint32_t tex_coord = 0u; // 0 = TEXCOORD_0，1 = TEXCOORD_1 …

    bool is_identity() const noexcept
    {
        return offset.x == 0.0f && offset.y == 0.0f && rotation == 0.0f && scale.x == 1.0f && scale.y == 1.0f
               && tex_coord == 0u;
    }
};

// 半透明模式（glTF `material.alphaMode`；v6 批次 1「半透明 · MASK 档」）。
// 值**对齐 glTF 枚举**（OPAQUE=0 / MASK=1 / BLEND=2）⇒ 文件与内存一一对应，无需映射表：
//   - `Opaque`（**规范默认**）：alpha 一律忽略（与 v6 之前的行为完全一致）；
//   - `Mask`：**二值裁剪**——alpha < `alpha_cutoff` 的片元丢弃（"硬边"：树叶 / 栅栏 / 发丝卡片）；
//   - `Blend`：混合（半透明）。⚠️ **本期为数据承载、渲染按 `Opaque` 处理**（混合 + 透明队列排序
//     是 `planning/alpha_blending.md` 的**步骤 2**，尚未实施）—— 目的是让 glTF 往返**不丢信息**，
//     待做项已登记在 `CHANGELOG`/`decisions/backlog.md` P1-4。
enum class AlphaMode : std::uint8_t
{
    Opaque = 0,
    Mask = 1,
    Blend = 2,
};

// 基类为 `Asset`（D93）：材质是 glTF **实体**（`materials[]`，有自己的 `extras`）
// ⇒ 需要携带元数据。同类还有 `Image`（→ `images[]`/`textures[]`）与 `Sampler`。
class ASG_API Material : public Inherit<Asset, Material>
{
public:
    // 主色贴图（base color/diffuse）。空 = 无贴图，用 base_color_factor 纯色。
    ref_ptr<Image> base_color_image;
    // 采样器（暂单采样器，决策 D-8 首期统一；空 = backend 用默认线性采样）。
    ref_ptr<Sampler> sampler;
    // 主色系数（颜色语义：r/g/b/a）。无贴图时即纯色；有贴图时与采样结果相乘。
    vec4 base_color_factor{1.0f, 1.0f, 1.0f, 1.0f};
    // 自发光贴图（v4 F.2，对齐 glTF emissiveTexture）。空 = 无贴图，仅用 emissive_factor。
    ref_ptr<Image> emissive_image;
    // 自发光系数（rgb 为辐照；a 保留为 1）。默认 0 = 不自发光（不改变既有画面）。
    vec4 emissive_factor{0.0f, 0.0f, 0.0f, 1.0f};
    // **自发光强度**（glTF 2.1 扩展 `KHR_materials_emissive_strength` 的 `emissiveStrength`，
    // **规范默认 1.0**；最终自发光 = 贴图 × `emissive_factor.rgb` × 本值，见规范）。
    //
    // ⚠️ **为什么单独存一个标量、而不是直接乘进 `emissive_factor`**：① glTF 落盘要求**两个
    //    字段分开**（`emissiveFactor` 是核心键、强度是扩展键）⇒ 合并后无法无损写出；
    //    ② 与 `metallic_factor` / `roughness_factor` 同款（系数与倍率分离），语义可读。
    // ⚠️ **渲染层不单独接这个标量**：在 `backend/material_util.h::emissive_factor()` 里
    //    **CPU 侧折进系数** ⇒ 两条路径（现代端 per-draw 槽 / GL 顶点折入）都走同一个取值口，
    //    shader / 顶点布局 / 槽位 / 缓存键**全部零改动**（GL 端每多折一个 float = +4 B/顶点）。
    float emissive_strength = 1.0f;
    // ---- PBR（v5 G2：glTF `pbrMetallicRoughness`）----------------------------
    // 金属度系数（glTF `metallicFactor`）。0 = 全电介质，1 = 完全金属。
    //
    // **默认 0.0（电介质）**—— 本类默认值只服务「**该资产完全没有 PBR 信息**」这种情形
    //（程序化材质 / 非 glTF 来源：只有 Kd/Ks/Ns，没有金属度概念）⇒ 只能当电介质。
    //
    // ⚠️ **glTF 规范里 `metallicFactor` 缺省是 1.0**，与本类默认值**不同** ⇒ 按规范落 1.0 是
    //    **glTF 读取口**（`src/io/gltf_read.cpp`）的职责，**不是**本类默认值的职责。
    //    （v5 G3 曾以为"数据桥会替 glTF 补上 1.0"；`C64` 桥整体摘除后该前提失效，原生
    //     `GltfReaderWriter` 直接把本类默认 0.0 读了进去 ⇒ 凡**省略该键**的资产
    //     （MetalRoughSpheres / DamagedHelmet …）全变电介质、金属的镜面响应整条消失。
    //     已在 gltf_read.cpp 按规范显式落默认值修掉 —— 不要再把该职责挪回本类默认值。）
    float metallic_factor = 0.0f;
    // 粗糙度系数（glTF `roughnessFactor`，规范默认 1.0 = 完全粗糙）。与 glTF 一致，不偏离。
    float roughness_factor = 1.0f;
    // 金属度-粗糙度贴图（glTF `metallicRoughnessTexture`）：**G = roughness，B = metallic**，
    // 与上面两个 factor **相乘**。空 = 无贴图（仅用 factor）。
    ref_ptr<Image> metallic_roughness_image;
    // 遮蔽贴图（glTF `occlusionTexture`，**R 通道**为遮蔽因子；空 = 无遮蔽）。
    // 消费方式：PS 把**环境 / 间接光项**乘 `mix(1, tex.r, occlusion_strength)`（直接光不乘）——
    // 取值口 = `material_util.h::occlusion_factor()`，两条路径共用（勿各写一份）。
    ref_ptr<Image> occlusion_image;
    // 遮蔽强度（glTF `occlusionTexture.strength`，**规范默认 1.0**）：1.0 = 按贴图原值，
    // 0.0 = 完全无视遮蔽。与 `occlusion_image` 一起决定环境项的衰减。
    float occlusion_strength = 1.0f;
    // 法线贴图（glTF `normalTexture`）：**切线空间**、RGB = 扰动法线（`[0,1]` ⇒ `2·rgb − 1`），
    // 空 = 无贴图（用几何法线）。切线空间约定 = glTF 规范（**+Y 向上**，OpenGL 风格；与 DirectX
    // 的 "绿通道反" 需消费方自行处理，asg 不翻转数据）。
    // 消费方式（v6 批次 3 步 2）：PS 用**屏幕导数**推 TBN（`B` 路线，零顶点带宽；见
    // `docs/planning/normal_ao.md` §3），再把几何法线换成 TBN 空间里的扰动法线。
    // ⚠️ **GL 的 `ddy` 与其余三端反向**（DG 未做符号补偿）⇒ GL 变体必须对 `ddy` 取反，
    //    否则 T/B 同时反向、扰动镜像。实测与处置见 `docs/verification/ddx_convention.md`。
    ref_ptr<Image> normal_image;
    // 法线强度（glTF `normalTexture.scale`，**规范默认 1.0**）：总缩放。⚠️ 规范对该键
    // **未设下限** ⇒ 负值**合法**（等价于翻转扰动方向），故读写两侧都**不做**"必须 >= 0"校验
    // （与 `occlusion_strength` 的 `minimum: 0` 不同，别照抄那条校验）。
    float normal_scale = 1.0f;
    // 用户自定义 shader 参数（v4 F.4 收尾的**验证实例**，见 `shader_contract.md` §13）：
    // 经 per-draw 槽（现代端）或顶点折入（GL）送达用户 shader 的 `AsgFragmentIn::params`。
    // 默认 (1,1,1,1) = 恒等，**不改变任何既有画面**；仅 `shader` 非空时才有消费者。
    // ⚠️ 与文件头注释里「metallic/rough 等为 glTF/PBR 预留给位」是**两回事**，本字段与 PBR 无关。
    // 注：与 `shader` 同策略，**不参与 read/write 序列化**（由调用方代码设置）。
    vec4 shader_params{1.0f, 1.0f, 1.0f, 1.0f};
    // 双面渲染：true = **不剔除**（开放面片 / 薄壁 / 叶片），false = **背面剔除**（闭合实体，省一半光栅化）。
    // 来源 = glTF `material.doubleSided`（规范默认 **false**；已由 `asg_data_bridge` 从 assimp
    // `AI_MATKEY_TWOSIDED` 读入）。消费方式 = **PSO 状态**（`RasterizerDesc.CullMode`），按
    // (shader, double_sided) 缓存两份 PSO；**无 material 的几何按 true（双面）**以保持既有行为
    // —— 见 `src/backend/material_util.h` 的 `double_sided()`。
    bool double_sided = false;
    // ---- 半透明（v6 批次 1，MASK 档：glTF `alphaMode` / `alphaCutoff`）------------------
    // 模式（glTF 规范默认 `OPAQUE`）。消费方式：**有效阈值** = (mode == Mask) ? `alpha_cutoff` : 0，
    // 由两条路径共用 `src/backend/material_util.h` 的 `effective_alpha_cutoff()` 解析 ⇒ 折入顶点
    // （GL）/ 写 per-draw 槽（现代端）的值对非 MASK 材质恒为 `0.0f`；而 shader 的
    // `clip(alpha - 0.0f)` **永不触发**（alpha ≥ 0）⇒「既有不透明场景逐位不变」是**构造性**保证。
    AlphaMode alpha_mode = AlphaMode::Opaque;
    // 二值裁剪阈值（glTF `alphaCutoff`，**规范默认 0.5**）。**仅 `AlphaMode::Mask` 时被消费**；
    // 其余模式该字段只作数据承载（glTF 往返保真）。判定处 = 各 PS 的 `clip(albedo.a - cutoff)`。
    float alpha_cutoff = 0.5f;
    // ---- P2 材质级扩展（2026-10-13，素材库兼容性审计后补）-------------------------
    // ⚠️ **分期说明**：本批只做**读取 + 数据承载**（让声明这些扩展的资产不再被拒、且语义不丢），
    //    **着色层尚未接入** —— 即 unlit 材质当前仍按光照绘制、sheen 光泽层不出现、UV 变换不生效。
    //    分期与判据见 docs/decisions/decisions.md 的 P2 条目；接着色层时的落点见各字段注释。
    //
    // 无光照（`KHR_materials_unlit`）：true ⇒ 该材质只输出主色（不算任何光照 / IBL）。
    // 规范默认 false。**扩展对象存在即生效**（规范形态为空对象 `{}`）。
    bool unlit = false;
    // 纹理变换（`KHR_texture_transform`）：**逐通道**一份，默认全恒等（= 不改变既有画面）。
    TextureTransform base_color_transform;
    TextureTransform emissive_transform;
    TextureTransform metallic_roughness_transform;
    TextureTransform occlusion_transform;
    TextureTransform normal_transform;
    // 光泽层（`KHR_materials_sheen`）：sheenColorFactor（**规范默认 (0,0,0) = 无光泽层**）
    // + sheenRoughnessFactor（规范默认 0.0）+ 两张可选贴图。
    // ⚠️ 接着色层时，两张贴图是**新纹理通道** ⇒ 现代端要扩 SRB、GL 端要扩 texture array
    //    （GL 的纹理阵列方案是已知敏感区，见 docs/troubleshooting/gl_backend.md §8.4）——
    //    这是本扩展比 unlit / texture_transform 贵得多的原因，故排在最后做。
    vec3 sheen_color_factor{0.0f, 0.0f, 0.0f};
    float sheen_roughness_factor = 0.0f;
    ref_ptr<Image> sheen_color_image;
    ref_ptr<Image> sheen_roughness_image;
    TextureTransform sheen_color_transform;
    TextureTransform sheen_roughness_transform;

    // ---- glTF 2.1 材质扩展：clearcoat / ior / specular（2026-11-05，v8 主线二）---------
    // ⚠️ **本批只做「读取 + 数据承载 + glTF 往返」**，**着色层尚未接入**（与上面的 `sheen` 同档）。
    //    意义：声明这些扩展的真实资产（车漆 / 玻璃 / 覆膜）不再被丢弃信息，往返可验；
    //    接着色层时的落点：`backend/material_util.h` 取值 → per-draw 槽 / 顶点折入 → PS。
    //
    // J. `KHR_materials_clearcoat` —— 清漆层（车漆、清漆木器、覆膜）。
    //    规范默认 `clearcoatFactor = 0`（= 无清漆层）、`clearcoatRoughnessFactor = 0`。
    //    ⚠️ 贴图通道的规范语义：`clearcoatTexture` 取 **R**、`clearcoatRoughnessTexture` 取 **G**、
    //       `clearcoatNormalTexture` 是**独立法线**（清漆层自己的微表面，不叠加到基材法线）。
    float clearcoat_factor = 0.0f;
    float clearcoat_roughness_factor = 0.0f;
    ref_ptr<Image> clearcoat_image;
    ref_ptr<Image> clearcoat_roughness_image;
    ref_ptr<Image> clearcoat_normal_image;
    TextureTransform clearcoat_transform;
    TextureTransform clearcoat_roughness_transform;
    TextureTransform clearcoat_normal_transform;
    // K. `KHR_materials_ior` —— 折射率。**规范默认 1.5**（玻璃），取值 [1.0, ∞)。
    //    可见效果依赖 `KHR_materials_specular` / `KHR_materials_transmission`；
    //    本引擎当前两者都不着色 ⇒ 本字段纯数据承载。
    float ior = 1.5f;
    // L. `KHR_materials_specular` —— 电介质镜面反射的强度与色相。
    //    规范默认 `specularFactor = 1.0`、`specularColorFactor = (1,1,1)`（= 不改变基线 BRDF）。
    //    ⚠️ 贴图通道：`specularTexture` 取 **A**（强度）、`specularColorTexture` 取 **RGB**。
    float specular_factor = 1.0f;
    vec3 specular_color_factor{1.0f, 1.0f, 1.0f};
    ref_ptr<Image> specular_image;
    ref_ptr<Image> specular_color_image;
    TextureTransform specular_transform;
    TextureTransform specular_color_transform;
    // 自定义着色程序（v4 F.4b-2，T2a）：**文件名，相对 shaders/**（如 "user/toon.hlsl"）；
    // 空 = 使用 asg 内置材质。该文件**只写 PS**（VS 由 asg 固定提供），且必须满足
    // docs/reference/shader_contract.md 的契约——缺符号会在加载期被校验器拒绝。
    // ⚠️ 仅现代三端（VK/D3D11/D3D12）支持；GL 端会显式拒绝该材质（回退内置着色，见 GlCompatPath）。
    // 注：本字段不参与 read/write 序列化（首期 shader 引用由调用方代码设置，见 AGENTS「最简实现」）。
    std::string shader;

    Material() = default;

    // 拷贝构造（配合 CopyOp 克隆体系）：数据成员按值复制（image/sampler 是对象
    // 引用，经 copyop 克隆）。
    Material(const Material& rhs, const CopyOp& copyop = {});

    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~Material() override;
};

} // namespace asg
