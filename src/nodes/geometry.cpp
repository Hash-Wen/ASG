#include <pls/nodes/geometry.h>

#include <pls/io/input.h>
#include <pls/io/output.h>

#include <utility>

namespace pls
{

namespace
{
// ref_ptr<Data> 三态比较：同指针（含双空）判等；一空一非空；否则递归内容
// 比较（Data::compare 比元数据，Array::compare 追加逐元素内容比较）。
int compare_data(const ref_ptr<Data>& lhs, const ref_ptr<Data>& rhs)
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

// ref_ptr<Object> 三态比较（用于 image/sampler 两个 Object 派生成员）。
int compare_object(const ref_ptr<Object>& lhs, const ref_ptr<Object>& rhs)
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

Geometry::Geometry(const Geometry& rhs, const CopyOp& copyop)
    : Inherit<Node, Geometry>(rhs, copyop),
      vertex_array(copyop(rhs.vertex_array)),
      tex_coord_array(copyop(rhs.tex_coord_array)),
      color_array(copyop(rhs.color_array)),
      normal_array(copyop(rhs.normal_array)),
      indices(copyop(rhs.indices)),
      image(copyop(rhs.image)),
      sampler(copyop(rhs.sampler)),
      material(copyop(rhs.material))
{
}

Geometry::~Geometry()
{
}

ref_ptr<Object> Geometry::clone(const CopyOp& copyop) const
{
    return Geometry::create(*this, copyop);
}

void Geometry::assign(ref_ptr<Data> vertices)
{
    vertex_array = std::move(vertices);
}

const char* Geometry::class_name() const noexcept
{
    return "pls::Geometry";
}

void Geometry::read(Input& input)
{
    Node::read(input);

    // 四个分离数组成员逐个经对象引用读写（nullptr 经预置 id=0 引用处理，
    // 共享引用去重机制与 Group 子节点一致）。
    vertex_array = input.read_object<Data>("vertex_array");
    tex_coord_array = input.read_object<Data>("tex_coord_array");
    color_array = input.read_object<Data>("color_array");
    normal_array = input.read_object<Data>("normal_array");
    indices = input.read_object<Data>("indices");

    // C4 纹理挂载：image/sampler 同样是对象引用读写（可为空）。
    image = input.read_object<Image>("image");
    sampler = input.read_object<Sampler>("sampler");
    // E.3 材质挂载：可为空（回退 image/sampler）。
    material = input.read_object<Material>("material");
}

void Geometry::write(Output& output) const
{
    Node::write(output);

    output.write_object("vertex_array", vertex_array.get());
    output.write_object("tex_coord_array", tex_coord_array.get());
    output.write_object("color_array", color_array.get());
    output.write_object("normal_array", normal_array.get());
    output.write_object("indices", indices.get());

    output.write_object("image", image.get());
    output.write_object("sampler", sampler.get());
    output.write_object("material", material.get());
}

int Geometry::compare(const Object& rhs) const
{
    if (int r = Node::compare(rhs); r != 0)
    {
        return r;
    }

    // 类型相同（Node::compare 已保证）→ 四个分离数组成员逐个比较。
    const auto& other = static_cast<const Geometry&>(rhs);
    if (int r = compare_data(vertex_array, other.vertex_array); r != 0)
    {
        return r;
    }
    if (int r = compare_data(tex_coord_array, other.tex_coord_array); r != 0)
    {
        return r;
    }
    if (int r = compare_data(color_array, other.color_array); r != 0)
    {
        return r;
    }
    if (int r = compare_data(normal_array, other.normal_array); r != 0)
    {
        return r;
    }
    if (int r = compare_data(indices, other.indices); r != 0)
    {
        return r;
    }
    if (int r = compare_object(image, other.image); r != 0)
    {
        return r;
    }
    if (int r = compare_object(sampler, other.sampler); r != 0)
    {
        return r;
    }
    if (int r = compare_object(material, other.material); r != 0)
    {
        return r;
    }
    return 0;
}

} // namespace pls
