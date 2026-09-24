#pragma once

// ---------------------------------------------------------------------------
// 纹理采样参数（roadmap_v2.md C2，对齐 VSG vsg/state/Sampler.h）：
//   过滤方式 + 寻址模式 + 各向异性倍数，纯配置纯数据。
// 裁剪项（VSG 原版 15 个 Vulkan 成员 → asg 6 个）：mipmapMode、mipLodBias、
//   anisotropyEnable（max_anisotropy > 0 即启用）、compareEnable/compareOp、
//   minLod/maxLod、borderColor、unnormalizedCoordinates 均无消费者故不实现；
//   若出现 mipmap/阴影采样等需求再按 08_io_mapping.md 惯例回补。
// 枚举值对齐 Vulkan（backend 与 VkFilter/VkSamplerAddressMode 1:1 数值互转）。
// 详见 docs/reference/vsg_migration/04_state_mapping.md。
// ---------------------------------------------------------------------------

#include <asg/core/asset.h>
#include <asg/core/copy_op.h>

#include <cstdint>

namespace asg
{

// 过滤方式：值对齐 VkFilter（NEAREST=0, LINEAR=1）。
enum class Filter : uint8_t
{
    Nearest = 0,
    Linear = 1,
};

// 寻址模式：值对齐 VkSamplerAddressMode（REPEAT=0, MIRRORED_REPEAT=1,
// CLAMP_TO_EDGE=2）。
enum class AddressMode : uint8_t
{
    Repeat = 0,
    MirrorRepeat = 1,
    ClampToEdge = 2,
};

// 基类为 `Asset`（D93）：采样器是 glTF 实体（`samplers[]`，有自己的 `extras`）。
class ASG_API Sampler : public Inherit<Asset, Sampler>
{
public:
    Filter mag_filter = Filter::Linear;                // 放大过滤
    Filter min_filter = Filter::Linear;                // 缩小过滤
    AddressMode address_mode_u = AddressMode::Repeat;  // U 轴寻址
    AddressMode address_mode_v = AddressMode::Repeat;  // V 轴寻址
    AddressMode address_mode_w = AddressMode::Repeat;  // W 轴寻址
    float max_anisotropy = 0.0f;                       // 各向异性倍数，0 = 禁用

    Sampler() = default;

    // 拷贝构造（配合 CopyOp 克隆体系）：纯配置值复制。
    Sampler(const Sampler& rhs, const CopyOp& copyop = {});

    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~Sampler() override;
};

} // namespace asg
