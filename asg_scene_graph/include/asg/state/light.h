#pragma once

// ---------------------------------------------------------------------------
// 光照纯数据（roadmap_v3 E.4，对齐 VSG vsg::Light 语义的数据裁剪切片）。
//
// VSG 的 Light 是**场景图节点**（`vsg/lighting/Light.h`：`Inherit<Node, Light>`，
// 随父节点变换，由 RecordTraversal 收集进 `LightData` uniform；另有 PointLight /
// SpotLight / ShadowSettings）。asg 的 Light 是**纯数据对象**（state 域，同 Material
// 风格），由 View 持有列表（见 asg/app/view.h），backend 收集后打包成每帧 uniform
// （帧粒度，GL 安全）。
//
// 与 VSG `vsg/lighting/` 的对照（登记见 backlog 2026-09-14「光照载体与多光源」）：
//   - **载体 = 场景图节点**（`Light : Inherit<Node, Light>`，对齐 VSG）⇒ 灯可挂在
//     `Group` / `MatrixTransform` 下，位置与朝向**随祖先链变换**（收集期由 backend 施加同一套
//     矩阵栈，见 `src/backend/scene_collect.h::collect_lights`）；
//   - **多光源已支持**（环境 + 平行 + 点 + 聚光，各类型多盏，走 `LightArray` cbuffer；
//     `LightParams` 前 20 floats 因 `asg_light()` + D82 需冻结，故新数组**另开**一个 cbuffer）；
//   - VSG 的 `Light::shadowSettings` 是软阴影输入，asg 仍无（无阴影）；
//     `DirectionalLight::angleSubtended` 已补为登记字段。
//
// **变换语义**（收集期施加，与几何共用同一矩阵栈）：
//   - `PointLight.position` / `SpotLight.position` 是**局部坐标**（相对父节点）→
//     世界位置 = `world × (position, 1)`；
//   - `DirectionalLight.direction` / `SpotLight.direction` 是**局部方向** →
//     世界方向 = `normalize(mat3(world) × direction)`（忽略平移）；
//   - 单位矩阵（灯直接挂 `View` 下 —— `View::add_light` 即如此）时结果与"不做变换"**逐位一致**。
// ---------------------------------------------------------------------------

#include <asg/core/copy_op.h>
#include <asg/core/inherit.h>
#include <asg/maths/vec3.h>
#include <asg/nodes/node.h>
#include <asg/state/image.h>

namespace asg
{

// 光源基类（对齐 `vsg::Light`：**场景图节点** + color + intensity）。
// 作为叶子节点挂到场景图中（`Group` / `MatrixTransform` 之下），随祖先链变换。
class ASG_API Light : public Inherit<Node, Light>
{
public:
    // 光颜色（RGB）。
    vec3 color{1.0f, 1.0f, 1.0f};
    // 光强度（无单位乘子，与 color 相乘得最终贡献）。
    float intensity = 1.0f;
    // 是否投射阴影（v7 阴影 `S1`）：**默认 false** ⇒ 既有场景零扰动是构造性的。
    // 只有 `DirectionalLight` 会被消费（单级正交阴影图，见 planning/shadows.md §4）。
    bool cast_shadow = false;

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
class ASG_API AmbientLight : public Inherit<Light, AmbientLight>
{
public:
    // v5 G3：**环境图**（IBL 的光源本体）——等距柱状 HDR，由数据桥解码（`.hdr` / `.exr` 等）。
    //
    // 语义：环境光 = 「环境图（各方向的亮度）+ color（色调）× intensity（强度）」。
    //   - 本字段**为空** → backend 回退**程序生成的渐变天空**（零资产也能跑，见 backend/ibl_cache）；
    //   - **非空** → 首帧烘焙成 irradiance / prefiltered / BRDF LUT 三张图（`decisions.md` D89）。
    //
    // 为什么强度/色调**不另开字段**：ABI 冻结面里的 `LightParams.g_ambient` 一直由本类的
    // `color × intensity` 打包而来（`backend/light_params.h`），其语义正写作"环境光的颜色×强度"
    // ⇒ 直接复用它作 IBL 的色调/强度旋钮：**零新增契约面**，且用户心智模型不变（"调环境光"就是
    // "调环境"）。为什么需要强度旋钮：**不同 HDR 的绝对亮度差几个数量级**（室内 ~1 / 阴天 ~10² /
    // 含太阳 ~10³），换图就可能过曝或全黑，且调参不该被迫重烘三张图。
    //
    // 类型约定：`Image::data` 为 **float**（`Array2D<vec4>`，线性 HDR）；backend 用
    // `dynamic_cast` 判定，**不依赖 `format` 数值**（与 `TextureCache` 的做法一致）。
    // 无需 mip：FX 采样源图时自行处理（`PBR_Renderer::PrecomputeCubemaps`）。
    ref_ptr<Image> environment_image;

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
class ASG_API DirectionalLight : public Inherit<Light, DirectionalLight>
{
public:
    // 光照入射方向（世界空间，指向光源来向；shader 端取反后与法线点积）。
    vec3 direction{0.0f, -1.0f, 0.0f};
    // 光源**视直径**（弧度）。对齐 `vsg::DirectionalLight::angleSubtended`，默认 0.0090 rad
    // ≈ 0.52°（太阳）。用途 = 面光源近似 / 软阴影展宽（PCF kernel 宽度）。
    // 当前无阴影，故为**登记字段**：由 `LightArray` 送往 shader 备用。
    float angle_subtended = 0.0090f;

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

// 点光（如灯泡）：位置 + 光源半径，无方向。对齐 `vsg/lighting/PointLight.h`。
// ⚠️ 两处**有意裁剪**（登记，勿当遗漏）：
//   ① VSG 用 `dvec3 position` / `double radius`，asg 用 float（与引擎其余几何量一致）；
//   ② **无 range / 衰减字段** —— VSG 也没有：衰减属 shader 约定（`asg_pbr` 用
//      `1 / max(d², radius²)`），不往数据类里自创字段。想让灯照得更远 = 提高 `intensity`。
class ASG_API PointLight : public Inherit<Light, PointLight>
{
public:
    // 世界空间位置（**当前不随场景变换**，见文件头缺口说明）。
    vec3 position{0.0f, 0.0f, 0.0f};
    // 光源半径（面光源近似 + 距离衰减下限；0 = 理想点光，此时用极小下限防除零）。
    float radius = 0.0f;

    PointLight() = default;
    PointLight(const PointLight& rhs, const CopyOp& copyop = {});

    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~PointLight() override;
};

// 聚光（如射灯）：位置 + 光轴方向 + 内外锥角。对齐 `vsg/lighting/SpotLight.h`。
class ASG_API SpotLight : public Inherit<Light, SpotLight>
{
public:
    // 世界空间位置（同上：暂不随变换）。
    vec3 position{0.0f, 0.0f, 0.0f};
    // 光轴方向（世界空间，**与 DirectionalLight::direction 同语义**：指向光源来向）。
    vec3 direction{0.0f, 0.0f, -1.0f};
    // 内锥半角（弧度）：锥内满强度（VSG 默认 30° = π/6）。
    float inner_angle = 0.5235988f;
    // 外锥半角（弧度）：锥外无贡献，内外之间线性/平滑过渡（VSG 默认 45° = π/4）。
    float outer_angle = 0.7853982f;
    // 光源半径（同 PointLight::radius）。
    float radius = 0.0f;

    SpotLight() = default;
    SpotLight(const SpotLight& rhs, const CopyOp& copyop = {});

    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~SpotLight() override;
};

} // namespace asg
