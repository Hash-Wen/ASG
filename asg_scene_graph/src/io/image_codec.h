#pragma once

// ---------------------------------------------------------------------------
// 图片编解码（**库内部**，不进公共 API）：glTF `images[]` 的承载形式。
//
// 为什么放在库内：glTF 文件的读写是 io 域的职责（`io/gltf*.cpp`），而 `images` 的三种
//   承载（外部 `uri` / 图片自己的 data URI / `bufferView` + `mimeType`）都要
//   "图片字节 ⇄ asg::Image" 这一步 ⇒ 由 io 域提供，glTF 层不直接碰 stb。
// 与桥仓的分工：桥（asg_data_bridge）管**外部文件层**（HDR/IBL 读入、对拍落盘写入）；
//   本文件只管 **glTF 内部的 PNG/JPEG 字节**。两侧各持一份 stb 实现 —— 一份编进
//   `asg.dll`、一份进静态库（被 exe 链入），分处**两个模块** ⇒ 不会重复符号 ✓；
//   纪律：`STBI_*` 配置宏两侧保持一致。
//
// 判据（**实测** 2026-09-25，官方校验器 2.0.0-dev.3.10）：
//   - `images[].uri` **允许** `data:image/png;base64,…`（与 buffer 的 data URI 规则不同）；
//   - `bufferView` 形态**必须**带 `mimeType`（缺 ⇒ 2 error）；
//   - 非法图片字节 ⇒ 校验器**真的解码**并报 1 error ⇒ 故编码失败必须**跳过**，不能写半截。
// ---------------------------------------------------------------------------

#include <asg/state/image.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace asg::detail
{

// PNG/JPEG 字节 → RGBA8 `Image`（stb 解码，**强制 4 通道**）。
// 失败（数据非法 / 尺寸为 0 / 内存不足）⇒ 返回 nullptr 并 warn（`what` 用于日志定位）。
ref_ptr<Image> decode_image(const void* bytes, std::size_t size, const char* what);

// RGBA8 `Image` → PNG 字节（stb 编码，输出到内存）。
// 输入须为 8 位 RGBA（每像素 4 字节；`Array2D<ubvec4>` 或等价布局）⇒ 否则返回空并 warn。
std::vector<std::uint8_t> encode_png(const Image& image);

} // namespace asg::detail
