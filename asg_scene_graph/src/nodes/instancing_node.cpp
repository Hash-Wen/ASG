#include <asg/nodes/instancing_node.h>

#include <asg/io/input.h>
#include <asg/io/output.h>

#include <algorithm> // std::min（实例数口径）

namespace asg
{

namespace
{
// 三态内容比较（对齐 `Geometry::compare` 的 `compare_data` 手法）：空 ⇔ 空为等，
// 一空一非空按"空 < 非空"，都非空则委托 `Data::compare`（Array 已实现逐元素比较）。
int compare_array(const ref_ptr<Data>& lhs, const ref_ptr<Data>& rhs)
{
    if (lhs == rhs)
    {
        return 0;
    }
    if (lhs == nullptr)
    {
        return -1;
    }
    if (rhs == nullptr)
    {
        return 1;
    }
    return lhs->compare(*rhs);
}
} // namespace

InstancingNode::InstancingNode(const InstancingNode& rhs, const CopyOp& copyop)
    : Inherit<Group, InstancingNode>(rhs, copyop),
      translations(rhs.translations),
      rotations(rhs.rotations),
      scales(rhs.scales),
      colors(rhs.colors)
{
}

InstancingNode::~InstancingNode()
{
}

std::uint32_t InstancingNode::instance_count() const noexcept
{
    std::uint32_t count = 0u;
    bool first = true;
    const auto fold = [&count, &first](const ref_ptr<Data>& array) {
        if (array == nullptr)
        {
            return;
        }
        const auto size = static_cast<std::uint32_t>(array->value_count());
        count = first ? size : std::min(count, size);
        first = false;
    };
    fold(translations);
    fold(rotations);
    fold(scales);
    fold(colors);
    return count;
}

ref_ptr<Object> InstancingNode::clone(const CopyOp& copyop) const
{
    return InstancingNode::create(*this, copyop);
}

const char* InstancingNode::class_name() const noexcept
{
    return "asg::InstancingNode";
}

void InstancingNode::read(Input& input)
{
    Group::read(input);
    // 四个数组按**对象引用**读写（与 `Geometry` 的四数组同款；nullptr 走 id=0 引用）。
    translations = input.read_object<Data>("translations").cast<Vec3Array>();
    rotations = input.read_object<Data>("rotations").cast<Vec4Array>();
    scales = input.read_object<Data>("scales").cast<Vec3Array>();
    colors = input.read_object<Data>("colors").cast<Vec3Array>();
}

void InstancingNode::write(Output& output) const
{
    Group::write(output);
    output.write_object("translations", translations.get());
    output.write_object("rotations", rotations.get());
    output.write_object("scales", scales.get());
    output.write_object("colors", colors.get());
}

int InstancingNode::compare(const Object& rhs) const
{
    if (int result = Group::compare(rhs); result != 0)
    {
        return result;
    }
    const auto& other = static_cast<const InstancingNode&>(rhs);
    if (int result = compare_array(translations, other.translations); result != 0)
    {
        return result;
    }
    if (int result = compare_array(rotations, other.rotations); result != 0)
    {
        return result;
    }
    if (int result = compare_array(scales, other.scales); result != 0)
    {
        return result;
    }
    return compare_array(colors, other.colors);
}

} // namespace asg
