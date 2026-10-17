#include <asg/io/read.h>

#include <asg/io/reader_writer.h>

namespace asg
{

Result<ref_ptr<Object>> read(const Path& filename, ref_ptr<const IoOptions> options)
{
    // options 为空：无插件可分派，直接返回 NotSupported。
    if (!options) return StatusCode::NotSupported;

    // 按注册顺序遍历插件：
    //   - Ok → 返回成功结果；
    //   - Err(NotSupported) → 插件不处理该格式，继续尝试下一插件；
    //   - Err(其他码) → 识别格式但解析出错，停止并透传。
    for (const auto& reader_writer : options->reader_writers)
    {
        auto result = reader_writer->read(filename, options);
        if (result.is_ok()) return result;
        if (result.status().code() != static_cast<int>(StatusCode::NotSupported)) return result;
    }
    return StatusCode::NotSupported;
}

} // namespace asg
