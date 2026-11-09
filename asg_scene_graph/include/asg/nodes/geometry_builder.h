#pragma once

#include <asg/core/ref_ptr.h>
#include <asg/export.h>
#include <asg/maths/box.h>

#include <cstdint>

namespace asg
{

class Geometry;

// 生成带 UV 的立方体几何体：6 面、每面独立 UV、24 顶点 + 36 索引。
// bb 为轴对齐包围盒，默认单位立方体 [-0.5, 0.5]^3（对齐 VSG GeometryInfo 默认 dx=dy=dz=1）。
// 对齐 VSG vsg/utils/Builder.h 的 createBox 非 wireframe 分支；裁掉 normals/colors/
// instance/transform/缓存与 ShaderSet 装饰（asg 无 Command 体系，直接返回 Geometry 叶子）。
ASG_API ref_ptr<Geometry> create_box(const box& bb = box{vec3{-0.5f, -0.5f, -0.5f}, vec3{0.5f, 0.5f, 0.5f}});

// 生成经纬球（glTF 2.1 `shapes[] sphere`）：居中局部原点，radius = 半径。
// segments = 经度段数（纬度段数取 segments/2）。产出 `Geometry`（带 mesh），
// 并挂 `Geometry::shape = SphereShape{radius}`（写 glTF `boundingVolume` 用）。
ASG_API ref_ptr<Geometry> create_sphere(float radius = 0.5f, std::uint32_t segments = 32);

// 生成胶囊（glTF 2.1 `shapes[] capsule`）：沿 Y 轴，radius = 端球半径（对称），
// height = 两球心沿 Y 距离。segments = 经度段数。产出 Geometry + 挂 CapsuleShape。
ASG_API ref_ptr<Geometry> create_capsule(float radius = 0.5f, float height = 1.0f,
                                         std::uint32_t segments = 32);

// 生成圆柱（glTF 2.1 `shapes[] cylinder`）：沿 Y 轴、居中，radius = 半径（对称），
// height = 沿 Y 高度。segments = 经度段数。产出 Geometry + 挂 CylinderShape。
ASG_API ref_ptr<Geometry> create_cylinder(float radius = 0.5f, float height = 2.0f,
                                          std::uint32_t segments = 32);

// 生成平面（glTF 2.1 `shapes[] plane`）：法线 +Y、单面、XZ 平面居中，
// size_x / size_z = X / Z 方向延伸（asg 不做无限平面 ⇒ 必填）。产出 Geometry + 挂 PlaneShape。
ASG_API ref_ptr<Geometry> create_plane(float size_x = 1.0f, float size_z = 1.0f);

} // namespace asg
