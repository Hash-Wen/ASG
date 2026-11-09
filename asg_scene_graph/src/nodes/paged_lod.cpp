#include <asg/nodes/paged_lod.h>

#include <asg/io/input.h>
#include <asg/io/output.h>

#include <cstdint>
#include <limits>
#include <utility>

namespace asg
{

PagedLOD::PagedLOD(const PagedLOD& rhs, const CopyOp& copyop)
    : Inherit<LOD, PagedLOD>(rhs, copyop),
      database_path(rhs.database_path),
      children_that_cannot_expire(rhs.children_that_cannot_expire),
      disable_external_file_load(rhs.disable_external_file_load),
      filenames(rhs.filenames),
      // 运行时状态不随拷贝延续（新实例 = 未加载），atomic 显式初始化。
      frame_last_traversal(0),
      request_status(0),
      pending(copyop(rhs.pending))
{
}

PagedLOD::~PagedLOD() = default;

ref_ptr<Object> PagedLOD::clone(const CopyOp& copyop) const
{
    return PagedLOD::create(*this, copyop);
}

const char* PagedLOD::class_name() const noexcept
{
    return "asg::PagedLOD";
}

void PagedLOD::add_child(ref_ptr<Node> node, float min_range, float max_range, const std::string& filename)
{
    LOD::add_child(std::move(node), min_range, max_range);
    filenames.push_back(filename);
    child_last_traversal.push_back(0); // 每级计时初值（0 = 从未被选中）
}

std::string PagedLOD::file_path(std::size_t child_index) const
{
    if (child_index >= filenames.size() || filenames[child_index].empty())
    {
        return {};
    }
    if (database_path.empty())
    {
        return filenames[child_index];
    }
    const char last = database_path.back();
    if (last == '/' || last == '\\')
    {
        return database_path + filenames[child_index];
    }
    return database_path + "/" + filenames[child_index];
}

void PagedLOD::read(Input& input)
{
    LOD::read(input);

    input.read_value<std::string>("database_path", database_path);
    input.read_value<std::uint32_t>("children_that_cannot_expire", children_that_cannot_expire);
    input.read_value<bool>("disable_external_file_load", disable_external_file_load);

    std::uint32_t count = 0;
    input.read_value<std::uint32_t>("filename_count", count);
    filenames.resize(count);
    for (auto& filename : filenames)
    {
        input.read_value<std::string>("filename", filename);
    }
}

void PagedLOD::write(Output& output) const
{
    LOD::write(output);

    output.write_value<std::string>("database_path", database_path);
    output.write_value<std::uint32_t>("children_that_cannot_expire", children_that_cannot_expire);
    output.write_value<bool>("disable_external_file_load", disable_external_file_load);

    output.write_value<std::uint32_t>("filename_count", static_cast<std::uint32_t>(filenames.size()));
    for (const auto& filename : filenames)
    {
        output.write_value<std::string>("filename", filename);
    }
}

int PagedLOD::compare(const Object& rhs) const
{
    if (int r = LOD::compare(rhs); r != 0)
    {
        return r;
    }
    const auto& other = static_cast<const PagedLOD&>(rhs);

    if (database_path != other.database_path)
    {
        return database_path < other.database_path ? -1 : 1;
    }
    if (children_that_cannot_expire != other.children_that_cannot_expire)
    {
        return children_that_cannot_expire < other.children_that_cannot_expire ? -1 : 1;
    }
    if (disable_external_file_load != other.disable_external_file_load)
    {
        return disable_external_file_load ? 1 : -1;
    }
    if (filenames.size() != other.filenames.size())
    {
        return filenames.size() < other.filenames.size() ? -1 : 1;
    }
    for (std::size_t i = 0; i < filenames.size(); ++i)
    {
        if (filenames[i] != other.filenames[i])
        {
            return filenames[i] < other.filenames[i] ? -1 : 1;
        }
    }
    return 0;
}

} // namespace asg
