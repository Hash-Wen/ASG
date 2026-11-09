#include <asg/nodes/geometry.h>

#include <asg/io/input.h>
#include <asg/io/output.h>
#include <asg/nodes/shape.h> // Shape 完整类型：read_object<Shape> / shape 字段序列化

#include <utility>

namespace asg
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
      joints_array(copyop(rhs.joints_array)),
      weights_array(copyop(rhs.weights_array)),
      morph(copyop(rhs.morph)),
      receive_shadow(rhs.receive_shadow),
      image(copyop(rhs.image)),
      sampler(copyop(rhs.sampler)),
      material(copyop(rhs.material)),
      shape(copyop(rhs.shape))
{
}

Geometry::Geometry() = default;

Geometry::~Geometry()
{
}

ref_ptr<Object> Geometry::clone(const CopyOp& copyop) const
{
    return Geometry::create(*this, copyop);
}

Geometry& Geometry::operator=(const Geometry& rhs)
{
    if (this != &rhs)
    {
        // 基类赋值（Node → Asset → Object；ref_count 不拷贝，由各基类 operator= 保证）。
        Node::operator=(rhs);
        vertex_array = rhs.vertex_array;
        tex_coord_array = rhs.tex_coord_array;
        color_array = rhs.color_array;
        normal_array = rhs.normal_array;
        indices = rhs.indices;
        joints_array = rhs.joints_array;
        weights_array = rhs.weights_array;
        morph = rhs.morph;
        receive_shadow = rhs.receive_shadow;
        image = rhs.image;
        sampler = rhs.sampler;
        material = rhs.material;
        shape = rhs.shape; // 此处 Shape 完整（本 TU include shape.h）
    }
    return *this;
}

void Geometry::assign(ref_ptr<Data> vertices)
{
    vertex_array = std::move(vertices);
}

const char* Geometry::class_name() const noexcept
{
    return "asg::Geometry";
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

    // v7 `V7.5` 蒙皮 / morph / 阴影（与拷贝构造同步：漏了会导致 ascii/binary 往返丢数据）。
    joints_array = input.read_object<Data>("joints_array");
    weights_array = input.read_object<Data>("weights_array");
    morph = input.read_object<MorphData>("morph");
    input.read_value<bool>("receive_shadow", receive_shadow);

    // C4 纹理挂载：image/sampler 同样是对象引用读写（可为空）。
    image = input.read_object<Image>("image");
    sampler = input.read_object<Sampler>("sampler");
    // E.3 材质挂载：可为空（回退 image/sampler）。
    material = input.read_object<Material>("material");
    // 形状参数（glTF 2.1 boundingVolume）：可为空（无形状声明 ⇒ AABB 兜底）。
    shape = input.read_object<Shape>("shape");
}

void Geometry::write(Output& output) const
{
    Node::write(output);

    output.write_object("vertex_array", vertex_array.get());
    output.write_object("tex_coord_array", tex_coord_array.get());
    output.write_object("color_array", color_array.get());
    output.write_object("normal_array", normal_array.get());
    output.write_object("indices", indices.get());

    // v7 `V7.5` 蒙皮 / morph / 阴影（与 read 对称）。
    output.write_object("joints_array", joints_array.get());
    output.write_object("weights_array", weights_array.get());
    output.write_object("morph", morph.get());
    output.write_value<bool>("receive_shadow", receive_shadow);

    output.write_object("image", image.get());
    output.write_object("sampler", sampler.get());
    output.write_object("material", material.get());
    output.write_object("shape", shape.get());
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
    if (int r = compare_data(joints_array, other.joints_array); r != 0)
    {
        return r;
    }
    if (int r = compare_data(weights_array, other.weights_array); r != 0)
    {
        return r;
    }
    if (int r = compare_object(morph, other.morph); r != 0)
    {
        return r;
    }
    if (receive_shadow != other.receive_shadow)
    {
        return receive_shadow ? 1 : -1;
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
    if (int r = compare_object(shape, other.shape); r != 0)
    {
        return r;
    }
    return 0;
}

} // namespace asg
