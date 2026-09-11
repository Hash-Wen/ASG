#pragma once

// ---------------------------------------------------------------------------
// 光照纯数据（roadmap_v3 E.4，对齐 VSG vsg::Light 语义的数据裁剪切片）。
//
// VSG 的 Light 是场景图节点（Node，随 MatrixTransform 变换）；PLS 目前无变换
// 节点体系，E.4 先做「一场景一环境光 + 一平行光」的最小语义：Light 类为纯数据
// 对象（state 域，同 Material 风格），由 View 持有列表（见 pls/app/view.h），
// backend 遍历收集后打包成每帧 uniform（帧粒度，GL 安全）。
//
// 裁剪项：点光/聚光（position/radius/锥角）暂不引入——它们的位置语义依赖
// 场景变换（MatrixTransform），留待补变换节点时再按 VSG lighting 模块摘取
// （docs/reference/vsg_migration/09_lighting_mapping.md）。
// ---------------------------------------------------------------------------

#include <pls/core/copy_op.h>
#include <pls/core/inherit.h>
#include <pls/maths/vec3.h>

namespace pls
{

// 光源基类（对齐 vsg::Light 最小字段：color + intensity）。
class PLS_API Light : public Inherit<Object, Light>
{
public:
    // 光颜色（RGB）。
    vec3 color{1.0f, 1.0f, 1.0f};
    // 光强度（无单位乘子，与 color 相乘得最终贡献）。
    float intensity = 1.0f;

    Light() = default;

    // 拷贝构造（配合 CopyOp 克隆体系）：数据成员按值复制。
    Light(const Light& rhs, const CopyOp& copyop = {});

    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~Light() override;
};

// 环境光：无方向无位置，整体提亮暗部。
class PLS_API AmbientLight : public Inherit<Light, AmbientLight>
{
public:
    AmbientLight() = default;
    AmbientLight(const AmbientLight& rhs, const CopyOp& copyop = {});

    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~AmbientLight() override;
};

// 平行光（如太阳）：方向决定照射角度，无位置、无衰减。
class PLS_API DirectionalLight : public Inherit<Light, DirectionalLight>
{
public:
    // 光照入射方向（世界空间，指向光源来向；shader 端取反后与法线点积）。
    vec3 direction{0.0f, -1.0f, 0.0f};

    DirectionalLight() = default;
    DirectionalLight(const DirectionalLight& rhs, const CopyOp& copyop = {});

    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~DirectionalLight() override;
};

} // namespace pls
