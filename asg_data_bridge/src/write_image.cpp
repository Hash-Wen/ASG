// write_png 实现（见 include/asg_data_bridge/write_image.h）。

#include <asg/db/write_image.h>

#include <asg/core/array2d.h>
#include <asg/io/logger.h>
#include <asg/maths/vec4.h>

#include <stb_image_write.h>

namespace asg::db
{

bool write_png(const asg::Image& image, const asg::Path& filename)
{
    if (!image.data)
    {
        asg::warn("[asg_data_bridge] write_png: image has no data");
        return false;
    }
    // 仅支持 RGBA8（Array2D<ubvec4>）：与读侧解码产物、backend 离屏读回产物一致。
    const auto* pixels = dynamic_cast<const asg::Array2D<asg::ubvec4>*>(image.data.get());
    if (pixels == nullptr)
    {
        asg::warn("[asg_data_bridge] write_png: image data is not Array2D<ubvec4> (RGBA8)");
        return false;
    }

    const int width = static_cast<int>(pixels->width());
    const int height = static_cast<int>(pixels->height());
    if (width <= 0 || height <= 0)
    {
        asg::warn("[asg_data_bridge] write_png: empty image ({}x{})", width, height);
        return false;
    }

    // asg::Path 在 Windows 为宽字符：stb 只吃窄路径，用 string() 转 UTF-8
    //（与读侧 stbi_load 的处理一致）。
    const int written = stbi_write_png(filename.string().c_str(), width, height, 4, pixels->data(),
                                       width * 4);
    if (written == 0)
    {
        asg::error("[asg_data_bridge] write_png failed: '{}'", filename.string());
        return false;
    }
    return true;
}

} // namespace asg::db
