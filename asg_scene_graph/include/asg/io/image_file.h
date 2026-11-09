#pragma once

// ---------------------------------------------------------------------------
// 图像文件 I/O（asg 公共 API，io 域）：把「资产文件 ⇄ asg::Image」这一步收进库本体。
//   - read_hdr ：Radiance `.hdr`（应为 2:1 等距柱状）→ `Vec4Array2D`（float RGBA，**线性、不 clamp**）
//                 ⇒ `AmbientLight::environment_image` 的输入，由 `backend/ibl_cache` 烘三张图（D89）；
//   - write_png：RGBA8 `Image` → PNG 文件（四端对拍落盘 / 调试出图）。
//
// ⚠️ **为什么在库内**（2026-10-12 从数据桥迁入，v6 C64）：这两件事**与 assimp 无关**，却是
//    **四端对拍基建**与 **IBL** 的公共前置；留在数据桥里会导致「桥一关，四端对拍门禁全没」
//    （C63 的代价）。迁入后数据桥回归本职：只做（非 glTF）模型导入。
//
// stb 的**实现**仍在 `src/io/image_codec.cpp`（本库**唯一**实例化点，编进 `asg.dll`）⇒ 本文件只是
// 把其中的能力开成公共入口：**不新增依赖、不新增实例化点**。
// 判据（2026-10-12 更新）：数据桥已**整体摘除**（v6 `C64`）⇒ `gpu_rg_*`（落盘对拍）与带 `--env`
//   的档在**只吃 glTF 的常态配置**下全绿 —— 它们不再依赖任何外部数据桥（已无"关桥"配置可言）。
// ---------------------------------------------------------------------------

#include <asg/export.h>
#include <asg/io/path.h>
#include <asg/state/image.h>

#include <cstddef>

namespace asg
{

// 读 Radiance HDR（`.hdr` / `.pic`）→ `Vec4Array2D`（float RGBA，**线性 HDR、不 clamp**：太阳附近的
// 亮度可达几十上百，clamp 会毁掉 HDR 的意义）。约定输入为 **2:1 等距柱状**（DG 的 sphere-map 输入按
// UV 线性映射方向，默认 row 0 = +Y = 天顶）。
// 失败（文件缺失 / 解码失败 / 尺寸非法）⇒ 返回空 `ref_ptr` + warn（不抛）。
// ⚠️ stb 只吃窄路径 ⇒ 内部经 `Path::string()`（UTF-8）转换。
[[nodiscard]] extern ASG_API ref_ptr<Image> read_hdr(const Path& filename);

// **常见位图文件**（PNG / JPEG / WebP / KTX2，按魔数嗅探）→ RGBA8 `Image`。
// 与 glTF 内部贴图解码走同一套实现（`io/image_codec.cpp` 的 `decode_image`）⇒ 格式支持一致。
// 用途：外部格式读器（如数据桥的 OBJ/MTL `map_Kd`）需要按路径读贴图，而 `read_hdr` 只收 `.hdr`。
[[nodiscard]] extern ASG_API ref_ptr<Image> read_image_file(const Path& filename);

// 从**内存字节**解码图片（PNG / JPEG / WebP / KTX2，按魔数嗅探）→ RGBA8 `Image`。
// 与 `read_image_file` 同一套实现；用于**内嵌图片**（glTF 的 bufferView / OSGB `Image` 的内嵌 JPEG）。
// `what` 仅用于失败日志（如文件名或来源描述）；失败 ⇒ 空 `ref_ptr` + warn。
[[nodiscard]] extern ASG_API ref_ptr<Image> decode_image(const void* bytes, std::size_t size, const char* what);

// 把 RGBA8 `Image`（`Array2D<ubvec4>`）写成 PNG 文件（**覆盖**已存在文件）。
// 非 RGBA8 / 空数据 / 写盘失败 ⇒ 返回 false 并输出日志（不抛）。
[[nodiscard]] extern ASG_API bool write_png(const Image& image, const Path& filename);

} // namespace asg
