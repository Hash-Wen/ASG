#include <pls/state/light.h>

#include <pls/io/input.h>
#include <pls/io/output.h>

#include <string>
#include <utility>

namespace pls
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
} // namespace

// --- Light（基类） -----------------------------------------------------------

Light::Light(const Light& rhs, const CopyOp& copyop)
    : Inherit<Object, Light>(rhs, copyop), color(rhs.color), intensity(rhs.intensity)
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
    return "pls::Light";
}

void Light::read(Input& input)
{
    Object::read(input);
    read_vec3(input, "color", color);
    input.read_value<float>("intensity", intensity);
}

void Light::write(Output& output) const
{
    Object::write(output);
    write_vec3(output, "color", color);
    output.write_value<float>("intensity", intensity);
}

int Light::compare(const Object& rhs) const
{
    if (int r = Object::compare(rhs); r != 0)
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
    : Inherit<Light, AmbientLight>(rhs, copyop)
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
    return "pls::AmbientLight";
}

void AmbientLight::read(Input& input)
{
    Light::read(input);
}

void AmbientLight::write(Output& output) const
{
    Light::write(output);
}

int AmbientLight::compare(const Object& rhs) const
{
    return Light::compare(rhs);
}

// --- DirectionalLight --------------------------------------------------------

DirectionalLight::DirectionalLight(const DirectionalLight& rhs, const CopyOp& copyop)
    : Inherit<Light, DirectionalLight>(rhs, copyop), direction(rhs.direction)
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
    return "pls::DirectionalLight";
}

void DirectionalLight::read(Input& input)
{
    Light::read(input);
    read_vec3(input, "direction", direction);
}

void DirectionalLight::write(Output& output) const
{
    Light::write(output);
    write_vec3(output, "direction", direction);
}

int DirectionalLight::compare(const Object& rhs) const
{
    if (int r = Light::compare(rhs); r != 0)
    {
        return r;
    }
    const auto& other = static_cast<const DirectionalLight&>(rhs);
    return compare_vec3(direction, other.direction);
}

} // namespace pls
