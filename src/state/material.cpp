#include <pls/state/material.h>

#include <pls/io/input.h>
#include <pls/io/output.h>

#include <utility>

namespace pls
{

namespace
{
// ref_ptr<Object> 三态比较（base_color_image/sampler 两个 Object 派生成员）。
int compare_material_object(const ref_ptr<Object>& lhs, const ref_ptr<Object>& rhs)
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

// vec4 数值比较：分量逐一比较，首个不同分量决定序（含 NaN 时仍稳定按位序）。
int compare_vec4(const vec4& lhs, const vec4& rhs)
{
    for (int i = 0; i < 4; ++i)
    {
        if (lhs.value[i] != rhs.value[i])
        {
            return lhs.value[i] < rhs.value[i] ? -1 : 1;
        }
    }
    return 0;
}
} // namespace

Material::Material(const Material& rhs, const CopyOp& copyop)
    : Inherit<Object, Material>(rhs, copyop),
      base_color_image(copyop(rhs.base_color_image)),
      sampler(copyop(rhs.sampler)),
      base_color_factor(rhs.base_color_factor),
      double_sided(rhs.double_sided)
{
}

Material::~Material()
{
}

ref_ptr<Object> Material::clone(const CopyOp& copyop) const
{
    return Material::create(*this, copyop);
}

const char* Material::class_name() const noexcept
{
    return "pls::Material";
}

void Material::read(Input& input)
{
    Object::read(input);

    base_color_image = input.read_object<Image>("base_color_image");
    sampler = input.read_object<Sampler>("sampler");
    // base_color_factor 拆四分量读写（Input read_value 标量通道，避免依赖 vec4 泛型序列化）。
    input.read_value<float>("base_color_factor.r", base_color_factor.r);
    input.read_value<float>("base_color_factor.g", base_color_factor.g);
    input.read_value<float>("base_color_factor.b", base_color_factor.b);
    input.read_value<float>("base_color_factor.a", base_color_factor.a);
    input.read_value<bool>("double_sided", double_sided);
}

void Material::write(Output& output) const
{
    Object::write(output);

    output.write_object("base_color_image", base_color_image.get());
    output.write_object("sampler", sampler.get());
    output.write_value<float>("base_color_factor.r", base_color_factor.r);
    output.write_value<float>("base_color_factor.g", base_color_factor.g);
    output.write_value<float>("base_color_factor.b", base_color_factor.b);
    output.write_value<float>("base_color_factor.a", base_color_factor.a);
    output.write_value<bool>("double_sided", double_sided);
}

int Material::compare(const Object& rhs) const
{
    if (int r = Object::compare(rhs); r != 0)
    {
        return r;
    }

    // Object::compare 已保证同类型 → 成员逐一比较。
    const auto& other = static_cast<const Material&>(rhs);
    if (int r = compare_material_object(base_color_image, other.base_color_image); r != 0)
    {
        return r;
    }
    if (int r = compare_material_object(sampler, other.sampler); r != 0)
    {
        return r;
    }
    if (int r = compare_vec4(base_color_factor, other.base_color_factor); r != 0)
    {
        return r;
    }
    if (double_sided != other.double_sided)
    {
        return double_sided ? 1 : -1;
    }
    return 0;
}

} // namespace pls
