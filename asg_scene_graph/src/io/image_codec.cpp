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

#include <cstring>

namespace asg::detail
{
namespace
{
// 纹理格式（VkFormat 数值，0 = 未定义；仅作数据描述，backend 侧另有映射）。
// 37 = VK_FORMAT_R8G8B8A8_UNORM —— 与桥仓 read_image.cpp 的 k_rgba8_unorm 同一约定。
constexpr std::uint32_t k_rgba8_unorm = 37;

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
} // namespace

ref_ptr<Image> decode_image(const void* bytes, std::size_t size, const char* what)
{
    if (bytes == nullptr || size == 0)
    {
        return {};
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

    auto storage =
        UBVec4Array2D::create(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
    // 整块拷贝：不依赖 ubvec4 的成员名（stride 恰为 4 ⇒ 布局等同 RGBA8）。
    std::memcpy(storage->data(),
                pixels,
                static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);
    stbi_image_free(pixels);
    storage->properties.format = k_rgba8_unorm;
    return Image::create(storage);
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

} // namespace asg::detail
