#pragma once

// ---------------------------------------------------------------------------
// 图片写出（roadmap_v4 F.1 对拍基建）：把内存里的 pls::Image（RGBA8）写成 PNG。
//
// 与读侧对称——AssimpReaderWriter 内用 stb_image 解码贴图，这里用 stb_image_write
// 补上数据桥的写侧能力，供 tools/scene_diff 落盘各后端的离屏渲染结果做像素对拍。
// 命名空间 pls_data_bridge::，不并入 pls::。
// ---------------------------------------------------------------------------

#include <pls/io/path.h>
#include <pls/state/image.h>

namespace pls_data_bridge
{

// 把 image（须为 RGBA8，即 data 为 Array2D<ubvec4>）写成 PNG 文件（覆盖已存在文件）。
// 成功返回 true；无数据 / 非 RGBA8 / 写盘失败返回 false（失败原因经 pls Logger 输出）。
bool write_png(const pls::Image& image, const pls::Path& filename);

} // namespace pls_data_bridge
