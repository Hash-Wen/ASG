#pragma once

#include <cstdint>

#include <asg/core/array.h>
#include <asg/core/ref_ptr.h>
#include <asg/maths/vec4.h>

namespace asg
{

class InstancingNode;

namespace backend
{

// ---------------------------------------------------------------------------
// v7 `V7.2`：实例数据的 GPU 侧打包（cull 与 SSBO 驱动 VS 共用同一份布局）
//
// 每实例 **3 个 `vec4`**（`Array<vec4>` 长度 = 3N）：
//   [i*3+0] = (T.xyz, radius)   ← cull 的包围球（半径 = 单位立方体半对角线 × 最大缩放，保守）
//   [i*3+1] = (quat.xyzw)       ← 旋转（**不归一化**，与读侧/写出侧口径一致；shader 内归一）
//   [i*3+2] = (S.xyz, 0)
//
// 缺省分量按单位值补齐（t=(0,0,0) / q=(0,0,0,1) / s=(1,1,1)），与 `scene_collect.h::instance_matrix` 一致。
// ---------------------------------------------------------------------------
ref_ptr<Vec4Array> build_instance_gpu_data(const InstancingNode& node);

// cull 输出载体：可见实例索引（长度 = 实例数）+ 原子计数（长度 1，每帧清零）。
ref_ptr<UIntArray> create_visible_indices(std::uint32_t capacity);
ref_ptr<UIntArray> create_instance_counter();

} // namespace backend
} // namespace asg
