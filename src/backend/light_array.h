#pragma once

// backend 私有共享：**多光源数组**（`LightArray` cbuffer）的布局与打包（v5 G2 收尾）。
//
// 为什么不扩 `LightParams`：它是 **ABI 冻结面**——`pls_light()` 与用户 T1 源按名读那 5 个
// float4（`decisions.md` D82 / D86、`reference/shader_contract.md` §13.1），前 20 floats 的
// 字段名/语义/偏移**不可动**。故多灯数组**另开一个 cbuffer**（`LightParams` 继续供旧
// Blinn-Phong ABI 用；新数组供 `pls_pbr` 的多灯循环用）。
//
// 布局规则（四端同构的**前提**）：**每盏灯恰为整数个 float4，数组元素只有 float4** —— 这
// 继承 `LightParams`（5×float4）已实证的四端同布局。若混入 `float` / `float3` 数组，会踩
// HLSL 与 GLSL std140 步长不同的坑（那才需要专门探针）。**改布局须同步**
// `resources/shaders/pls_abi.hlsli` 与 `pls_abi_gl.hlsli` 的同名 cbuffer（两处逐字对齐）。
//
//   float4 索引        名字                 内容
//   [0]                g_light_counts       (x = dir 数, y = point 数, z = spot 数, w = 保留)
//   [1 .. 4]           g_dir_light[i]       (xyz = 表面→光源单位向量, w = angle_subtended)
//   [5 .. 8]           g_dir_color[i]       (rgb = color × intensity, a = 0)
//   [9 .. 16]          g_point_light[i]     (xyz = 世界位置, w = radius)
//   [17 .. 24]         g_point_color[i]     (rgb = color × intensity, a = 0)
//   [25 .. 28]         g_spot_light[i]      (xyz = 世界位置, w = radius)
//   [29 .. 32]         g_spot_dir[i]        (xyz = 表面→光源单位向量, w = cos(inner_angle))
//   [33 .. 36]         g_spot_color[i]      (rgb = color × intensity, a = cos(outer_angle))
//
// 上限是**有界常量**（前向照明的成本 = 逐片元灯数）：dir 4 / point 8 / spot 4。
// 超出上限的灯**丢弃并告警一次**（不再像旧实现那样静默；见 backlog 2026-09-14 第 2 条）。
//
// 衰减约定（VSG 无 range/衰减字段，故这里定的是 **shader 约定**，不往数据类里加字段）：
//   point: I = (color × intensity) / max(dot(d, d), max(radius², 1e-4))   （d = 灯位置 − 表面位置）
//   spot : 先按 point 衰减，再乘锥形衰减（cosθ 在 cos(outer)→cos(inner) 间平滑过渡）
// 想让灯照得更远 → 提高 `intensity`。
//
// 与 `LightParams` 的关系：环境光与**第一盏**平行光仍照旧写进 `LightParams`（冻结面，供
// `pls_light()`），同时**完整**写进本数组（供 `pls_pbr`）——两处对同一盏灯取同一个
// CPU 归一化后的方向值，故"单盏平行光"的画面与改动前**逐位一致**。

#include <cmath>

#include <pls/app/view.h>
#include <pls/io/logger.h>
#include <pls/maths/vec3.h>
#include <pls/state/light.h>

#include "scene_collect.h"

