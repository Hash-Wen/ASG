#pragma once

// ---------------------------------------------------------------------------
// 变换矩阵构造与运算，参考 VulkanSceneGraph 的 vsg/maths/transform.h 迁移
// （原版 MIT License）。提供：
//   - 内联模板函数：rotate/translate/scale/transpose/perspective/orthographic/
//     lookAt/computeBillboardMatrix（构造 4×4 或转置矩阵）。
//   - 坐标系约定枚举 CoordinateConvention。
//   - extern 函数（实现在 src/maths/transform.cpp）：transform/inverse_3x3/
//     inverse_4x3/inverse_4x4/inverse/determinant/decompose/computeFrustumBound。
//
// 命名说明：模板函数与枚举保持 snake_case / PascalCase（遵循 PLS 规范）。
// 依赖：pls/maths/mat3.h、mat4.h、quat.h（及经它们传递包含的 vec/sphere）。
// 不依赖任何图形 API。
//
// 暂缓项（依赖 nodes/app 层，未在本文件迁移，见 docs/vsg_mapping.md）：
//   - struct ComputeTransform（ConstVisitor 子类）
//   - template<typename T> dmat4 computeTransform(const T& nodePath)
// ---------------------------------------------------------------------------

#include <asg/maths/mat3.h>
#include <asg/maths/mat4.h>
#include <asg/maths/quat.h>
#include <asg/export.h>

#include <cmath>

