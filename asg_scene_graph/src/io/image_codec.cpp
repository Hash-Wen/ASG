// 图片编解码实现（见 image_codec.h 的分工与判据说明）。

#include "image_codec.h"

#include <asg/core/array2d.h>
#include <asg/io/logger.h>

// stb 的**实现**：本文件是本库唯一实例化点（编进 asg.dll）。
// 配置宏与桥仓（asg_data_bridge/src/stb_image_impl.cpp、stb_image_write_impl.cpp）
// 保持一致：默认配置 + WRITE。改这里要同步改那边（否则两份行为会悄悄分叉）。
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image.h>
#include <stb_image_write.h>

// libwebp（`EXT_texture_webp`；依赖说明见 `src/CMakeLists.txt`、归属依据见 `D102`）。
// ⚠️ stb **不认 WebP**（`stb_image.h` 里 `webp` 零命中，实测）⇒ 读写两向都必须走它。
#include <webp/decode.h>
#include <webp/encode.h>

// libktx（`KHR_texture_basisu`）：KTX v2 容器 + Basis Universal（UASTC / ETC1S）编解码。
// ⚠️ stb 同样不认 KTX2（它是容器 + 块压缩）⇒ 两向都必须走 libktx。
// ⚠️ 本仓**只吃 RGBA8**（`Array2D<ubvec4>`）⇒ 读侧一律 `KTX_TTF_RGBA32` 转码，不引入块压缩格式。
#include <ktx.h>

#include <cstdlib> // std::free（libktx 的 WriteToMemory 用 malloc 分配，调用方负责释放）
#include <cstring>

