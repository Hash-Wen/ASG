#pragma once

// ---------------------------------------------------------------------------
// 材质纯数据（roadmap_v3 E.3，对齐 VSG vsg/state/Material 语义切片）：
//   主色贴图 + 采样器 + 着色参数，显式挂 Geometry.material（决策 D3：不引入
//   StateGroup/状态栈，obj/glTF 材质均 per-mesh）。纯数据对象，资源/绑定在
//   backend 域按需消费。
// 裁剪项：vsg 的 Material 层级（PBRMaterial/PhysicalMaterial…）、Vulkan 资源字段
// 一律不引入；当前承载 diffuse（base_color）+ emissive 语义（v4 F.2 起）与通用着色
// 参数槽。metallic/rough 等为 glTF/PBR 预留给位，本期不消费。
// ---------------------------------------------------------------------------

#include <pls/core/copy_op.h>
#include <pls/core/inherit.h>
#include <pls/maths/vec4.h>
#include <pls/state/image.h>
#include <pls/state/sampler.h>

#include <string>

namespace pls
{

class PLS_API Material : public Inherit<Object, Material>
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
    // 用户自定义 shader 参数（v4 F.4 收尾的**验证实例**，见 `shader_contract.md` §13）：
    // 经 per-draw 槽（现代端）或顶点折入（GL）送达用户 shader 的 `PlsFragmentIn::params`。
    // 默认 (1,1,1,1) = 恒等，**不改变任何既有画面**；仅 `shader` 非空时才有消费者。
    // ⚠️ 与文件头注释里「metallic/rough 等为 glTF/PBR 预留给位」是**两回事**，本字段与 PBR 无关。
    // 注：与 `shader` 同策略，**不参与 read/write 序列化**（由调用方代码设置）。
    vec4 shader_params{1.0f, 1.0f, 1.0f, 1.0f};
    // 双面渲染：true = **不剔除**（开放面片 / 薄壁 / 叶片），false = **背面剔除**（闭合实体，省一半光栅化）。
    // 来源 = glTF `material.doubleSided`（规范默认 **false**；已由 `pls_data_bridge` 从 assimp
    // `AI_MATKEY_TWOSIDED` 读入）。消费方式 = **PSO 状态**（`RasterizerDesc.CullMode`），按
    // (shader, double_sided) 缓存两份 PSO；**无 material 的几何按 true（双面）**以保持既有行为
    // —— 见 `src/backend/material_util.h` 的 `double_sided()`。
    bool double_sided = false;
    // 自定义着色程序（v4 F.4b-2，T2a）：**文件名，相对 shaders/**（如 "user/toon.hlsl"）；
    // 空 = 使用 PLS 内置材质。该文件**只写 PS**（VS 由 PLS 固定提供），且必须满足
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

} // namespace pls
