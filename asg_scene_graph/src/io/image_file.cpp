// 图像文件 I/O 实现（见 include/asg/io/image_file.h）。
// ⚠️ stb 的**实现**在 `io/image_codec.cpp`（本库唯一实例化点，编进 asg.dll）⇒ 本文件只 include
//    头文件拿声明；**不要**在这里再 define `STB_*_IMPLEMENTATION`（会重复符号）。

#include <asg/io/image_file.h>

#include <asg/core/array2d.h>
#include <asg/io/logger.h>
#include <asg/maths/vec4.h>

#include <stb_image.h>
#include <stb_image_write.h>

#include <cstdint>
#include <fstream>
#include <iterator>
#include <vector>

#include "image_codec.h" // `asg::detail::decode_image`（库内唯一的 stb/WebP/KTX 实例化点）

namespace asg
{

namespace
{
// HDR（float）纹理格式的 VkFormat 数值：109 = `VK_FORMAT_R32G32B32A32_SFLOAT`
//（与 io/image_codec.cpp 里 `k_rgba8_unorm = 37` 同一写法）。
// ⚠️ 该值**仅作数据描述**：消费方 `backend/ibl_cache` 以 `dynamic_cast<Vec4Array2D>` 判定是否是 float
//    数据，**不依赖此数值** ⇒ 即便枚举假设有偏差也不会造成功能错误（本机无 Vulkan 头可逐字校验，如实登记）。
constexpr std::uint32_t k_rgba32f = 109;
} // namespace

ref_ptr<Image> read_hdr(const Path& filename)
{
    int width = 0;
    int height = 0;
    int components = 0;

    // stbi_loadf：HDR 走 float 解码（Radiance 的 RGBE 在此展开为**线性**浮点，不做 tone map）。
    // 路径：stb 只吃窄路径 ⇒ `Path::string()` 转 UTF-8（同读 glTF 贴图的既有处理）。
    float* data = stbi_loadf(filename.string().c_str(), &width, &height, &components, 4);
    if (data == nullptr)
    {
        warn("read_hdr: 解码失败 '{}'（{}）", filename.string(),
             stbi_failure_reason() != nullptr ? stbi_failure_reason() : "unknown");
        return {};
    }
    if (width <= 0 || height <= 0)
    {
        warn("read_hdr: 尺寸非法 {}x{}（'{}'）", width, height, filename.string());
        stbi_image_free(data);
        return {};
    }

    // 拷贝进自建的 Vec4Array2D（接管 stb 内存会有所有权冲突 —— 同贴图解码路径的做法）。
    auto pixels = Vec4Array2D::create(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
    auto* dest = pixels->data();
    const std::size_t count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    for (std::size_t i = 0; i < count; ++i)
    {
        dest[i] = vec4{data[i * 4], data[i * 4 + 1], data[i * 4 + 2], data[i * 4 + 3]};
    }
    stbi_image_free(data);

    pixels->properties.format = k_rgba32f;
    return Image::create(pixels);
}

ref_ptr<Image> read_image_file(const Path& filename)
{
    std::ifstream file(filename.string(), std::ios::binary);
    if (!file)
    {
        warn("read_image_file: 打不开 '{}'", filename.string());
        return {};
    }
    // 整文件读入后交给 `decode_image`：与 glTF 的 `images[]` 走**同一套**解码器
    //（PNG/JPEG/WebP/KTX2 魔数嗅探），桥/示例不必各自引入 stb。
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)),
                                          std::istreambuf_iterator<char>());
    if (bytes.empty())
    {
        warn("read_image_file: 文件为空 '{}'", filename.string());
        return {};
    }
    return detail::decode_image(bytes.data(), bytes.size(), filename.string().c_str());
}

ref_ptr<Image> decode_image(const void* bytes, std::size_t size, const char* what)
{
    return detail::decode_image(bytes, size, what);
}

bool write_png(const Image& image, const Path& filename)
{
    if (image.data == nullptr)
    {
        warn("write_png: image 无数据（'{}'）", filename.string());
        return false;
    }
    // 只支持 RGBA8（`Array2D<ubvec4>`）：与贴图解码产物、backend 离屏读回产物一致。
    const auto* pixels = dynamic_cast<const Array2D<ubvec4>*>(image.data.get());
    if (pixels == nullptr)
    {
        warn("write_png: image 数据不是 Array2D<ubvec4>（RGBA8）⇒ 已跳过（'{}'）", filename.string());
        return false;
    }

    const int width = static_cast<int>(pixels->width());
    const int height = static_cast<int>(pixels->height());
    if (width <= 0 || height <= 0)
    {
        warn("write_png: 空图像 {}x{}（'{}'）", width, height, filename.string());
        return false;
    }

    // stb 只吃窄路径 ⇒ UTF-8 转换；行距显式给 width * 4（RGBA8 紧密排列）。
    const int written = stbi_write_png(filename.string().c_str(), width, height, 4, pixels->data(), width * 4);
    if (written == 0)
    {
        error("write_png: 写盘失败 '{}'", filename.string());
        return false;
    }
    return true;
}

} // namespace asg
