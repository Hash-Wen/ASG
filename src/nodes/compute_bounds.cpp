#include <pls/nodes/compute_bounds.h>

#include <pls/core/data.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/matrix_transform.h>
#include <pls/nodes/node.h>

#include <cstdint>
#include <cstring>

namespace pls
{

void ComputeBounds::apply(const Node& node)
{
    if (const auto* transform = node.cast<const MatrixTransform>())
    {
        // 与 collect_draw_children 同款：父世界矩阵左乘本节点局部矩阵（空栈时
        // 直接取局部矩阵，等价于单位阵左乘，逐位相同）。
        if (matrix_stack_.empty())
        {
            matrix_stack_.push_back(transform->matrix);
        }
        else
        {
            matrix_stack_.push_back(matrix_stack_.back() * transform->matrix);
        }

        node.traverse(*this);
        matrix_stack_.pop_back();
        return;
    }

    node.traverse(*this);
}

void ComputeBounds::apply(const Geometry& geometry)
{
    const Data* positions = geometry.vertex_array.get();
    if (positions == nullptr || !positions->data_available())
    {
        return; // 无位置数据：不贡献包围盒（几何数据不可用）
    }

    const auto position_size = positions->value_size();
    if (position_size < sizeof(float) * 3)
    {
        return; // 非 vec3 位置数组（期望 12 字节）：无法按位置读取，跳过
    }

    const auto* position_base = static_cast<const std::uint8_t*>(positions->data_pointer());
    const auto vertex_count = positions->value_count();

    // 当前世界矩阵（栈空 ⇒ 顶点已是世界量，不做多余乘法；与 VSG 的矩阵栈分支同）。
    const mat4* world = matrix_stack_.empty() ? nullptr : &matrix_stack_.back();

    auto add_vertex = [&](std::size_t index) {
        vec3 position;
        std::memcpy(&position, position_base + index * position_size, sizeof(float) * 3);
        if (world != nullptr)
        {
            position = (*world) * position;
        }
        bounds.add(position); // float 顶点 → dbox（double）累加
    };

    // 无索引 ⇒ 画的是全部顶点（非 DrawIndexed 路径）。
    const Data* indices = (geometry.indices && geometry.indices->data_available()) ? geometry.indices.get() : nullptr;
    if (indices == nullptr)
    {
        for (std::size_t i = 0; i < vertex_count; ++i)
        {
            add_vertex(i);
        }
        return;
    }

    // 有索引 ⇒ 只计被索引到的顶点（与 DrawIndexed 一致）。索引宽度判定同渲染路径
    // （modern_path / gl_compat_path：uint16 → VT_UINT16，其余按 VT_UINT32）。
    const auto index_size = indices->value_size();
    const auto index_count = indices->value_count();
    const auto* index_base = static_cast<const std::uint8_t*>(indices->data_pointer());

    // 越界索引直接跳过：渲染端越界由 GPU 容错/丢弃，这里必须自行守住（否则 UB）。
    auto add_index = [&](std::size_t i) {
        std::size_t vertex_index = 0;
        if (index_size == sizeof(std::uint16_t))
        {
            std::uint16_t value = 0;
            std::memcpy(&value, index_base + i * index_size, sizeof(value));
            vertex_index = value;
        }
        else
        {
            std::uint32_t value = 0;
            std::memcpy(&value, index_base + i * index_size, sizeof(value));
            vertex_index = value;
        }

        if (vertex_index < vertex_count)
        {
            add_vertex(vertex_index);
        }
    };

    for (std::size_t i = 0; i < index_count; ++i)
    {
        add_index(i);
    }
}

} // namespace pls
