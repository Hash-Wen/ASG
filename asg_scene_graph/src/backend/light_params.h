#pragma once

// backend 私有共享：把 View 上的 Light 列表打包为**帧粒度**灯参（20 floats）。
// 双轨共用（现代端与 GL 端读同一份 cbuffer 布局），与 resources/shaders/record.hlsl 的
// cbuffer LightParams 严格对齐，不得漂移：
//   [0..3]   g_ambient     (rgb = color×intensity)
//   [4..7]   g_directional (rgb = color×intensity)
//   [8..11]  g_dir.xyz     = 表面→光源单位方向（DirectionalLight.direction 取反）
//   [12..15] g_view_pos.xyz = 相机世界位置（spec）
//   [16..19] g_spec.x      = 高光幂（shininess）
//
// 灯参是帧粒度 uniform（整帧恒定）——DG GL 后端对「draw 之间不变」的 uniform 读取正常，
// 故不参与 F.2 分叉（§8.5 失效的是 per-draw 变化）。

#include <asg/app/camera.h>
#include <asg/app/view.h>
#include <asg/maths/transform.h>
#include <asg/maths/vec3.h>
#include <asg/state/light.h>

#include "scene_collect.h"

namespace asg
{
namespace backend
{

// 打包**单灯参**（`LightParams`，20 floats）。注意这是 **ABI 冻结面**：字段名/偏移不可动
//（`pls_light()` 与 T1 用户源按名读；D82/D86）。语义 = "环境光 + **第一盏**平行光"，
// 多灯走 `pack_light_array`。
// v5 G2 收尾：入参改为**收集结果**（灯节点 + 世界变换），平移/旋转语义见 state/light.h。
// `view` 仍需要（取相机世界位置填 `g_view_pos`）。
inline void pack_light_params(const View& view, const std::vector<LightInstance>& lights,
                              float (&out)[20])
{
    for (int i = 0; i < 20; ++i)
    {
        out[i] = 0.0f;
    }
    // 默认：无环境灯 → 环境白光 1（等价旧「无光照」输出，既有示例不回退）。
    out[0] = out[1] = out[2] = 1.0f;
    out[3] = 1.0f;
    out[16] = 32.0f; // 默认 shininess

    bool has_ambient = false;
    bool has_directional = false;
    for (const auto& instance : lights)
    {
        const Light* light = instance.light;
        if (!light)
        {
            continue;
        }
        const float irradiance[3] = {light->color.r * light->intensity, light->color.g * light->intensity,
                                     light->color.b * light->intensity};
        if (auto* ambient = light->cast<AmbientLight>())
        {
            out[0] = irradiance[0];
            out[1] = irradiance[1];
            out[2] = irradiance[2];
            has_ambient = true;
        }
        else if (auto* directional = light->cast<DirectionalLight>())
        {
            out[4] = irradiance[0];
            out[5] = irradiance[1];
            out[6] = irradiance[2];
            // 方向随祖先链变换（局部 → 世界）；单位矩阵时该结果与局部值逐位相同。
            asg::vec3 direction = light_world_direction(directional->direction, instance.world);
            if (asg::dot(direction, direction) > 1e-6f)
            {
                direction = asg::normalize(direction);
            }
            else
            {
                direction = asg::vec3{0.0f, -1.0f, 0.0f}; // 默认自顶向下
            }
            out[8] = -direction.x; // 表面→光源
            out[9] = -direction.y;
            out[10] = -direction.z;
            has_directional = true;
        }
    }
    // 显式给了灯但没给环境光：压低调子避免纯黑。
    if (has_directional && !has_ambient)
    {
        out[0] = out[1] = out[2] = 0.15f;
    }

    // 相机位置（spec 的视线向量）。LookAt 策略暴露 eye；非 LookAt 则用原点。
    if (view.camera())
    {
        if (const auto* look_at = view.camera()->view_matrix()->cast<LookAt>())
        {
            out[12] = look_at->eye.x;
            out[13] = look_at->eye.y;
            out[14] = look_at->eye.z;
        }
    }
}

} // namespace backend
} // namespace asg
