#pragma once

#include <asg/core/ref_ptr.h>
#include <asg/export.h>
#include <asg/maths/box.h>

namespace asg
{

class Geometry;

// 生成带 UV 的立方体几何体：6 面、每面独立 UV、24 顶点 + 36 索引。
// bb 为轴对齐包围盒，默认单位立方体 [-0.5, 0.5]^3（对齐 VSG GeometryInfo 默认 dx=dy=dz=1）。
// 对齐 VSG vsg/utils/Builder.h 的 createBox 非 wireframe 分支；裁掉 normals/colors/
// instance/transform/缓存与 ShaderSet 装饰（asg 无 Command 体系，直接返回 Geometry 叶子）。
ASG_API ref_ptr<Geometry> create_box(const box& bb = box{vec3{-0.5f, -0.5f, -0.5f}, vec3{0.5f, 0.5f, 0.5f}});

} // namespace asg
