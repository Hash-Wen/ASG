// ---------------------------------------------------------------------------
// transform.h 中 extern 函数的实现，参考 VulkanSceneGraph 的 maths_transform.cpp
// 迁移（MIT License）。删除死代码 difference；ComputeTransform 暂缓；模板辅助
// 函数放匿名命名空间；sqrt 改用 std::sqrt。
// ---------------------------------------------------------------------------

#include <asg/maths/transform.h>

#include <cmath>
#include <limits>

namespace asg
{

namespace
{
// 求 4×4 矩阵左上 3×3 部分的逆矩阵（奇异时返回 NaN 矩阵）。
template<typename T>
Mat3<T> inverse_3x3_impl(const Mat4<T>& m)
{
    using value_type = T;

    value_type det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
                     m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                     m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);

    if (det == value_type(0.0)) return Mat3<T>(std::numeric_limits<value_type>::quiet_NaN());

    value_type inv_det = value_type(1.0) / det;

    return Mat3<T>(inv_det * (m[1][1] * m[2][2] - m[1][2] * m[2][1]),
                   inv_det * (m[0][2] * m[2][1] - m[0][1] * m[2][2]),
                   inv_det * (m[0][1] * m[1][2] - m[0][2] * m[1][1]),
                   inv_det * (m[1][2] * m[2][0] - m[1][0] * m[2][2]),
                   inv_det * (m[0][0] * m[2][2] - m[0][2] * m[2][0]),
                   inv_det * (m[0][2] * m[1][0] - m[0][0] * m[1][2]),
                   inv_det * (m[1][0] * m[2][1] - m[1][1] * m[2][0]),
                   inv_det * (m[0][1] * m[2][0] - m[0][0] * m[2][1]),
                   inv_det * (m[0][0] * m[1][1] - m[0][1] * m[1][0]));
}

// 快速求逆，假定矩阵仅由缩放/旋转/平移组成（4×3 形式，末行 0,0,0,1）。
template<typename T>
Mat4<T> inverse_4x3_impl(const Mat4<T>& m)
{
    using value_type = T;

    value_type det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
                     m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                     m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);

    if (det == value_type(0.0)) return Mat4<T>(std::numeric_limits<value_type>::quiet_NaN());

    value_type a1223 = m[2][1] * m[3][2] - m[2][2] * m[3][1];
    value_type a0223 = m[2][0] * m[3][2] - m[2][2] * m[3][0];
    value_type a0123 = m[2][0] * m[3][1] - m[2][1] * m[3][0];
    value_type a1213 = m[1][1] * m[3][2] - m[1][2] * m[3][1];
    value_type a0213 = m[1][0] * m[3][2] - m[1][2] * m[3][0];
    value_type a0113 = m[1][0] * m[3][1] - m[1][1] * m[3][0];

    value_type inv_det = value_type(1.0) / det;

    value_type m00 = inv_det * (m[1][1] * m[2][2] - m[1][2] * m[2][1]);
    value_type m01 = inv_det * (m[0][2] * m[2][1] - m[0][1] * m[2][2]);
    value_type m02 = inv_det * (m[0][1] * m[1][2] - m[0][2] * m[1][1]);
    value_type m10 = inv_det * (m[1][2] * m[2][0] - m[1][0] * m[2][2]);
    value_type m11 = inv_det * (m[0][0] * m[2][2] - m[0][2] * m[2][0]);
    value_type m12 = inv_det * (m[0][2] * m[1][0] - m[0][0] * m[1][2]);
    value_type m20 = inv_det * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    value_type m21 = inv_det * (m[0][1] * m[2][0] - m[0][0] * m[2][1]);
    value_type m22 = inv_det * (m[0][0] * m[1][1] - m[0][1] * m[1][0]);
    value_type m30 = inv_det * (m[1][1] * a0223 - m[1][2] * a0123 - m[1][0] * a1223);
    value_type m31 = inv_det * (m[0][0] * a1223 - m[0][1] * a0223 + m[0][2] * a0123);
    value_type m32 = inv_det * (m[0][1] * a0213 - m[0][2] * a0113 - m[0][0] * a1213);

    return Mat4<T>(m00, m01, m02, value_type(0.0),
                   m10, m11, m12, value_type(0.0),
                   m20, m21, m22, value_type(0.0),
                   m30, m31, m32, value_type(1.0));
}

