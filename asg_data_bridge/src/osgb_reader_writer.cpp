#include <asg/db/osgb_reader_writer.h>

#include <asg/db/model.h> // read_osgb

namespace asg::db
{

OsgbReaderWriter::~OsgbReaderWriter() = default;

Result<ref_ptr<Object>> OsgbReaderWriter::read(const Path& filename, ref_ptr<const IoOptions> options) const
{
    // 扩展名判定：不认 ⇒ NotSupported（分发层继续尝试下一个插件）。
    if (!compatible_extension(filename, options.get(), ".osgb", ".osgt"))
    {
        return StatusCode::NotSupported;
    }

    auto node = read_osgb(filename);
    if (!node)
    {
        return Status(StatusCode::ParseError, "read_osgb failed: '" + filename.string() + "'");
    }
    return ref_ptr<Object>(node); // 显式上行转换（ref_ptr<Node> → ref_ptr<Object>，避免隐式转换链）
}

} // namespace asg::db