namespace asg
{

// 由四元数构造旋转矩阵（纯算术，可常量求值）。
template<typename T>
[[nodiscard]] constexpr Mat4<T> rotate(const Quat<T>& q) noexcept
{
    T qxx(q.x * q.x);
    T qyy(q.y * q.y);
    T qzz(q.z * q.z);
    T qxy(q.x * q.y);
    T qxz(q.x * q.z);
    T qyz(q.y * q.z);
    T qwx(q.w * q.x);
    T qwy(q.w * q.y);
    T qwz(q.w * q.z);

    const T zero(Numbers<T>::zero());
    const T one(Numbers<T>::one());
    const T two(Numbers<T>::two());

    return Mat4<T>(one - two * (qyy + qzz), two * (qxy + qwz), two * (qxz - qwy), zero,
                   two * (qxy - qwz), one - two * (qxx + qzz), two * (qyz + qwx), zero,
                   two * (qxz + qwy), two * (qyz - qwx), one - two * (qxx + qyy), zero,
                   zero, zero, zero, one);
}

// 由绕 (x,y,z) 轴旋转 angle_radians 弧度构造旋转矩阵（罗德里格斯公式展开）。
template<typename T>
[[nodiscard]] Mat4<T> rotate(T angle_radians, T x, T y, T z) noexcept
{
    const T zero(Numbers<T>::zero());
    const T one(Numbers<T>::one());
    const T c = std::cos(angle_radians);
    const T s = std::sin(angle_radians);
    const T one_minus_c = one - c;
    return Mat4<T>(x * x * one_minus_c + c, y * x * one_minus_c + z * s, x * z * one_minus_c - y * s, zero,
                   x * y * one_minus_c - z * s, y * y * one_minus_c + c, y * z * one_minus_c + x * s, zero,
                   x * z * one_minus_c + y * s, y * z * one_minus_c - x * s, z * z * one_minus_c + c, zero,
                   zero, zero, zero, one);
}

// 由绕 vec3 轴旋转 angle_radians 弧度构造旋转矩阵。
template<typename T>
[[nodiscard]] Mat4<T> rotate(T angle_radians, const Vec3<T>& v) noexcept
{
    return rotate(angle_radians, v[0], v[1], v[2]);
}

// 由 (x,y,z) 平移量构造平移矩阵。
template<typename T>
[[nodiscard]] constexpr Mat4<T> translate(T x, T y, T z) noexcept
{
    const T zero(Numbers<T>::zero());
    const T one(Numbers<T>::one());
    return Mat4<T>(one, zero, zero, zero,
                   zero, one, zero, zero,
                   zero, zero, one, zero,
                   x, y, z, one);
}

// 由 vec3 平移量构造平移矩阵。
template<typename T>
[[nodiscard]] constexpr Mat4<T> translate(const Vec3<T>& v) noexcept
{
    return translate(v[0], v[1], v[2]);
}

// 由标量 s 构造各轴等比例缩放矩阵。
template<typename T>
[[nodiscard]] constexpr Mat4<T> scale(T s) noexcept
{
    const T zero(Numbers<T>::zero());
    const T one(Numbers<T>::one());
    return Mat4<T>(s, zero, zero, zero,
                   zero, s, zero, zero,
                   zero, zero, s, zero,
                   zero, zero, zero, one);
}

// 由 (sx,sy,sz) 构造非均匀缩放矩阵。
template<typename T>
[[nodiscard]] constexpr Mat4<T> scale(T sx, T sy, T sz) noexcept
{
    const T zero(Numbers<T>::zero());
    const T one(Numbers<T>::one());
    return Mat4<T>(sx, zero, zero, zero,
                   zero, sy, zero, zero,
                   zero, zero, sz, zero,
                   zero, zero, zero, one);
}

// 由 vec3 缩放量构造缩放矩阵。
template<typename T>
[[nodiscard]] constexpr Mat4<T> scale(const Vec3<T>& v) noexcept
{
    return scale(v[0], v[1], v[2]);
}

// 转置 3×3 矩阵。
template<typename T>
[[nodiscard]] constexpr Mat3<T> transpose(const Mat3<T>& m) noexcept
{
    return Mat3<T>(m[0][0], m[1][0], m[2][0],
                   m[0][1], m[1][1], m[2][1],
                   m[0][2], m[1][2], m[2][2]);
}

// 转置 4×4 矩阵。
template<typename T>
[[nodiscard]] constexpr Mat4<T> transpose(const Mat4<T>& m) noexcept
{
    return Mat4<T>(m[0][0], m[1][0], m[2][0], m[3][0],
                   m[0][1], m[1][1], m[2][1], m[3][1],
                   m[0][2], m[1][2], m[2][2], m[3][2],
                   m[0][3], m[1][3], m[2][3], m[3][3]);
}

// 由垂直视场角（弧度）、宽高比、近远裁剪面构造反深度透视投影矩阵。
// 反深度约定：深度范围 1→0（与 Vulkan 一致）。
//
// Y 方向说明：采用 +f（不翻转 Y）。Diligent 在各后端（GL/VK/D3D）统一按
// DirectX 约定适配 NDC，用户矩阵不再手动做 Y 翻转。此前曾用 -f（Y 翻转），
// 经 gl_minimal 用真实透视 MVP 对照验证，-f 会导致三角形在 GL 下上下颠倒
//（尖端朝下），故改用 +f。
template<typename T>
[[nodiscard]] constexpr Mat4<T> perspective(T fovy_radians, T aspect_ratio, T z_near, T z_far) noexcept
{
    const T zero(Numbers<T>::zero());
    const T one(Numbers<T>::one());
    T f = static_cast<T>(one / std::tan(fovy_radians * Numbers<T>::half()));
    T r = static_cast<T>(one / (z_far - z_near));
    return Mat4<T>(f / aspect_ratio, zero, zero, zero,
                   zero, f, zero, zero,
                   zero, zero, z_near * r, -one,
                   zero, zero, (z_far * z_near) * r, zero);
}

// 由左右上下近远裁剪面构造反深度透视投影矩阵。
template<typename T>
[[nodiscard]] constexpr Mat4<T> perspective(T left, T right, T bottom, T top, T z_near, T z_far) noexcept
{
    const T zero(Numbers<T>::zero());
    const T one(Numbers<T>::one());
    const T two(Numbers<T>::two());
    return Mat4<T>(two * z_near / (right - left), zero, zero, zero,
                   zero, two * z_near / (bottom - top), zero, zero,
                   (right + left) / (right - left), (bottom + top) / (bottom - top), z_near / (z_far - z_near), -one,
                   zero, zero, z_near * z_far / (z_far - z_near), zero);
}

// 由左右上下近远裁剪面构造反深度正交投影矩阵。
template<typename T>
[[nodiscard]] constexpr Mat4<T> orthographic(T left, T right, T bottom, T top, T z_near, T z_far) noexcept
{
    const T zero(Numbers<T>::zero());
    const T one(Numbers<T>::one());
    const T two(Numbers<T>::two());
    return Mat4<T>(two / (right - left), zero, zero, zero,
                   zero, two / (bottom - top), zero, zero,
                   zero, zero, one / (z_far - z_near), zero,
                   -(right + left) / (right - left), -(bottom + top) / (bottom - top), z_far / (z_far - z_near), one);
}

// 构造视图矩阵（观察点 eye、目标点 center、上方向 up）。
template<typename T>
[[nodiscard]] constexpr Mat4<T> lookAt(const Vec3<T>& eye, const Vec3<T>& center, const Vec3<T>& up) noexcept
{
    using vec_type = Vec3<T>;

    const T zero(Numbers<T>::zero());
    const T one(Numbers<T>::one());

    vec_type forward = normalize(center - eye);
    vec_type up_normal = normalize(up);
    vec_type side = normalize(cross(forward, up_normal));
    vec_type u = normalize(cross(side, forward));

    return Mat4<T>(side[0], u[0], -forward[0], zero,
                   side[1], u[1], -forward[1], zero,
                   side[2], u[2], -forward[2], zero,
                   zero, zero, zero, one) *
           translate(-eye.x, -eye.y, -eye.z);
}

// 构造面向观察点的公告板（billboard）矩阵：先缩放再平移到 center_eye 位置。
template<typename T>
[[nodiscard]] constexpr Mat4<T> computeBillboardMatrix(const Vec3<T>& center_eye, T autoscale_distance) noexcept
{
    const T zero(Numbers<T>::zero());
    const T one(Numbers<T>::one());

    auto distance = -center_eye.z;
    auto scale_factor = (distance < autoscale_distance) ? distance / autoscale_distance : one;
    Mat4<T> m_scale(scale_factor, zero, zero, zero,
                    zero, scale_factor, zero, zero,
                    zero, zero, scale_factor, zero,
                    zero, zero, zero, one);

    Mat4<T> m_translate(one, zero, zero, zero,
                        zero, one, zero, zero,
                        zero, zero, one, zero,
                        center_eye.x, center_eye.y, center_eye.z, one);

    return m_translate * m_scale;
}

// 坐标轴向上方向约定（遵循 Collada 约定，全部右手系）。
enum class CoordinateConvention
{
    NoPreference, // 无偏好
    XUp,          // x 朝上，y 朝左/西，z 朝外/南
    YUp,          // x 朝右/东，y 朝上，z 朝外/南
    ZUp,          // x 朝右/东，y 朝前/北，z 朝上
};

// 计算从 source 坐标系变换到 destination 坐标系所需的变换矩阵。
// 若无需变换（同约定或含 NoPreference）返回 false 且不改写矩阵，否则返回 true。
ASG_API bool transform(CoordinateConvention source, CoordinateConvention destination, dmat4& matrix);

// 求 float 4×4 矩阵左上 3×3 部分的逆矩阵。
ASG_API mat3 inverse_3x3(const mat4& m);

// 求 double 4×4 矩阵左上 3×3 部分的逆矩阵。
ASG_API dmat3 inverse_3x3(const dmat4& m);

// float 矩阵快速求逆，假定矩阵仅由缩放/旋转/平移组成（4×3 形式）。
ASG_API mat4 inverse_4x3(const mat4& m);

// double 矩阵快速求逆，假定矩阵仅由缩放/旋转/平移组成（4×3 形式）。
ASG_API dmat4 inverse_4x3(const dmat4& m);

// 通用 float 4×4 矩阵求逆。
ASG_API mat4 inverse_4x4(const mat4& m);

// 通用 double 4×4 矩阵求逆。
ASG_API dmat4 inverse_4x4(const dmat4& m);

// float 矩阵求逆，自动选择 inverse_4x3（可判定时）否则 inverse_4x4。
ASG_API mat4 inverse(const mat4& m);

// double 矩阵求逆，自动选择 inverse_4x3（可判定时）否则 inverse_4x4。
ASG_API dmat4 inverse(const dmat4& m);

// 计算 float 矩阵行列式。
ASG_API float determinant(const mat4& m);

// 计算 double 矩阵行列式。
ASG_API double determinant(const dmat4& m);

// 将 float 矩阵分解为平移/旋转/缩放（TRS 形式：translate * rotate * scale）。
// 假定矩阵无斜切与透视分量，缩放分量为 0 时返回 false。
ASG_API bool decompose(const mat4& m, vec3& translation, quat& rotation, vec3& scale);

// 将 double 矩阵分解为平移/旋转/缩放。
ASG_API bool decompose(const dmat4& m, dvec3& translation, dquat& rotation, dvec3& scale);

// 将 long double 矩阵分解为平移/旋转/缩放。
ASG_API bool decompose(const ldmat4& m, ldvec3& translation, ldquat& rotation, ldvec3& scale);

// 计算包围 float 投影矩阵所定义视锥体的最小包围球。
ASG_API sphere computeFrustumBound(const mat4& m);

// 计算包围 double 投影矩阵所定义视锥体的最小包围球。
ASG_API dsphere computeFrustumBound(const dmat4& m);

} // namespace asg
