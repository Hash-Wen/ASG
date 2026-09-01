#include <pls/io/read.h>

#include <pls/io/reader_writer.h>

namespace pls
{

ref_ptr<Object> read(const Path& filename, ref_ptr<const Options> options)
{
    // options 为空：无插件可分派，直接返回空（不支持）。
    if (!options) return {};

    // 按注册顺序遍历插件，首个「支持并成功」的即返回；ReadError 与正常对象
    // 同路透传（识别格式但解析出错）；全部不支持则最终返回空。
    for (const auto& reader_writer : options->reader_writers)
    {
        if (auto object = reader_writer->read(filename, options))
        {
            return object;
        }
    }
    return {};
}

} // namespace pls
