#include <asg/io/write.h>

#include <asg/io/reader_writer.h>

namespace asg
{

bool write(ref_ptr<Object> object, const Path& filename, ref_ptr<const IoOptions> options)
{
    // options 为空：无插件可分派，直接失败。
    if (!options) return false;

    // 按注册顺序遍历插件，首个成功写出的即返回 true；全部不支持/失败则 false。
    for (const auto& reader_writer : options->reader_writers)
    {
        if (reader_writer->write(object.get(), filename, options))
        {
            return true;
        }
    }
    return false;
}

} // namespace asg
