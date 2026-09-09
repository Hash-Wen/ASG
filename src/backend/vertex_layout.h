#pragma once

// backend 私有共享：interleaved 顶点布局常量（pos+uv+color+normal+slice 单 vertex buffer）。
// 对齐 DG 官方 Tutorial03 的单缓冲交错布局 + Tutorial05/09 的 texture array slice 属性，
// 绕开 DG GL 后端多 BufferSlot attribute 绑定 bug 与 per-draw 换纹理缺陷。
//
// stride 与各 attribute offset 在 scene_pipeline（PSO InputLayout，AUTO offset 隐式对齐）
// 与 geometry_cache（ensure_interleaved_buffer 打包）两处共用，不得漂移。
// 顶点格式（E.4 起含 normal）：pos vec3(0,12B) + uv vec2(12,8B) + color vec3(20,12B)
// + normal vec3(32,12B) + slice float(44,4B)。

#include <cstdint>

namespace pls
{

inline constexpr std::uint32_t k_vertex_stride = 48; // 12(pos) + 8(uv) + 12(color) + 12(normal) + 4(slice)
inline constexpr std::uint32_t k_pos_offset = 0;
inline constexpr std::uint32_t k_uv_offset = 12;
inline constexpr std::uint32_t k_color_offset = 20;
inline constexpr std::uint32_t k_normal_offset = 32;
inline constexpr std::uint32_t k_slice_offset = 44;

} // namespace pls
