// read_hdr 实现（见 include/pls_data_bridge/read_image.h）。

#include <pls_data_bridge/read_image.h>

#include <pls/core/array2d.h>
#include <pls/io/logger.h>
#include <pls/maths/vec4.h>

#include <stb_image.h>

namespace pls_data_bridge
{

namespace
{
// HDR（float）纹理格式的 VkFormat 数值：按 Vulkan `VkFormat` 枚举序号为 109，对应
// `VK_FORMAT_R32G32B32A32_SFLOAT`（同 `k_rgba8_unorm = 37` 的写法）。
// ⚠️ 该值**仅作数据描述**：消费方 `backend/ibl_cache` 用 `dynamic_cast<Vec4Array2D>` 判定 float
// 数据，**不依赖此数值** ⇒ 即便枚举假设有偏差也不会造成功能错误（与 k_rgba8_unorm 的
// "backend 据此映射格式"不同）。本机无 Vulkan 头可逐字校验，故明确登记此边界。
constexpr uint32_t k_rgba32f = 109;
} // namespace

pls::ref_ptr<pls::Image> read_hdr(const pls::Path& filename)
{
    int width = 0;
    int height = 0;
    int components = 0;

    // stbi_loadf：HDR 走 float 解码（Radiance 的 RGBE 在此展开为线性浮点，**不**做 tone map）。
    // 路径：pls::Path 在 Windows 为宽字符，stb 只吃窄路径 → string() 转 UTF-8（同写侧的既有处理）。
    float* data = stbi_loadf(filename.string().c_str(), &width, &height, &components, 4);
    if (data == nullptr)
    {
        pls::warn("[pls_data_bridge] read_hdr failed: '{}': {}", filename.string(),
                  stbi_failure_reason() ? stbi_failure_reason() : "unknown");
        return {};
    }
    if (width <= 0 || height <= 0)
    {
        pls::warn("[pls_data_bridge] read_hdr: degenerate size {}x{} in '{}'", width, height,
                  filename.string());
        stbi_image_free(data);
        return {};
    }

    // 拷贝进 Vec4Array2D（自建，避免接管 stb 内存的所有权冲突 —— 同贴图路径的做法）。
    auto pixels = pls::Vec4Array2D::create(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
    auto* dest = pixels->data();
    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    for (size_t i = 0; i < count; ++i)
    {
        dest[i] = pls::vec4{data[i * 4], data[i * 4 + 1], data[i * 4 + 2], data[i * 4 + 3]};
    }
    stbi_image_free(data);

    pixels->properties.format = k_rgba32f;
    return pls::Image::create(pixels);
}

} // namespace pls_data_bridge
