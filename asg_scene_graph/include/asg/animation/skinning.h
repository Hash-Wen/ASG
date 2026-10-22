#pragma once

// CPU 侧蒙皮矩阵（v7 `V7.5` M3-b）。
//
// 口径（`docs/planning/animation.md` §9.6 的 P1ⓑ）：
//
//   M_j = inverse(mesh_world) · joint_world_j · inverseBind_j
//
// 把网格世界矩阵的**逆**预乘进来 ⇒ VS 里算完 LBS 后顶点仍处于**网格局部空间**，
// 之后照旧走 `g_world` / `g_mvp` / `g_normal` —— **着色器契约零改动**，
// 代价是 `g_normal` 的逆转置只在 mesh_world 无剪切时严格（当前资产近似单位，可接受）。

#include <asg/animation/animation.h>
#include <asg/maths/mat4.h>
#include <asg/maths/transform.h> // inverse(mat4)

#include <cstddef>
#include <vector>

namespace asg
{

// glTF 的 `inverseBindMatrices` 是**列主序** 16 个 float（我们解析时原样保留）。
inline mat4 mat4_from_column_major(const float* v) noexcept
{
    mat4 m;
    for (int i = 0; i < 16; ++i)
    {
        m.data()[i] = v[i];
    }
    return m;
}

// 一个骨架的蒙皮矩阵表（与 `skeleton.joints` 同序）。
//
// `joint_world` 缺失或用空项（如未收集到）时，该关节退化为**单位矩阵** ——
// 等价于"这个关节没动"，不会让整块几何消失（比留垃圾值安全）。
inline std::vector<mat4> skin_matrices(const Skeleton& skeleton, const std::vector<mat4>& joint_world,
                                       const mat4& mesh_world)
{
    std::vector<mat4> out(skeleton.joint_count(), mat4{});
    if (skeleton.joint_count() == 0u || skeleton.inverse_bind.size() < skeleton.joint_count() * 16u)
    {
        return out; // 无 IBM ⇒ 全单位（不蒙皮）
    }

    const mat4 inv_mesh = inverse(mesh_world);
    for (std::size_t j = 0; j < out.size(); ++j)
    {
        const mat4 ibm = mat4_from_column_major(skeleton.inverse_bind.data() + j * 16u);
        const mat4 joint = (j < joint_world.size()) ? joint_world[j] : mat4{};
        out[j] = inv_mesh * joint * ibm;
    }
    return out;
}

// 把蒙皮矩阵表展开成**矩阵自由的 SSBO 载荷**：每个关节 4 个 `float4`（= 矩阵的 4 个**行**）。
//
// 为什么是行而不是列：shader 侧只做 `dot(row_i, p)`，不出现任何矩阵类型 ——
// 这样绕开 DG 的 HLSL→GLSL 对 `float4x4(...)` 的转置行为（`troubleshooting/gl_backend.md` §GL 转置坑）。
// 行 = `(m[0][r], m[1][r], m[2][r], m[3][r])`（`mat4` 是**列主序**存储 ⇒ 行要跨列取）。
inline void append_joint_rows(const std::vector<mat4>& matrices, std::vector<float>& out)
{
    out.reserve(out.size() + matrices.size() * 16u);
    for (const mat4& m : matrices)
    {
        for (int r = 0; r < 4; ++r)
        {
            out.push_back(m[0][r]);
            out.push_back(m[1][r]);
            out.push_back(m[2][r]);
            out.push_back(m[3][r]);
        }
    }
}

} // namespace asg
