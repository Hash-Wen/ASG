#pragma once

// ---------------------------------------------------------------------------
// Frustum —— 视锥（6 个「法线朝内」的平面，Hessian 法式：`n·x + p >= 0` 为内侧）。
//
// ⚠️ **深度约定（与后端强绑定）**：本项目四端统一 **Reverse-Z + NDC z∈[0,1]**
//    （`RenderEngine` 的 `ZeroToOneNDZ = true`）。因此
//      · 近平面 = `r2`
//      · 远平面 = `r3 - r2`
//    而**不是**教科书 Gribb-Hartmann 的 `r3 + r2` 对称形式（那是 OpenGL 的 z∈[-1,1]）。
//    写错这一项的症状：近处物体被整块剔掉、远处反而全画。
//
// ⚠️ **GPU 与 CPU 共用同一份提取**：`ModernPath::prepare_gpu_cull` 的 `CullParams`
//    与 `scene_collect` 的 CPU 剔除都必须来自 `from_view_proj`，否则同一个相机在两个
//    侧看到的视锥会分叉（一处画、一处不画）。
//
// 为什么用 `double`：倾斜摄影 / ECEF 坐标量级大（几百米到千万米），`float` 平面法式
// 在远平面上会明显抖动。矩阵本身是 `mat4`（float），这里只把**后续运算**提升到 double。
// ---------------------------------------------------------------------------

#include <asg/maths/mat4.h>
#include <asg/maths/plane.h>
#include <asg/maths/sphere.h>
#include <asg/maths/vec3.h>
#include <asg/maths/vec4.h>

#include <array>
#include <cmath>
#include <cstddef>

namespace asg
{

// 平面顺序固定为：left / right / bottom / top / far / near。
class dfrustum
{
public:
    std::array<dplane, 6> planes{};

    // `view_proj` = projection * view（列主序，`value[col][row]`）。
    [[nodiscard]] static dfrustum from_view_proj(const mat4& view_proj) noexcept
    {
        // 取「第 r 行」：`value[0][r], value[1][r], value[2][r], value[3][r]`。
        const auto row = [&view_proj](int r) {
            return std::array<double, 4>{static_cast<double>(view_proj.value[0][r]),
                                         static_cast<double>(view_proj.value[1][r]),
                                         static_cast<double>(view_proj.value[2][r]),
                                         static_cast<double>(view_proj.value[3][r])};
        };
        const auto r0 = row(0);
        const auto r1 = row(1);
        const auto r2 = row(2);
        const auto r3 = row(3);

        std::array<std::array<double, 4>, 6> raw{};
        for (std::size_t i = 0; i < 4; ++i)
        {
            raw[0][i] = r3[i] + r0[i]; // left  : x >= -w
            raw[1][i] = r3[i] - r0[i]; // right : x <=  w
            raw[2][i] = r3[i] + r1[i]; // bottom: y >= -w
            raw[3][i] = r3[i] - r1[i]; // top   : y <=  w
            raw[4][i] = r3[i] - r2[i]; // far   : z <=  w   （Reverse-Z ⇒ 远平面是 r3-r2）
            raw[5][i] = r2[i];         // near  : z >=  0   （Reverse-Z + ZeroToOne ⇒ 近平面是 r2）
        }

        dfrustum f;
        for (std::size_t p = 0; p < 6; ++p)
        {
            double nx = raw[p][0];
            double ny = raw[p][1];
            double nz = raw[p][2];
            double pw = raw[p][3];
            const double len = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (len > 1e-12)
            {
                nx /= len;
                ny /= len;
                nz /= len;
                pw /= len;
            }
            f.planes[p] = dplane(dvec3{nx, ny, nz}, pw);
        }
        return f;
    }

    // 球与视锥是否相交（保守：完全在某一侧之外才判否）。
    [[nodiscard]] bool intersects(const dsphere& s) const noexcept
    {
        return intersect(planes.begin(), planes.end(), s);
    }

    // 转成 GPU 用的 6 个 `vec4`（`CullParams` 的 `g_frustum[6]`）。
    [[nodiscard]] std::array<vec4, 6> to_vec4() const noexcept
    {
        std::array<vec4, 6> out{};
        for (std::size_t i = 0; i < 6; ++i)
        {
            out[i] = vec4{static_cast<float>(planes[i].n.x), static_cast<float>(planes[i].n.y),
                          static_cast<float>(planes[i].n.z), static_cast<float>(planes[i].p)};
        }
        return out;
    }
};

} // namespace asg
