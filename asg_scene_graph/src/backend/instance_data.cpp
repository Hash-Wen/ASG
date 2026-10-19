#include "instance_data.h"

#include <algorithm>
#include <cmath>

#include <asg/maths/vec3.h>
#include <asg/nodes/instancing_node.h>

namespace asg
{
namespace backend
{

ref_ptr<Vec4Array> build_instance_gpu_data(const InstancingNode& node)
{
    const std::uint32_t count = node.instance_count();
    auto data = Vec4Array::create(count * 4u);
    if (data == nullptr)
    {
        return nullptr;
    }
    // 单位立方体（半边长 0.5）的半对角线 ≈ 0.866；再乘最大缩放 ⇒ 保守包围球半径。
    constexpr float k_unit_half_diagonal = 0.86602540378f;
    for (std::uint32_t i = 0; i < count; ++i)
    {
        const vec3 translation = node.translations != nullptr ? (*node.translations)[i] : vec3(0.0f, 0.0f, 0.0f);
        const vec3 scaling = node.scales != nullptr ? (*node.scales)[i] : vec3(1.0f, 1.0f, 1.0f);
        const vec4 rotation = node.rotations != nullptr ? (*node.rotations)[i] : vec4(0.0f, 0.0f, 0.0f, 1.0f);
        const vec3 color = node.colors != nullptr ? (*node.colors)[i] : vec3(1.0f, 1.0f, 1.0f);
        const float max_scale =
            std::max({std::fabs(scaling.x), std::fabs(scaling.y), std::fabs(scaling.z)});
        (*data)[i * 4u + 0u] = vec4(translation.x, translation.y, translation.z, max_scale * k_unit_half_diagonal);
        (*data)[i * 4u + 1u] = rotation;
        (*data)[i * 4u + 2u] = vec4(scaling.x, scaling.y, scaling.z, 0.0f);
        (*data)[i * 4u + 3u] = vec4(color.x, color.y, color.z, 1.0f);
    }
    return data;
}

ref_ptr<UIntArray> create_visible_indices(std::uint32_t capacity)
{
    return UIntArray::create(capacity, 0u);
}

ref_ptr<UIntArray> create_instance_counter()
{
    return UIntArray::create(1u, 0u);
}

} // namespace backend
} // namespace asg
