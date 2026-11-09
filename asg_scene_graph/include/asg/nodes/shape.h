#pragma once

// ---------------------------------------------------------------------------
// Shape —— 隐式形状参数（glTF 2.1 顶层 `shapes[]`，roadmap_v8 B.1 L1）
//
// 机制（2026-10-31 拍板，见 `planning/mesh_design.md`）：**`Shape` 继承 `Asset`**（纯参数，
// 不是渲染几何）+ 五个具体派生。glTF 2.1 的 `shapes[]` 是**包围体参数**（只服务
// `boundingVolume`，node 无 `shape` 字段 ⇒ shape 不能作渲染几何），所以：
//   - `Shape` 是 `Asset` 派生（会被写出到 glTF `shapes[]` ⇒ 按 D93 判据是 Asset），
//     **不继承 `Geometry`**、不持 mesh、不参与渲染；
//   - 参数是派生类成员（`SphereShape::radius`…），与 glTF 2.1 字段一一对应；
//   - 渲染几何由 `geometry_builder::create_*` 生成 `Geometry`，`Shape` 挂 `Geometry::shape`；
//   - 写器（`gltf_builder_scene.cpp`）从 `Geometry::shape` 落**精确** `boundingVolume`。
//
// 与 `Geometry` 的关系：`Geometry::shape` 是 `ref_ptr<Shape>`（可选）；Shape 自身是纯参数
// Asset，**参与 io round-trip**（read/write/compare 覆写，序列化 shape 参数 —— 推翻旧
// "生成属性不参与 io"口径）。
// ---------------------------------------------------------------------------

#include <asg/core/asset.h>
#include <asg/core/copy_op.h>
#include <asg/export.h>
#include <asg/maths/vec3.h>

#include <cstdint>

namespace asg
{

// 形状类型（glTF 2.1 `shape.type` 的五个取值）。
enum class ShapeType : std::uint8_t
{
    Box,
    Sphere,
    Capsule,
    Cylinder,
    Plane,
};

// 形状抽象基类：统一识别点（写器 `geometry->shape` 一次判定）。
class ASG_API Shape : public Inherit<Asset, Shape>
{
public:
    Shape() = default;

    // 拷贝构造（配合 CopyOp 克隆体系）：Asset 部分（metadata/uuid）透传复制，
    // Shape 自身无额外成员。显式定义以便派生类 `Inherit<Shape, X>(rhs, copyop)` 转调。
    Shape(const Shape& rhs, const CopyOp& copyop = {}) : Inherit<Asset, Shape>(rhs, copyop) {}

    virtual ShapeType shape_type() const noexcept = 0;

protected:
    ~Shape() override;
};

// 盒：轴对齐、居中原点、`size` = 各轴整边长（>0）；`center` 为可选偏移（非居中 box 的 translation）。
class ASG_API BoxShape : public Inherit<Shape, BoxShape>
{
public:
    vec3 size{1.0f, 1.0f, 1.0f};
    vec3 center{0.0f, 0.0f, 0.0f};

    ShapeType shape_type() const noexcept override { return ShapeType::Box; }

    BoxShape() = default;
    BoxShape(const BoxShape& rhs, const CopyOp& copyop = {});
    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~BoxShape() override;
};

// 球：居中局部原点，`radius` = 半径。
class ASG_API SphereShape : public Inherit<Shape, SphereShape>
{
public:
    float radius{0.5f};

    ShapeType shape_type() const noexcept override { return ShapeType::Sphere; }

    SphereShape() = default;
    SphereShape(const SphereShape& rhs, const CopyOp& copyop = {});
    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~SphereShape() override;
};

// 胶囊：沿 Y 轴，`height` = 两球心距离，`radius_bottom`/`radius_top` = 两端球半径（可不同）。
class ASG_API CapsuleShape : public Inherit<Shape, CapsuleShape>
{
public:
    float height{1.0f};
    float radius_bottom{0.5f};
    float radius_top{0.5f};

    ShapeType shape_type() const noexcept override { return ShapeType::Capsule; }

    CapsuleShape() = default;
    CapsuleShape(const CapsuleShape& rhs, const CopyOp& copyop = {});
    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~CapsuleShape() override;
};

// 圆柱（锥台）：沿 Y 轴、居中，`height`，`radius_bottom`/`radius_top` = 两端圆盘半径（可不同）。
class ASG_API CylinderShape : public Inherit<Shape, CylinderShape>
{
public:
    float height{2.0f};
    float radius_bottom{0.5f};
    float radius_top{0.5f};

    ShapeType shape_type() const noexcept override { return ShapeType::Cylinder; }

    CylinderShape() = default;
    CylinderShape(const CylinderShape& rhs, const CopyOp& copyop = {});
    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~CylinderShape() override;
};

// 平面：法线 +Y、单面、XZ 平面居中，`size_x`/`size_z` = X/Z 方向延伸（asg 不做无限平面 ⇒ 必填）。
class ASG_API PlaneShape : public Inherit<Shape, PlaneShape>
{
public:
    float size_x{1.0f};
    float size_z{1.0f};

    ShapeType shape_type() const noexcept override { return ShapeType::Plane; }

    PlaneShape() = default;
    PlaneShape(const PlaneShape& rhs, const CopyOp& copyop = {});
    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~PlaneShape() override;
};

} // namespace asg