// 通用 4×4 矩阵求逆（伴随矩阵法）。
template<typename T>
Mat4<T> inverse_4x4_impl(const Mat4<T>& m)
{
    using value_type = T;

    value_type a2323 = m[2][2] * m[3][3] - m[2][3] * m[3][2];
    value_type a1323 = m[2][1] * m[3][3] - m[2][3] * m[3][1];
    value_type a1223 = m[2][1] * m[3][2] - m[2][2] * m[3][1];
    value_type a0323 = m[2][0] * m[3][3] - m[2][3] * m[3][0];
    value_type a0223 = m[2][0] * m[3][2] - m[2][2] * m[3][0];
    value_type a0123 = m[2][0] * m[3][1] - m[2][1] * m[3][0];
    value_type a2313 = m[1][2] * m[3][3] - m[1][3] * m[3][2];
    value_type a1313 = m[1][1] * m[3][3] - m[1][3] * m[3][1];
    value_type a1213 = m[1][1] * m[3][2] - m[1][2] * m[3][1];
    value_type a2312 = m[1][2] * m[2][3] - m[1][3] * m[2][2];
    value_type a1312 = m[1][1] * m[2][3] - m[1][3] * m[2][1];
    value_type a1212 = m[1][1] * m[2][2] - m[1][2] * m[2][1];
    value_type a0313 = m[1][0] * m[3][3] - m[1][3] * m[3][0];
    value_type a0213 = m[1][0] * m[3][2] - m[1][2] * m[3][0];
    value_type a0312 = m[1][0] * m[2][3] - m[1][3] * m[2][0];
    value_type a0212 = m[1][0] * m[2][2] - m[1][2] * m[2][0];
    value_type a0113 = m[1][0] * m[3][1] - m[1][1] * m[3][0];
    value_type a0112 = m[1][0] * m[2][1] - m[1][1] * m[2][0];

    value_type det = m[0][0] * (m[1][1] * a2323 - m[1][2] * a1323 + m[1][3] * a1223) -
                     m[0][1] * (m[1][0] * a2323 - m[1][2] * a0323 + m[1][3] * a0223) +
                     m[0][2] * (m[1][0] * a1323 - m[1][1] * a0323 + m[1][3] * a0123) -
                     m[0][3] * (m[1][0] * a1223 - m[1][1] * a0223 + m[1][2] * a0123);

    if (det == value_type(0.0)) return Mat4<T>(std::numeric_limits<value_type>::quiet_NaN());

    value_type inv_det = value_type(1.0) / det;

    return Mat4<T>(inv_det * (m[1][1] * a2323 - m[1][2] * a1323 + m[1][3] * a1223),
                   inv_det * -(m[0][1] * a2323 - m[0][2] * a1323 + m[0][3] * a1223),
                   inv_det * (m[0][1] * a2313 - m[0][2] * a1313 + m[0][3] * a1213),
                   inv_det * -(m[0][1] * a2312 - m[0][2] * a1312 + m[0][3] * a1212),
                   inv_det * -(m[1][0] * a2323 - m[1][2] * a0323 + m[1][3] * a0223),
                   inv_det * (m[0][0] * a2323 - m[0][2] * a0323 + m[0][3] * a0223),
                   inv_det * -(m[0][0] * a2313 - m[0][2] * a0313 + m[0][3] * a0213),
                   inv_det * (m[0][0] * a2312 - m[0][2] * a0312 + m[0][3] * a0212),
                   inv_det * (m[1][0] * a1323 - m[1][1] * a0323 + m[1][3] * a0123),
                   inv_det * -(m[0][0] * a1323 - m[0][1] * a0323 + m[0][3] * a0123),
                   inv_det * (m[0][0] * a1313 - m[0][1] * a0313 + m[0][3] * a0113),
                   inv_det * -(m[0][0] * a1312 - m[0][1] * a0312 + m[0][3] * a0112),
                   inv_det * -(m[1][0] * a1223 - m[1][1] * a0223 + m[1][2] * a0123),
                   inv_det * (m[0][0] * a1223 - m[0][1] * a0223 + m[0][2] * a0123),
                   inv_det * -(m[0][0] * a1213 - m[0][1] * a0213 + m[0][2] * a0113),
                   inv_det * (m[0][0] * a1212 - m[0][1] * a0212 + m[0][2] * a0112));
}

// 计算矩阵行列式。
template<typename T>
T determinant_impl(const Mat4<T>& m)
{
    using value_type = T;

    value_type a2323 = m[2][2] * m[3][3] - m[2][3] * m[3][2];
    value_type a1323 = m[2][1] * m[3][3] - m[2][3] * m[3][1];
    value_type a1223 = m[2][1] * m[3][2] - m[2][2] * m[3][1];
    value_type a0323 = m[2][0] * m[3][3] - m[2][3] * m[3][0];
    value_type a0223 = m[2][0] * m[3][2] - m[2][2] * m[3][0];
    value_type a0123 = m[2][0] * m[3][1] - m[2][1] * m[3][0];

    return m[0][0] * (m[1][1] * a2323 - m[1][2] * a1323 + m[1][3] * a1223) -
           m[0][1] * (m[1][0] * a2323 - m[1][2] * a0323 + m[1][3] * a0223) +
           m[0][2] * (m[1][0] * a1323 - m[1][1] * a0323 + m[1][3] * a0123) -
           m[0][3] * (m[1][0] * a1223 - m[1][1] * a0223 + m[1][2] * a0123);
}