namespace asg::detail
{
namespace
{
// 纹理格式（VkFormat 数值，0 = 未定义；仅作数据描述，backend 侧另有映射）。
// 37 = VK_FORMAT_R8G8B8A8_UNORM —— 与桥仓 read_image.cpp 的 k_rgba8_unorm 同一约定。
constexpr std::uint32_t k_rgba8_unorm = 37;
// 43 = VK_FORMAT_R8G8B8A8_SRGB —— **仅 KTX2 写侧**用：`KHR_texture_basisu` 要求 DFD 的传输函数与
// 用途匹配（色彩数据 ⇒ SRGB，见下 `encode_ktx2`），而 KTX2 的 DFD 由创建时的 `vkFormat` 决定。
constexpr std::uint32_t k_rgba8_srgb = 43;

// stb 的内存输出回调：追加到 vector（PNG 编码用）。
void append_to(std::vector<std::uint8_t>& out, void* /*context*/, void* data, int size)
{
    const auto* first = static_cast<const std::uint8_t*>(data);
    out.insert(out.end(), first, first + static_cast<std::size_t>(size));
}

// stb 要求 C 风格函数指针 ⇒ 桥接（context 传 vector）。
void png_write_callback(void* context, void* data, int size)
{
    append_to(*static_cast<std::vector<std::uint8_t>*>(context), nullptr, data, size);
}

// 解码产物（RGBA8、紧密排列）→ `Image`。两类解码器（stb / libwebp）共用这一步：
// 整块拷贝（不依赖 ubvec4 成员名；stride 恰为 4 ⇒ 布局等同 RGBA8）+ 统一格式标记。
ref_ptr<Image> wrap_rgba8(const std::uint8_t* pixels, int width, int height)
{
    auto storage =
        UBVec4Array2D::create(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
    std::memcpy(storage->data(),
                pixels,
                static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);
    storage->properties.format = k_rgba8_unorm;
    return Image::create(storage);
}
} // namespace

bool is_webp(const void* bytes, std::size_t size)
{
    // 最小 WebP 头 = `RIFF`(4) + 长度(4) + `WEBP`(4) + 一个 chunk ⇒ 不足 12 字节必然不是。
    if (bytes == nullptr || size < 12u)
    {
        return false;
    }
    const auto* p = static_cast<const std::uint8_t*>(bytes);
    return std::memcmp(p, "RIFF", 4u) == 0 && std::memcmp(p + 8, "WEBP", 4u) == 0;
}

bool is_ktx2(const void* bytes, std::size_t size)
{
    // KTX v2 的 12 字节标识：`«KTX 20»\r\n\x1A\n`（« = 0xAB，» = 0xBB）。
    static constexpr std::uint8_t kIdentifier[12] = {0xABu, 'K', 'T', 'X', ' ', '2', '0',
                                                     0xBBu, '\r',  '\n',  0x1Au, '\n'};
    if (bytes == nullptr || size < sizeof(kIdentifier))
    {
        return false;
    }
    return std::memcmp(bytes, kIdentifier, sizeof(kIdentifier)) == 0;
}

namespace
{
// KTX v2 → RGBA8 `Image`。`CHECK_GLTF_BASISU` 让 libktx **按 `KHR_texture_basisu` 的规则校验**
//（宽高 4 的倍数、DFD 色彩空间、orientation / swizzle 等）⇒ 不合规的文件在**这里**就被拒，
// 而不是留一个"解得开、但违反扩展约束"的贴图在场景图里。
ref_ptr<Image> decode_ktx2(const void* bytes, std::size_t size, const char* what)
{
    ktxTexture2* texture = nullptr;
    const ktx_error_code_e created =
        ktxTexture2_CreateFromMemory(static_cast<const ktx_uint8_t*>(bytes),
                                     static_cast<ktx_size_t>(size),
                                     KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT
                                         | KTX_TEXTURE_CREATE_CHECK_GLTF_BASISU_BIT,
                                     &texture);
    if (created != KTX_SUCCESS || texture == nullptr)
    {
        warn("read_gltf: {} 的 KTX2 加载失败（不符合 `KHR_texture_basisu` 约束、或数据非法；"
             "KTX_error_code={}）⇒ 已跳过",
             what, static_cast<int>(created));
        return {};
    }

    // Basis（块压缩）⇒ 必须转码；本仓只吃 RGBA8，故一律 `KTX_TTF_RGBA32`（未压缩 RGBA32 栅格）。
    // 非 Basis 的普通 KTX2（载荷本就是 RGBA8）则无需转码，直接取。
    if (ktxTexture2_NeedsTranscoding(texture))
    {
        const ktx_error_code_e transcoded = ktxTexture2_TranscodeBasis(texture, KTX_TTF_RGBA32, 0u);
        if (transcoded != KTX_SUCCESS)
        {
            warn("read_gltf: {} 的 KTX2 转码到 RGBA32 失败（KTX_error_code={}）⇒ 已跳过",
                 what, static_cast<int>(transcoded));
            ktxTexture2_Destroy(texture);
            return {};
        }
    }

    const ktx_uint32_t width = texture->baseWidth;
    const ktx_uint32_t height = texture->baseHeight;
    if (width == 0u || height == 0u || texture->pData == nullptr)
    {
        warn("read_gltf: {} 的 KTX2 尺寸非法 {}x{} ⇒ 已跳过", what, width, height);
        ktxTexture2_Destroy(texture);
        return {};
    }
    // level 0 / layer 0 / face slice 0 的偏移（单层 2D 贴图恒为 0，但**不假设** —— KTX 允许
    // 层 / 面在基底之前排布）。
    ktx_size_t offset = 0u;
    if (ktxTexture2_GetImageOffset(texture, 0u, 0u, 0u, &offset) != KTX_SUCCESS)
    {
        offset = 0u;
    }

    ref_ptr<Image> image = wrap_rgba8(texture->pData + offset,
                                      static_cast<int>(width),
                                      static_cast<int>(height));
    ktxTexture2_Destroy(texture);
    return image;
}
} // namespace

ref_ptr<Image> decode_image(const void* bytes, std::size_t size, const char* what)
{
    if (bytes == nullptr || size == 0)
    {
        return {};
    }

    // WebP 必须先分流：stb 不支持该容器，喂给它只会失败（不是"解错"，是解不出）。
    if (is_webp(bytes, size))
    {
        int width = 0;
        int height = 0;
        // 简单 API：一步拿到 RGBA8（内部完成 VP8 / VP8L 解码 + alpha 合成）。
        std::uint8_t* webp_pixels =
            WebPDecodeRGBA(static_cast<const std::uint8_t*>(bytes), size, &width, &height);
        if (webp_pixels == nullptr)
        {
            warn("read_gltf: {} 的 WebP 解码失败 ⇒ 已跳过", what);
            return {};
        }
        if (width <= 0 || height <= 0)
        {
            warn("read_gltf: {} 尺寸非法 {}x{} ⇒ 已跳过", what, width, height);
            WebPFree(webp_pixels);
            return {};
        }

        ref_ptr<Image> image = wrap_rgba8(webp_pixels, width, height);
        WebPFree(webp_pixels);
        return image;
    }

    // KTX v2（`KHR_texture_basisu`）同理必须先分流：容器 + 块压缩，stb 完全解不了。
    if (is_ktx2(bytes, size))
    {
        return decode_ktx2(bytes, size, what);
    }

    int width = 0;
    int height = 0;
    int components = 0;
    // 强制 4 通道 RGBA8：glTF 的 PNG/JPEG 可能是 1/2/3 通道，统一到 RGBA8
    //（与 backend 的 TEX_FORMAT_RGBA8_UNORM / ubvec4Array2D 约定一致）。
    stbi_uc* pixels = stbi_load_from_memory(static_cast<const stbi_uc*>(bytes),
                                            static_cast<int>(size),
                                            &width,
                                            &height,
                                            &components,
                                            4);
    if (pixels == nullptr)
    {
        warn("read_gltf: {} 图片解码失败（{}）⇒ 已跳过",
             what,
             stbi_failure_reason() != nullptr ? stbi_failure_reason() : "unknown");
        return {};
    }
    if (width <= 0 || height <= 0)
    {
        warn("read_gltf: {} 尺寸非法 {}x{} ⇒ 已跳过", what, width, height);
        stbi_image_free(pixels);
        return {};
    }

    ref_ptr<Image> image = wrap_rgba8(pixels, width, height);
    stbi_image_free(pixels);
    return image;
}

std::vector<std::uint8_t> encode_png(const Image& image)
{
    std::vector<std::uint8_t> out;

    const std::uint32_t width = image.width();
    const std::uint32_t height = image.height();
    if (image.data == nullptr || width == 0 || height == 0 || image.data->data_pointer() == nullptr)
    {
        warn("write_gltf: 贴图数据为空（{}x{}）⇒ 该贴图已跳过", width, height);
        return out;
    }
    // 只出 RGBA8：其它格式（如桥仓的 float HDR）不在 glTF 纹理的承载范围内。
    if (image.data->value_size() != 4u)
    {
        warn("write_gltf: 贴图每像素 {} 字节（glTF 纹理只承载 RGBA8）⇒ 该贴图已跳过",
             image.data->value_size());
        return out;
    }

    // 实测：校验器**真的解码**图片字节 ⇒ 编码失败必须返回空、由上层跳过（不写半截）。
    const int ok = stbi_write_png_to_func(&png_write_callback,
                                          &out,
                                          static_cast<int>(width),
                                          static_cast<int>(height),
                                          4,
                                          image.data->data_pointer(),
                                          static_cast<int>(width) * 4);
    if (ok == 0)
    {
        warn("write_gltf: PNG 编码失败 ⇒ 该贴图已跳过");
        out.clear();
    }
    return out;
}

std::vector<std::uint8_t> encode_webp(const Image& image)
{
    std::vector<std::uint8_t> out;

    const std::uint32_t width = image.width();
    const std::uint32_t height = image.height();
    if (image.data == nullptr || width == 0 || height == 0 || image.data->data_pointer() == nullptr)
    {
        warn("write_gltf: 贴图数据为空（{}x{}）⇒ 该贴图已跳过", width, height);
        return out;
    }
    if (image.data->value_size() != 4u)
    {
        warn("write_gltf: 贴图每像素 {} 字节（glTF 纹理只承载 RGBA8）⇒ 该贴图已跳过",
             image.data->value_size());
        return out;
    }

    // **无损**（首期唯一档）：像素**逐位保真** ⇒ 既有「往返 / 逐字节确定」断言原样成立，体积仍优于
    // PNG。有损（`WebPEncodeRGBA` + quality）会让 `write→read` 回来的像素变化 ⇒ 判据只能退化成
    // PSNR / 容差 ⇒ 留待出现"真实体积压力"时再议（`planning/texture_webp.md` §4 的体积悖论）。
    // 同 PNG：编码失败必须返回空、由上层跳过（实测：校验器**真的解码**图片字节）。
    std::uint8_t* encoded = nullptr;
    const std::size_t encoded_size =
        WebPEncodeLosslessRGBA(static_cast<const std::uint8_t*>(image.data->data_pointer()),
                               static_cast<int>(width),
                               static_cast<int>(height),
                               static_cast<int>(width) * 4,
                               &encoded);
    if (encoded == nullptr || encoded_size == 0u)
    {
        warn("write_gltf: WebP 编码失败 ⇒ 该贴图已跳过");
        return out;
    }
    out.assign(encoded, encoded + encoded_size);
    WebPFree(encoded);
    return out;
}

std::vector<std::uint8_t> encode_ktx2(const Image& image, bool color_data)
{
    std::vector<std::uint8_t> out;

    const std::uint32_t width = image.width();
    const std::uint32_t height = image.height();
    if (image.data == nullptr || width == 0 || height == 0 || image.data->data_pointer() == nullptr)
    {
        warn("write_gltf: 贴图数据为空（{}x{}）⇒ 该贴图已跳过", width, height);
        return out;
    }
    if (image.data->value_size() != 4u)
    {
        warn("write_gltf: 贴图每像素 {} 字节（glTF 纹理只承载 RGBA8）⇒ 该贴图已跳过",
             image.data->value_size());
        return out;
    }
    // ⚠️ 规范**硬约束**：`pixelWidth` / `pixelHeight` 必须是 4 的倍数 ⇒ 写侧 **fail-closed**。
    // 实测（2026-10-13 探针）：libktx **编得出**非 4 倍数的文件，但任何按该扩展规则校验的读器
    // —— 本仓 `decode_ktx2` 的 `KTX_TEXTURE_CREATE_CHECK_GLTF_BASISU_BIT` —— **读回即拒** ⇒
    // 宁可只留 PNG 回退，绝不产"写得出、合规读器读不进"的非法文件。
    if (width % 4u != 0u || height % 4u != 0u)
    {
        warn("write_gltf: 尺寸 {}x{} 不是 4 的倍数（`KHR_texture_basisu` 硬约束）⇒ 该档只留 PNG 回退",
             width, height);
        return out;
    }

    ktxTextureCreateInfo info{};
    // KTX2 的 DFD 由创建时的 `vkFormat` 决定 ⇒ 色彩数据用 SRGB、非色彩用 UNORM（下面再显式设一次）。
    info.vkFormat = color_data ? k_rgba8_srgb : k_rgba8_unorm;
    info.baseWidth = width;
    info.baseHeight = height;
    info.baseDepth = 1u;
    info.numDimensions = 2u;
    // 实测：规范对 mip 金字塔只是 **SHOULD**，`CHECK_GLTF_BASISU` **不拒**单级 ⇒ 不生成 mip。
    info.numLevels = 1u;
    info.numLayers = 1u;
    info.numFaces = 1u;
    info.isArray = KTX_FALSE;
    info.generateMipmaps = KTX_FALSE;

    // 必须 `ALLOC_STORAGE`：否则下面的 `SetImageFromMemory` 报 `KTX_INVALID_OPERATION`。
    ktxTexture2* texture = nullptr;
    if (ktxTexture2_Create(&info, KTX_TEXTURE_CREATE_ALLOC_STORAGE, &texture) != KTX_SUCCESS || texture == nullptr)
    {
        warn("write_gltf: KTX2 纹理对象创建失败（{}x{}）⇒ 该档只留 PNG 回退", width, height);
        return out;
    }

    // 本仓恒 RGBA8（4 通道）⇒ 像素原样进去、DFD 记 RGBA（与读侧 `KTX_TTF_RGBA32` 对称）。
    // `ktxTexture(...)` 是 libktx 官方的"基类转换"宏（ktxTexture2 / ktxTexture 共享同一段成员布局；
    // 公开头只暴露这个宏，没有 `ktxTexture2_SetImageFromMemory` 的声明）。
    const ktx_size_t pixel_bytes = static_cast<ktx_size_t>(width) * height * 4u;
    const ktx_error_code_e filled = ktxTexture_SetImageFromMemory(
        ktxTexture(texture), 0u, 0u, 0u, static_cast<const ktx_uint8_t*>(image.data->data_pointer()), pixel_bytes);
    if (filled != KTX_SUCCESS)
    {
        warn("write_gltf: KTX2 填充像素失败（{}x{}；KTX_error_code={}）⇒ 该档只留 PNG 回退", width, height,
             static_cast<int>(filled));
        ktxTexture2_Destroy(texture);
        return out;
    }

    // DFD 色彩空间（规范原文：**色彩数据** = BT709 + SRGB；**非色彩** = UNSPECIFIED + LINEAR）。
    // 显式再设一次：不只依赖 `vkFormat` 的默认推导，让"用途 → DFD"的对应关系在代码里可读。
    ktxTexture2_SetPrimaries(texture, color_data ? KHR_DF_PRIMARIES_BT709 : KHR_DF_PRIMARIES_UNSPECIFIED);
    ktxTexture2_SetTransferFunction(texture, color_data ? KHR_DF_TRANSFER_SRGB : KHR_DF_TRANSFER_LINEAR);

    ktxBasisParams params{};
    params.structSize = sizeof(params); // 必填：libktx 靠它判断结构体版本
    params.uastc = KTX_TRUE;            // UASTC（非 ETC1S）：规范允许的两种载荷之一、质量档更高
    params.threadCount = 1u;            // 单线程 + 不开 RDO ⇒ 同输入产物**逐字节确定**（实测）
    params.uastcFlags = KTX_PACK_UASTC_LEVEL_DEFAULT;
    const ktx_error_code_e compressed = ktxTexture2_CompressBasisEx(texture, &params);
    if (compressed != KTX_SUCCESS)
    {
        warn("write_gltf: KTX2 UASTC 压缩失败（KTX_error_code={}）⇒ 该档只留 PNG 回退",
             static_cast<int>(compressed));
        ktxTexture2_Destroy(texture);
        return out;
    }
    // Zstd 超压缩：规范允许 UASTC 的 `supercompressionScheme` 为 None 或 Zstandard，取后者；
    // 必须在压缩**之后**（此前没有可压的载荷）。
    constexpr ktx_uint32_t k_zstd_level = 18u;
    const ktx_error_code_e deflated = ktxTexture2_DeflateZstd(texture, k_zstd_level);
    if (deflated != KTX_SUCCESS)
    {
        warn("write_gltf: KTX2 Zstd 超压缩失败（KTX_error_code={}）⇒ 该档只留 PNG 回退",
             static_cast<int>(deflated));
        ktxTexture2_Destroy(texture);
        return out;
    }

    ktx_uint8_t* bytes = nullptr;
    ktx_size_t size = 0u;
    if (ktxTexture2_WriteToMemory(texture, &bytes, &size) != KTX_SUCCESS || bytes == nullptr || size == 0u)
    {
        warn("write_gltf: KTX2 序列化失败 ⇒ 该档只留 PNG 回退");
        ktxTexture2_Destroy(texture);
        return out;
    }
    out.assign(bytes, bytes + size);
    // ⚠️ 这块缓冲与 `texture` 的生命周期**无关**：`WriteToMemory` 内部用 **malloc** 分配、
    // **调用方负责释放**（libktx `lib/writer2.c` 的函数注释与实现都是证）⇒ 单独 `std::free`，
    // 且 `ktxTexture2_Destroy` 照旧要调（它管的是纹理对象与 `pData`，不含这块序列化字节）。
    std::free(bytes);
    ktxTexture2_Destroy(texture);
    return out;
}

} // namespace asg::detail