namespace pls
{
namespace backend
{

inline constexpr int k_dir_light_cap = 4;
inline constexpr int k_point_light_cap = 8;
inline constexpr int k_spot_light_cap = 4;

// float4 下标（与上面布局表、与 shader 的 cbuffer 声明一一对应）。
inline constexpr int k_light_array_counts = 0;
inline constexpr int k_light_array_dir_light = k_light_array_counts + 1;
inline constexpr int k_light_array_dir_color = k_light_array_dir_light + k_dir_light_cap;
inline constexpr int k_light_array_point_light = k_light_array_dir_color + k_dir_light_cap;
inline constexpr int k_light_array_point_color = k_light_array_point_light + k_point_light_cap;
inline constexpr int k_light_array_spot_light = k_light_array_point_color + k_point_light_cap;
inline constexpr int k_light_array_spot_dir = k_light_array_spot_light + k_spot_light_cap;
inline constexpr int k_light_array_spot_color = k_light_array_spot_dir + k_spot_light_cap;
inline constexpr int k_light_array_float4_count = k_light_array_spot_color + k_spot_light_cap;
inline constexpr int k_light_array_floats = k_light_array_float4_count * 4;

// 把**收集到的灯列表**（灯节点 + 世界变换，见 scene_collect.h::collect_lights）打包为帧粒度
// 灯数组（见上方布局表）。**整帧恒定**（同 LightParams），故与 GL 后端的 per-draw 限制无关。
// v5 G2 收尾：位置/方向在此施加世界变换（单位矩阵时与局部值逐位相同）。
inline void pack_light_array(const std::vector<LightInstance>& lights,
                             float (&out)[k_light_array_floats])
{
    for (int i = 0; i < k_light_array_floats; ++i)
    {
        out[i] = 0.0f;
    }

    int dir_count = 0;
    int point_count = 0;
    int spot_count = 0;
    bool overflow = false;

    for (const auto& instance : lights)
    {
        const Light* light = instance.light;
        if (!light)
        {
            continue;
        }
        const float rgb[3] = {light->color.r * light->intensity, light->color.g * light->intensity,
                              light->color.b * light->intensity};

        if (auto* dir = light->cast<DirectionalLight>())
        {
            if (dir_count >= k_dir_light_cap)
            {
                overflow = true;
                continue;
            }
            const int index = dir_count++;
            // 方向：**先转到世界**（随祖先链变换），再与 light_params.h 同式（CPU 归一化 +
            // 默认自顶向下），存**表面→光源**。
            vec3 direction = light_world_direction(dir->direction, instance.world);
            if (dot(direction, direction) > 1e-6f)
            {
                direction = normalize(direction);
            }
            else
            {
                direction = vec3{0.0f, -1.0f, 0.0f};
            }
            float* slot = out + (k_light_array_dir_light + index) * 4;
            slot[0] = -direction.x;
            slot[1] = -direction.y;
            slot[2] = -direction.z;
            slot[3] = dir->angle_subtended;
            float* color = out + (k_light_array_dir_color + index) * 4;
            color[0] = rgb[0];
            color[1] = rgb[1];
            color[2] = rgb[2];
        }
        else if (auto* point = light->cast<PointLight>())
        {
            if (point_count >= k_point_light_cap)
            {
                overflow = true;
                continue;
            }
            const int index = point_count++;
            // 位置：局部 → 世界（含平移）。
            const vec3 position = light_world_position(point->position, instance.world);
            float* slot = out + (k_light_array_point_light + index) * 4;
            slot[0] = position.x;
            slot[1] = position.y;
            slot[2] = position.z;
            slot[3] = point->radius;
            float* color = out + (k_light_array_point_color + index) * 4;
            color[0] = rgb[0];
            color[1] = rgb[1];
            color[2] = rgb[2];
        }
        else if (auto* spot = light->cast<SpotLight>())
        {
            if (spot_count >= k_spot_light_cap)
            {
                overflow = true;
                continue;
            }
            const int index = spot_count++;
            const vec3 position = light_world_position(spot->position, instance.world);
            vec3 direction = light_world_direction(spot->direction, instance.world);
            if (dot(direction, direction) > 1e-6f)
            {
                direction = normalize(direction);
            }
            else
            {
                direction = vec3{0.0f, -1.0f, 0.0f};
            }
            float* slot = out + (k_light_array_spot_light + index) * 4;
            slot[0] = position.x;
            slot[1] = position.y;
            slot[2] = position.z;
            slot[3] = spot->radius;
            float* axis = out + (k_light_array_spot_dir + index) * 4;
            axis[0] = -direction.x; // 表面→光源（与平行光同约定）
            axis[1] = -direction.y;
            axis[2] = -direction.z;
            axis[3] = static_cast<float>(std::cos(static_cast<double>(spot->inner_angle)));
            float* color = out + (k_light_array_spot_color + index) * 4;
            color[0] = rgb[0];
            color[1] = rgb[1];
            color[2] = rgb[2];
            color[3] = static_cast<float>(std::cos(static_cast<double>(spot->outer_angle)));
        }
        // AmbientLight：留在 LightParams（冻结面）里，不进本数组。
    }

    out[k_light_array_counts * 4 + 0] = static_cast<float>(dir_count);
    out[k_light_array_counts * 4 + 1] = static_cast<float>(point_count);
    out[k_light_array_counts * 4 + 2] = static_cast<float>(spot_count);

    // 超上限只告警一次（每帧都报会刷屏）；静默丢弃是旧实现被登记的问题，不能再犯。
    if (overflow)
    {
        static bool warned = false;
        if (!warned)
        {
            warned = true;
            pls::warn("[lights] light count exceeds LightArray capacity (dir {} / point {} / spot {}): "
                      "extra lights are dropped — raise k_*_light_cap (see backend/light_array.h)",
                      k_dir_light_cap, k_point_light_cap, k_spot_light_cap);
        }
    }
}

} // namespace backend
} // namespace pls