// 将矩阵分解为平移/旋转/缩放（TRS）。缩放分量为 0 时返回 false。
template<typename T>
bool decompose_impl(const Mat4<T>& m, Vec3<T>& translation, Quat<T>& rotation, Vec3<T>& scale)
{
    translation = m[3].xyz; // 提取平移（第 3 列前三个分量）。

    scale[0] = length(m[0].xyz); // 各列模长即各轴缩放。
    scale[1] = length(m[1].xyz);
    scale[2] = length(m[2].xyz);

    // 有轴缩放为 0 时旋转推导会除以 0，直接判定失败。
    if (scale[0] == 0.0 || scale[1] == 0.0 || scale[2] == 0.0) return false;

    // 用缩放归一化各列得到纯旋转矩阵。
    Mat3<T> rm(m[0].xyz / scale[0], m[1].xyz / scale[1], m[2].xyz / scale[2]);

    auto trace = rm[0][0] + rm[1][1] + rm[2][2]; // 对角线之和（迹）。
    if (trace > static_cast<T>(0.0))
    {
        auto root = std::sqrt(trace + static_cast<T>(1.0));
        auto half_inv_root = static_cast<T>(0.5) / root;
        rotation.set(half_inv_root * (rm[1][2] - rm[2][1]),
                     half_inv_root * (rm[2][0] - rm[0][2]),
                     half_inv_root * (rm[0][1] - rm[1][0]),
                     static_cast<T>(0.5) * root);
    }
    else
    {
        // 定位对角最大元素，选数值最稳定的求解分支。
        int i = 0;
        if (rm[1][1] > rm[0][0]) i = 1;
        if (rm[2][2] > rm[i][i]) i = 2;

        const int next[3] = {1, 2, 0};
        int j = next[i];
        int k = next[j];

        auto root = std::sqrt(rm[i][i] - rm[j][j] - rm[k][k] + static_cast<T>(1.0));
        auto half_inv_root = static_cast<T>(0.5) / root;
        rotation[i] = static_cast<T>(0.5) * root;
        rotation[j] = half_inv_root * (rm[i][j] + rm[j][i]);
        rotation[k] = half_inv_root * (rm[i][k] + rm[k][i]);
        rotation[3] = half_inv_root * (rm[j][k] - rm[k][j]);
    }

    return true;
}

// 计算包围投影矩阵所定义视锥体的最小包围球。
template<typename T>
Sphere<T> compute_frustum_bound_impl(const Mat4<T>& m)
{
    using vec_type = Vec3<T>;
    using value_type = T;
    auto inv_m = inverse(m);

    // 用角点到中心的距离平方更新半径平方（取最大）。
    auto update_radius2 = [&](value_type& r, const vec_type& center, const vec_type& corner) {
        auto new_r = length2(corner - center);
        if (new_r > r) r = new_r;
    };

    // 计算近平面（z=-1）四角到其中心的最大距离平方 a2。
    vec_type near_center = inv_m * vec_type(0.0, 0.0, -1.0);
    value_type a2 = length2(inv_m * vec_type(-1.0, -1.0, -1.0) - near_center);
    update_radius2(a2, near_center, inv_m * vec_type(1.0, -1.0, -1.0));
    update_radius2(a2, near_center, inv_m * vec_type(1.0, 1.0, -1.0));
    update_radius2(a2, near_center, inv_m * vec_type(-1.0, 1.0, -1.0));

    // 计算远平面（z=1）四角到其中心的最大距离平方 b2。
    vec_type far_center = inv_m * vec_type(0.0, 0.0, 1.0);
    value_type b2 = length2(inv_m * vec_type(-1.0, -1.0, 1.0) - far_center);
    update_radius2(b2, far_center, inv_m * vec_type(1.0, -1.0, 1.0));
    update_radius2(b2, far_center, inv_m * vec_type(1.0, 1.0, 1.0));
    update_radius2(b2, far_center, inv_m * vec_type(-1.0, 1.0, 1.0));

    // 沿视锥中线求使半径最小的球心位置 d。
    value_type c2 = length2(far_center - near_center);
    value_type c = std::sqrt(c2);
    value_type d = (b2 + c2 - a2) / (static_cast<value_type>(2.0) * c);

    value_type radius;
    if (d > c) // d 超出远平面。
    {
        d = c;
        radius = std::sqrt(b2);
    }
    else if (d < 0.0) // d 在近平面前。
    {
        d = 0.0;
        radius = std::sqrt(a2);
    }
    else // d 位于近远平面之间。
    {
        radius = std::sqrt(a2 + d * d);
    }

    auto center = near_center + (far_center - near_center) * (d / c);

    return Sphere<T>(center, radius);
}

} // namespace

