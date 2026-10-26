#include <asg/state/light.h>

#include <asg/io/input.h>
#include <asg/io/output.h>

#include <string>
#include <utility>

namespace asg
{

namespace
{
// vec3 数值比较：分量逐一比较，首个不同分量决定序（同 material.cpp compare_vec4）。
int compare_vec3(const vec3& lhs, const vec3& rhs)
{
    for (int i = 0; i < 3; ++i)
    {
        if (lhs.value[i] != rhs.value[i])
        {
            return lhs.value[i] < rhs.value[i] ? -1 : 1;
        }
    }
    return 0;
}

void read_vec3(Input& input, const char* key, vec3& v)
{
    input.read_value<float>((std::string(key) + ".r").c_str(), v.r);
    input.read_value<float>((std::string(key) + ".g").c_str(), v.g);
    input.read_value<float>((std::string(key) + ".b").c_str(), v.b);
}

void write_vec3(Output& output, const char* key, const vec3& v)
{
    output.write_value<float>((std::string(key) + ".r").c_str(), v.r);
    output.write_value<float>((std::string(key) + ".g").c_str(), v.g);
    output.write_value<float>((std::string(key) + ".b").c_str(), v.b);
}

// ref_ptr<Object> 三态比较（v5 G3：AmbientLight::environment_image）。语义同
// nodes/geometry.cpp 的同名局部助手：空指针参与全序、同指针短路（恒等 → 0）。
int compare_light_object(const ref_ptr<Object>& lhs, const ref_ptr<Object>& rhs)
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

// --- Light（基类） -----------------------------------------------------------

Light::Light(const Light& rhs, const CopyOp& copyop)
    : Inherit<Node, Light>(rhs, copyop), color(rhs.color), intensity(rhs.intensity), cast_shadow(rhs.cast_shadow)
{
}

Light::~Light()
{
}

ref_ptr<Object> Light::clone(const CopyOp& copyop) const
{
    return Light::create(*this, copyop);
}

const char* Light::class_name() const noexcept
{
    return "asg::Light";
}

void Light::read(Input& input)
{
    Node::read(input);
    read_vec3(input, "color", color);
    input.read_value<float>("intensity", intensity);
    input.read_value<bool>("cast_shadow", cast_shadow);
}

void Light::write(Output& output) const
{
    Node::write(output);
    write_vec3(output, "color", color);
    output.write_value<float>("intensity", intensity);
    output.write_value<bool>("cast_shadow", cast_shadow);
}

int Light::compare(const Object& rhs) const
{
    if (int r = Node::compare(rhs); r != 0)
    {
        return r;
    }
    const auto& other = static_cast<const Light&>(rhs);
    if (int r = compare_vec3(color, other.color); r != 0)
    {
        return r;
    }
    if (intensity != other.intensity)
    {
        return intensity < other.intensity ? -1 : 1;
    }
    return 0;
}

// --- AmbientLight ------------------------------------------------------------

AmbientLight::AmbientLight(const AmbientLight& rhs, const CopyOp& copyop)
    : Inherit<Light, AmbientLight>(rhs, copyop), environment_image(copyop(rhs.environment_image))
{
}

AmbientLight::~AmbientLight()
{
}

ref_ptr<Object> AmbientLight::clone(const CopyOp& copyop) const
{
    return AmbientLight::create(*this, copyop);
}

const char* AmbientLight::class_name() const noexcept
{
    return "asg::AmbientLight";
}

void AmbientLight::read(Input& input)
{
    Light::read(input);
    // v5 G3：环境图（可选；旧存档无此键 → 读取后保持空 = 回退程序天空）。
    environment_image = input.read_object<Image>("environment_image");
}

void AmbientLight::write(Output& output) const
{
    Light::write(output);
    output.write_object("environment_image", environment_image.get());
}

int AmbientLight::compare(const Object& rhs) const
{
    if (int r = Light::compare(rhs); r != 0)
    {
        return r;
    }
    // Object::compare 已保证同类型 → 可安全向下转型（同 material.cpp 的做法）。
    const auto& other = static_cast<const AmbientLight&>(rhs);
    return compare_light_object(environment_image, other.environment_image);
}

// --- DirectionalLight --------------------------------------------------------

DirectionalLight::DirectionalLight(const DirectionalLight& rhs, const CopyOp& copyop)
    : Inherit<Light, DirectionalLight>(rhs, copyop), direction(rhs.direction),
      angle_subtended(rhs.angle_subtended)
{
}

DirectionalLight::~DirectionalLight()
{
}

ref_ptr<Object> DirectionalLight::clone(const CopyOp& copyop) const
{
    return DirectionalLight::create(*this, copyop);
}

const char* DirectionalLight::class_name() const noexcept
{
    return "asg::DirectionalLight";
}

void DirectionalLight::read(Input& input)
{
    Light::read(input);
    read_vec3(input, "direction", direction);
    input.read_value<float>("angle_subtended", angle_subtended);
}

void DirectionalLight::write(Output& output) const
{
    Light::write(output);
    write_vec3(output, "direction", direction);
    output.write_value<float>("angle_subtended", angle_subtended);
}

int DirectionalLight::compare(const Object& rhs) const
{
    if (int r = Light::compare(rhs); r != 0)
    {
        return r;
    }
    const auto& other = static_cast<const DirectionalLight&>(rhs);
    if (int r = compare_vec3(direction, other.direction); r != 0)
    {
        return r;
    }
    if (angle_subtended != other.angle_subtended)
    {
        return angle_subtended < other.angle_subtended ? -1 : 1;
    }
    return 0;
}

// --- PointLight --------------------------------------------------------------

PointLight::PointLight(const PointLight& rhs, const CopyOp& copyop)
    : Inherit<Light, PointLight>(rhs, copyop), position(rhs.position), radius(rhs.radius)
{
}

PointLight::~PointLight()
{
}

ref_ptr<Object> PointLight::clone(const CopyOp& copyop) const
{
    return PointLight::create(*this, copyop);
}

const char* PointLight::class_name() const noexcept
{
    return "asg::PointLight";
}

void PointLight::read(Input& input)
{
    Light::read(input);
    read_vec3(input, "position", position);
    input.read_value<float>("radius", radius);
}

void PointLight::write(Output& output) const
{
    Light::write(output);
    write_vec3(output, "position", position);
    output.write_value<float>("radius", radius);
}

int PointLight::compare(const Object& rhs) const
{
    if (int r = Light::compare(rhs); r != 0)
    {
        return r;
    }
    const auto& other = static_cast<const PointLight&>(rhs);
    if (int r = compare_vec3(position, other.position); r != 0)
    {
        return r;
    }
    if (radius != other.radius)
    {
        return radius < other.radius ? -1 : 1;
    }
    return 0;
}

// --- SpotLight ---------------------------------------------------------------

SpotLight::SpotLight(const SpotLight& rhs, const CopyOp& copyop)
    : Inherit<Light, SpotLight>(rhs, copyop), position(rhs.position), direction(rhs.direction),
      inner_angle(rhs.inner_angle), outer_angle(rhs.outer_angle), radius(rhs.radius)
{
}

SpotLight::~SpotLight()
{
}

ref_ptr<Object> SpotLight::clone(const CopyOp& copyop) const
{
    return SpotLight::create(*this, copyop);
}

const char* SpotLight::class_name() const noexcept
{
    return "asg::SpotLight";
}

void SpotLight::read(Input& input)
{
    Light::read(input);
    read_vec3(input, "position", position);
    read_vec3(input, "direction", direction);
    input.read_value<float>("inner_angle", inner_angle);
    input.read_value<float>("outer_angle", outer_angle);
    input.read_value<float>("radius", radius);
}

void SpotLight::write(Output& output) const
{
    Light::write(output);
    write_vec3(output, "position", position);
    write_vec3(output, "direction", direction);
    output.write_value<float>("inner_angle", inner_angle);
    output.write_value<float>("outer_angle", outer_angle);
    output.write_value<float>("radius", radius);
}

int SpotLight::compare(const Object& rhs) const
{
    if (int r = Light::compare(rhs); r != 0)
    {
        return r;
    }
    const auto& other = static_cast<const SpotLight&>(rhs);
    if (int r = compare_vec3(position, other.position); r != 0)
    {
        return r;
    }
    if (int r = compare_vec3(direction, other.direction); r != 0)
    {
        return r;
    }
    if (inner_angle != other.inner_angle)
    {
        return inner_angle < other.inner_angle ? -1 : 1;
    }
    if (outer_angle != other.outer_angle)
    {
        return outer_angle < other.outer_angle ? -1 : 1;
    }
    if (radius != other.radius)
    {
        return radius < other.radius ? -1 : 1;
    }
    return 0;
}

} // namespace asg
