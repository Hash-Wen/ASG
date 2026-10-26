#pragma once

// ---------------------------------------------------------------------------
// 阴影数学（v7 阴影 `S2b-2`）—— **纯函数**，无设备依赖、可单测。
//
// 为什么单独一个头：有向光在我们的数据模型里只有**方向向量**（`DirectionalLight`
// 没有位置、没有欧拉角），而阴影图需要"光空间的正交视图矩阵"。
// 这一段的正确性直接决定阴影位置对不对，所以：
//   1. 与渲染代码解耦（不涉及 DG / 上下文 / 缓冲）；
//   2. 自造正交基时**显式处理退化**（光方向与 up 平行）；
//   3. 正交范围取**场景包围球**投影到光空间后的 AABB ⇒ 不需要相机视锥、也不怕场景偏移。
//
// 参考路线（`docs/planning/shadows.md` §4）：单级、只做有向光。
// ---------------------------------------------------------------------------

#include <asg/maths/mat4.h>
#include <asg/maths/vec3.h>

#include <algorithm>
#include <cmath>

namespace asg
{
namespace backend
{

// 阴影图正交投影的覆盖范围（世界单位）。由调用方按场景包围球半径给出。
struct ShadowExtent
{
    float radius = 1.0f; // 场景包围球半径（世界单位）
};

// 造一个"看向 dir"的正交基：返回 (right, up)。
//
// `dir` = 光**传播方向**（从光源射出）。取 `up` 时若 `dir` 与标准 up 平行（|dot| > 0.99）
// 就换另一个轴 —— 否则叉积退化成零向量，视图矩阵整行变 0（阴影全错、且不报错）。
inline void shadow_basis(const vec3& dir, vec3& right, vec3& up)
{
    const vec3 forward = normalize(dir);
    const vec3 world_up = (std::fabs(forward.y) > 0.99f) ? vec3{0.0f, 0.0f, 1.0f}
                                                         : vec3{0.0f, 1.0f, 0.0f};
    right = normalize(cross(world_up, forward));
    up = cross(forward, right);
}

// 光空间的正交视图投影矩阵（列主序，与 `mat4` 约定一致：`clip = vp * world`）。
//
// 做法：把 `center`（场景包围球心）当作光照相机的目标点，相机沿 `-dir` 方向后退 `radius * 2`，
// 正交范围取 `[-radius, radius]`（xy）与 `[0, radius * 4]`（深度）⇒ 场景一定落在裁剪体内。
inline mat4 shadow_view_proj(const vec3& dir, const vec3& center, const ShadowExtent& extent)
{
    vec3 right{};
    vec3 up{};
    shadow_basis(dir, right, up);

    const vec3 forward = normalize(dir);              // 光传播方向
    const vec3 eye = center - forward * (extent.radius * 2.0f); // 相机在光源侧往回退

    // 视图矩阵（右乘约定：world → view）：
    //   [ right.x right.y right.z -dot(right, eye) ]
    //   [ up.x    up.y    up.z    -dot(up, eye)    ]
    //   [ -f.x    -f.y    -f.z     dot(f, eye)     ]
    //   [ 0       0       0        1               ]
    mat4 view{};
    view.value[0][0] = right.x;
    view.value[1][0] = right.y;
    view.value[2][0] = right.z;
    view.value[3][0] = -dot(right, eye);
    view.value[0][1] = up.x;
    view.value[1][1] = up.y;
    view.value[2][1] = up.z;
    view.value[3][1] = -dot(up, eye);
    view.value[0][2] = -forward.x;
    view.value[1][2] = -forward.y;
    view.value[2][2] = -forward.z;
    view.value[3][2] = dot(forward, eye);
    view.value[0][3] = 0.0f;
    view.value[1][3] = 0.0f;
    view.value[2][3] = 0.0f;
    view.value[3][3] = 1.0f;

    // 正交投影：D3D/VK 风格深度 [0,1]（DG 四端统一按此约定）。
    const float r = std::max(extent.radius, 1e-3f);
    const float near_z = 0.0f;
    const float far_z = r * 4.0f;
    mat4 proj{};
    proj.value[0][0] = 1.0f / r;
    proj.value[1][1] = 1.0f / r;
    // ⚠️ 右手系：相机看向 **−Z** ⇒ 可见点的 `z_view` 是**负**的，`z` 行必须带负号。
    // 写反的表现：整张阴影图深度为负、全部被判在近平面前面 ⇒ **一片空白且不报错**
    //（本单测就是靠 `z ∈ [0,1]` 与"越靠近光源 z 越小"两条断言把它抓住的）。
    proj.value[2][2] = -1.0f / (far_z - near_z);
    proj.value[3][2] = -near_z / (far_z - near_z);
    proj.value[3][3] = 1.0f;

    return proj * view;
}

} // namespace backend
} // namespace asg