mat3 inverse_3x3(const mat4& m)
{
    return inverse_3x3_impl(m);
}

dmat3 inverse_3x3(const dmat4& m)
{
    return inverse_3x3_impl(m);
}

mat4 inverse_4x3(const mat4& m)
{
    return inverse_4x3_impl(m);
}

dmat4 inverse_4x3(const dmat4& m)
{
    return inverse_4x3_impl(m);
}

mat4 inverse_4x4(const mat4& m)
{
    return inverse_4x4_impl(m);
}

dmat4 inverse_4x4(const dmat4& m)
{
    return inverse_4x4_impl(m);
}

mat4 inverse(const mat4& m)
{
    // 末行满足 (0,0,0,1) 时可用快速 4×3 逆，否则走通用 4×4 逆。
    if (m[0][3] == 0.0f && m[1][3] == 0.0f && m[2][3] == 0.0f && m[3][3] == 1.0f)
    {
        return inverse_4x3_impl(m);
    }
    return inverse_4x4_impl(m);
}

dmat4 inverse(const dmat4& m)
{
    if (m[0][3] == 0.0 && m[1][3] == 0.0 && m[2][3] == 0.0 && m[3][3] == 1.0)
    {
        return inverse_4x3_impl(m);
    }
    return inverse_4x4_impl(m);
}

float determinant(const mat4& m)
{
    return determinant_impl(m);
}

double determinant(const dmat4& m)
{
    return determinant_impl(m);
}

bool decompose(const mat4& m, vec3& translation, quat& rotation, vec3& scale)
{
    return decompose_impl(m, translation, rotation, scale);
}

bool decompose(const dmat4& m, dvec3& translation, dquat& rotation, dvec3& scale)
{
    return decompose_impl(m, translation, rotation, scale);
}

bool decompose(const ldmat4& m, ldvec3& translation, ldquat& rotation, ldvec3& scale)
{
    return decompose_impl(m, translation, rotation, scale);
}

sphere computeFrustumBound(const mat4& m)
{
    return compute_frustum_bound_impl(m);
}

dsphere computeFrustumBound(const dmat4& m)
{
    return compute_frustum_bound_impl(m);
}

// 计算 source 到 destination 坐标系的变换矩阵（同约定或含无偏好时返回 false）。
bool transform(CoordinateConvention source, CoordinateConvention destination, dmat4& matrix)
{
    if (source == destination || source == CoordinateConvention::NoPreference ||
        destination == CoordinateConvention::NoPreference)
        return false;

    if (source == CoordinateConvention::XUp)
    {
        if (destination == CoordinateConvention::YUp)
        {
            matrix.set(0.0, -1.0, 0.0, 0.0,
                       1.0, 0.0, 0.0, 0.0,
                       0.0, 0.0, 1.0, 0.0,
                       0.0, 0.0, 0.0, 1.0);
        }
        else // 目标为 ZUp
        {
            matrix.set(0.0, 0.0, 1.0, 0.0,
                       0.0, 1.0, 0.0, 0.0,
                       -1.0, 0.0, 0.0, 0.0,
                       0.0, 0.0, 0.0, 1.0);
        }
    }
    else if (source == CoordinateConvention::YUp)
    {
        if (destination == CoordinateConvention::XUp)
        {
            matrix.set(0.0, 1.0, 0.0, 0.0,
                       -1.0, 0.0, 0.0, 0.0,
                       0.0, 0.0, 1.0, 0.0,
                       0.0, 0.0, 0.0, 1.0);
        }
        else // 目标为 ZUp
        {
            matrix.set(1.0, 0.0, 0.0, 0.0,
                       0.0, 0.0, 1.0, 0.0,
                       0.0, -1.0, 0.0, 0.0,
                       0.0, 0.0, 0.0, 1.0);
        }
    }
    else // 源为 ZUp
    {
        if (destination == CoordinateConvention::XUp)
        {
            matrix.set(0.0, 0.0, -1.0, 0.0,
                       0.0, 1.0, 0.0, 0.0,
                       1.0, 0.0, 0.0, 0.0,
                       0.0, 0.0, 0.0, 1.0);
        }
        else // 目标为 YUp
        {
            matrix.set(1.0, 0.0, 0.0, 0.0,
                       0.0, 0.0, -1.0, 0.0,
                       0.0, 1.0, 0.0, 0.0,
                       0.0, 0.0, 0.0, 1.0);
        }
    }
    return true;
}

} // namespace asg
