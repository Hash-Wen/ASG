#pragma once

// ---------------------------------------------------------------------------
// backend 私有共享：**天空盒背景 pass** 的帧粒度参数（**布局真源**）
//
// 与 `light_params.h` / `light_array.h` **同构**：本文件是 cbuffer 布局的唯一真源，与
// `resources/shaders/sky.hlsl` 的 `cbuffer SkyParams` 严格对齐 —— 改这里必须同步改那里
//（名字真源在 `shader_contract.h` 的 `k_sky_params`，勿在别处另起字符串）。
//
// 内容：**逆(视图 × 投影)**，4×4 列主序 = 16 floats = **64 字节**。
//
// 为什么另开 cbuffer 而不扩 `SceneAttribs`（同 `LightArray` 的先例）：
//   ① 不动既有面 = 零回归风险；
//   ② `SceneAttribs` 被所有 VS 声明（含 T2 用户源），扩它会改变"cbuffer 大小"这件事的语义面。
//
// 为什么需要逆矩阵：背景必须**跟随相机**（否则转相机时天空不动，很怪），而"每个像素的世界
// 空间方向"只能由逆变换反算。备选方案（传相机基向量 + tan(fov/2)）要拆相机、还要自己处理
// aspect；逆矩阵既简单又**只用现成量** —— `FrameInput::view_proj` 本来就每帧在算
//（`record_traversal.cpp`：`camera->projection_matrix() * camera->view_transform()`）。
// ---------------------------------------------------------------------------

#include <cstddef>

#include <pls/maths/mat4.h>
#include <pls/maths/transform.h> // pls::inverse

namespace pls
{
namespace backend
{

// SkyParams 的 float 数（4×4 列主序）。
inline constexpr std::size_t k_sky_params_floats = 16;

// 由帧的 `view_proj`（= projection × view，列主序）填入**逆矩阵**。
//
// ⚠️ 写出的顺序为 **列主序**（`value[col][row]` → 扁平 `c*4+r`）—— 与 HLSL cbuffer 里
//    `float4x4` 的默认 `column_major` 一致。这条错了不会编译失败，只会**天空转错方向**，
//    所以在此显式写清（`mat4` 的存储就是列主序 `value[c][r]`，见 `light_params.h` 的用法）。
//
// 相机缺失时调用方传单位阵即可（背景退化为固定朝向，不崩）。
inline void pack_sky_params(const pls::mat4& view_proj, float* out)
{
    const pls::mat4 inv = pls::inverse(view_proj);
    for (int c = 0; c < 4; ++c)
    {
        for (int r = 0; r < 4; ++r)
        {
            out[c * 4 + r] = inv.value[c][r];
        }
    }
}

} // namespace backend
} // namespace pls
