#include <pls/state/sampler.h>

#include <pls/io/input.h>
#include <pls/io/output.h>

namespace pls
{

namespace
{
// 枚举三态比较：按底层数值比较（枚举值与 Vulkan 1:1 对齐，数值序即语义序）。
template<typename Enum>
int compare_enum(Enum lhs, Enum rhs)
{
    if (lhs == rhs)
    {
        return 0;
    }
    return static_cast<uint8_t>(lhs) < static_cast<uint8_t>(rhs) ? -1 : 1;
}
} // namespace

Sampler::Sampler(const Sampler& rhs, const CopyOp& copyop)
    : Inherit<Object, Sampler>(rhs, copyop),
      mag_filter(rhs.mag_filter),
      min_filter(rhs.min_filter),
      address_mode_u(rhs.address_mode_u),
      address_mode_v(rhs.address_mode_v),
      address_mode_w(rhs.address_mode_w),
      max_anisotropy(rhs.max_anisotropy)
{
}

Sampler::~Sampler()
{
}

ref_ptr<Object> Sampler::clone(const CopyOp& copyop) const
{
    return Sampler::create(*this, copyop);
}

const char* Sampler::class_name() const noexcept
{
    return "pls::Sampler";
}

void Sampler::read(Input& input)
{
    Object::read(input);

    // 枚举转 uint32_t 通道读写（与 Data::read 的 origin 等一致）。
    input.read_value<uint32_t>("mag_filter", mag_filter);
    input.read_value<uint32_t>("min_filter", min_filter);
    input.read_value<uint32_t>("address_mode_u", address_mode_u);
    input.read_value<uint32_t>("address_mode_v", address_mode_v);
    input.read_value<uint32_t>("address_mode_w", address_mode_w);
    input.read_value<float>("max_anisotropy", max_anisotropy);
}

void Sampler::write(Output& output) const
{
    Object::write(output);

    output.write_value<uint32_t>("mag_filter", mag_filter);
    output.write_value<uint32_t>("min_filter", min_filter);
    output.write_value<uint32_t>("address_mode_u", address_mode_u);
    output.write_value<uint32_t>("address_mode_v", address_mode_v);
    output.write_value<uint32_t>("address_mode_w", address_mode_w);
    output.write_value<float>("max_anisotropy", max_anisotropy);
}

int Sampler::compare(const Object& rhs) const
{
    if (int r = Object::compare(rhs); r != 0)
    {
        return r;
    }

    const auto& other = static_cast<const Sampler&>(rhs);
    if (int r = compare_enum(mag_filter, other.mag_filter); r != 0)
    {
        return r;
    }
    if (int r = compare_enum(min_filter, other.min_filter); r != 0)
    {
        return r;
    }
    if (int r = compare_enum(address_mode_u, other.address_mode_u); r != 0)
    {
        return r;
    }
    if (int r = compare_enum(address_mode_v, other.address_mode_v); r != 0)
    {
        return r;
    }
    if (int r = compare_enum(address_mode_w, other.address_mode_w); r != 0)
    {
        return r;
    }
    if (max_anisotropy < other.max_anisotropy)
    {
        return -1;
    }
    if (max_anisotropy > other.max_anisotropy)
    {
        return 1;
    }
    return 0;
}

} // namespace pls
