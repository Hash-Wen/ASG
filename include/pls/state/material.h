#pragma once

// ---------------------------------------------------------------------------
// 材质纯数据（roadmap_v3 E.3，对齐 VSG vsg/state/Material 语义切片）：
//   主色贴图 + 采样器 + 着色参数，显式挂 Geometry.material（决策 D3：不引入
//   StateGroup/状态栈，obj/glTF 材质均 per-mesh）。纯数据对象，资源/绑定在
//   backend 域按需消费。
// 裁剪项：vsg 的 Material 层级（PBRMaterial/PhysicalMaterial…）、Vulkan 资源字段
// 一律不引入；当前仅承载 diffuse（base_color）语义 + 通用着色参数槽。metallic/
// rough 等为 glTF/PBR 预留给位，本期不消费。
// ---------------------------------------------------------------------------

#include <pls/core/copy_op.h>
#include <pls/core/inherit.h>
#include <pls/maths/vec4.h>
#include <pls/state/image.h>
#include <pls/state/sampler.h>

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
    // 双面渲染（本期仅留槽，backend 未消费；供后续/glTF doubleSided 承接）。
    bool double_sided = false;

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
