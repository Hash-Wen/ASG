#include <pls/state/image.h>

#include <pls/io/input.h>
#include <pls/io/output.h>

#include <utility>

namespace pls
{

namespace
{
// ref_ptr<Data> 三态比较（与 Geometry::compare 内联辅助同语义，state 域自持
// 一份，不跨域共享私有实现）。命名与 geometry.cpp 的同名辅助刻意区分：Unity
// Build 下两个 .cpp 会合并进同一翻译单元，匿名命名空间内的同名函数会冲突。
int compare_image_data(const ref_ptr<Data>& lhs, const ref_ptr<Data>& rhs)
{
    if (lhs == rhs)
    {
        return 0;
    }
    if (!lhs)
    {
        return -1;
    }
    if (!rhs)
    {
        return 1;
    }
    return lhs->compare(*rhs);
}
} // namespace

Image::Image(ref_ptr<Data> in_data) : data(std::move(in_data))
{
    if (data)
    {
        // 对齐 VSG 构造函数：format 从 Data properties 继承（裁剪 Vulkan
        // 资源字段初始化与 RGB→RGBA remap，见 04_state_mapping.md）。
        format = data->properties.format;
    }
}

Image::Image(const Image& rhs, const CopyOp& copyop)
    : Inherit<Object, Image>(rhs, copyop),
      data(copyop(rhs.data)),
      format(rhs.format)
{
}

Image::~Image()
{
}

ref_ptr<Object> Image::clone(const CopyOp& copyop) const
{
    return Image::create(*this, copyop);
}

const char* Image::class_name() const noexcept
{
    return "pls::Image";
}

void Image::read(Input& input)
{
    Object::read(input);

    input.read_value<uint32_t>("format", format);
    data = input.read_object<Data>("data");
}

void Image::write(Output& output) const
{
    Object::write(output);

    output.write_value<uint32_t>("format", format);
    output.write_object("data", data.get());
}

int Image::compare(const Object& rhs) const
{
    if (int r = Object::compare(rhs); r != 0)
    {
        return r;
    }

    // Object::compare 已保证同类型 → data 三态比较 + format 数值比较。
    const auto& other = static_cast<const Image&>(rhs);
    if (int r = compare_image_data(data, other.data); r != 0)
    {
        return r;
    }
    if (format != other.format)
    {
        return format < other.format ? -1 : 1;
    }
    return 0;
}

} // namespace pls
