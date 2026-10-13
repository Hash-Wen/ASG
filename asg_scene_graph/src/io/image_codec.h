#pragma once

// ---------------------------------------------------------------------------
// 图片编解码（**库内部**，不进公共 API）：glTF `images[]` 的承载形式。
//
// 为什么放在库内：glTF 文件的读写是 io 域的职责（`io/gltf*.cpp`），而 `images` 的三种
//   承载（外部 `uri` / 图片自己的 data URI / `bufferView` + `mimeType`）都要
//   "图片字节 ⇄ asg::Image" 这一步 ⇒ 由 io 域提供，glTF 层不直接碰 stb。
// 分工（2026-10-12 校正，C64）：本文件 = **glTF 内部的 PNG/JPEG 字节**（`images[]` 的三种承载）；
//   **文件层**（HDR 环境图读入 / PNG 落盘写出）= 公共 API `io/image_file.h`（`read_hdr` / `write_png`），
//   **同样在库内**、复用本文件这份 stb 实现 ⇒ **全项目唯一**的 stb 实例化点。
//   ⚠️ v6 `C64`「桥出局」（2026-10-12）：数据桥仓（`asg_data_bridge`）已**整体摘除**、只剩占位
//   ⇒ 原先"桥仓另自带一份 stb 实现（静态库 → exe，用于其贴图解码）"的情形不复存在
//   （那一份随桥一起删了；也再没有"`STBI_*` 配置宏两侧保持一致"的纪律）。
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

// PNG / JPEG / **WebP** / **KTX v2** 字节 → RGBA8 `Image`（**强制 4 通道**）。
// 编解码器按**魔数嗅探**（`RIFF????WEBP` ⇒ libwebp；`«KTX 20»` ⇒ libktx；否则 stb）
// —— 调用方不必先判格式，也不必信 `mimeType`（那是**声明**，不是证据）。
// 失败（数据非法 / 尺寸为 0 / 内存不足 / 不符合所在扩展的约束）⇒ 返回 nullptr 并 warn。
ref_ptr<Image> decode_image(const void* bytes, std::size_t size, const char* what);

// 是否 WebP 魔数（`RIFF` + 第 8~11 字节 `WEBP`）。glTF 层据此选 `mimeType` / 旁路文件扩展名。
bool is_webp(const void* bytes, std::size_t size);

// 是否 KTX v2 魔数（`«KTX 20»\r\n\x1A\n`，12 字节标识）。同上，供 glTF 层选 `mimeType`。
bool is_ktx2(const void* bytes, std::size_t size);

// RGBA8 `Image` → PNG 字节（stb 编码，输出到内存）。
// 输入须为 8 位 RGBA（每像素 4 字节；`Array2D<ubvec4>` 或等价布局）⇒ 否则返回空并 warn。
std::vector<std::uint8_t> encode_png(const Image& image);

// RGBA8 `Image` → **无损** WebP 字节（libwebp，输出到内存）。
// **默认无损**：① 体积仍优于 PNG；② 像素**逐位保真** ⇒ 既有「往返 / 逐字节确定」断言原样成立
//（有损会让 `write→read` 回来的像素变化 ⇒ 判据只能退化成 PSNR，故首期不做有损）。输入同 `encode_png`。
std::vector<std::uint8_t> encode_webp(const Image& image);

// RGBA8 `Image` → **KTX v2**（Basis Universal / **UASTC** + Zstd）字节 —— `KHR_texture_basisu` 的载体。
// ⚠️ 规范**硬约束**：宽高**必须是 4 的倍数** ⇒ 不满足者返回**空**（写侧 fail-closed，只留 PNG 回退，
//    绝不产非法文件）。⚠️ **实测（2026-10-13）**：libktx 编得出非 4 倍数的文件，但按扩展规则校验的
//    读器（本仓读侧的 `CHECK_GLTF_BASISU`）**读回即拒** ⇒ 这个 fail-closed 不是保守，是必需。
//    `color_data` 决定 DFD 色彩空间（规范：**色彩数据** = baseColor / emissive ⇒ `BT709 + SRGB`；
//    **非色彩** = normal / MR / occlusion ⇒ `UNSPECIFIED + LINEAR`）。
// ⚠️ 与 PNG / 无损 WebP **不同，Basis 是有损容器**（UASTC = 固定 8bpp 块压缩）⇒ `write→read` 回来
//    的像素**不可能逐位一致** ⇒ 该档的判据只能是"尺寸 + 容差"，不能沿用逐字节断言。
//    实测该容差可以很紧：4×4 样图往返逐通道最大偏差 **1/255**（`threadCount = 1` + 不开 RDO ⇒
//    同输入两次编码产物**逐字节一致**）。mip 金字塔规范只 SHOULD ⇒ 写单级（读回不被拒，实测）。
std::vector<std::uint8_t> encode_ktx2(const Image& image, bool color_data);

} // namespace asg::detail
