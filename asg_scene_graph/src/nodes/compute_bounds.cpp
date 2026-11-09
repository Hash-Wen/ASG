#include <asg/nodes/compute_bounds.h>

#include <asg/core/data.h>
#include <asg/maths/quat.h>
#include <asg/maths/transform.h> // `instance_matrix` 的 `translate` / `rotate` / `scale`
#include <asg/nodes/geometry.h>
#include <asg/nodes/instancing_node.h>
#include <asg/nodes/matrix_transform.h>
#include <asg/nodes/node.h>
#include <asg/nodes/shape.h> // v8 拆分：shape 参数算盒

#include <cstdint>
#include <cstring>

namespace asg
{

namespace
{
// 第 i 个实例的局部变换 `M_i = T_i · R_i · S_i`（缺省分量 = 单位值；四元数非单位先归一、零 ⇒ 无
// 旋转）。与 `backend/scene_collect.h::instance_matrix` / 渲染着色器**同一口径** —— 这里内联一份是为了
// 不把 `nodes` 域耦合到 `backend` 内部头（该公式在仓内已有多处同款副本）。
mat4 instance_local_matrix(const InstancingNode& node, std::uint32_t index)
{
    const vec3 translation = node.translations != nullptr ? (*node.translations)[index] : vec3(0.0f, 0.0f, 0.0f);
    const vec3 scaling = node.scales != nullptr ? (*node.scales)[index] : vec3(1.0f, 1.0f, 1.0f);
    quat rotation(0.0f, 0.0f, 0.0f, 1.0f);
    if (node.rotations != nullptr)
    {
        const vec4 q = (*node.rotations)[index];
        const quat raw(q.x, q.y, q.z, q.w);
        const float norm = length(raw);
        if (norm == 1.0f)
        {
            rotation = raw;
        }
        else if (norm != 0.0f)
        {
            rotation = quat(q.x / norm, q.y / norm, q.z / norm, q.w / norm);
        }
    }
    return translate(translation) * rotate(rotation) * scale(scaling);
}

// v8 拆分：形状参数 → 局部 AABB（glTF 2.1 包围体参数）。
// box=size(±center)、sphere=±radius、capsule/cylinder=height+两端半径、plane=sizeX/Z(零厚度)。
dbox shape_local_bounds(const Shape& shape)
{
    dbox out;
    switch (shape.shape_type())
    {
    case ShapeType::Box:
    {
        const auto& box = static_cast<const BoxShape&>(shape);
        const vec3 half = box.size * 0.5f;
        out.add(dvec3(box.center.x - half.x, box.center.y - half.y, box.center.z - half.z));
        out.add(dvec3(box.center.x + half.x, box.center.y + half.y, box.center.z + half.z));
        break;
    }
    case ShapeType::Sphere:
    {
        const auto& sphere = static_cast<const SphereShape&>(shape);
        out.add(dvec3(-sphere.radius, -sphere.radius, -sphere.radius));
        out.add(dvec3(sphere.radius, sphere.radius, sphere.radius));
        break;
    }
    case ShapeType::Capsule:
    {
        const auto& c = static_cast<const CapsuleShape&>(shape);
        const float r = c.radius_bottom > c.radius_top ? c.radius_bottom : c.radius_top;
        out.add(dvec3(-r, -c.height * 0.5f - c.radius_bottom, -r));
        out.add(dvec3(r, c.height * 0.5f + c.radius_top, r));
        break;
    }
    case ShapeType::Cylinder:
    {
        const auto& c = static_cast<const CylinderShape&>(shape);
        const float r = c.radius_bottom > c.radius_top ? c.radius_bottom : c.radius_top;
        out.add(dvec3(-r, -c.height * 0.5f, -r));
        out.add(dvec3(r, c.height * 0.5f, r));
        break;
    }
    case ShapeType::Plane:
    {
        const auto& p = static_cast<const PlaneShape&>(shape);
        out.add(dvec3(-p.size_x * 0.5f, 0.0, -p.size_z * 0.5f));
        out.add(dvec3(p.size_x * 0.5f, 0.0, p.size_z * 0.5f));
        break;
    }
    }
    return out;
}
} // namespace

void ComputeBounds::apply(const Node& node)
{
    // 实例化（v6 `V6.5` 收口）：逐实例 `T·R·S` 都参与包围盒（与展开成 N 个 `MatrixTransform` 的
    // 包围盒一致）——否则"读侧产 `InstancingNode`"后包围盒会漏掉实例铺开的范围。
    if (const auto* instancing = node.cast<const InstancingNode>())
    {
        const std::uint32_t count = instancing->instance_count();
        const mat4 parent = matrix_stack_.empty() ? mat4{} : matrix_stack_.back();
        for (std::uint32_t i = 0; i < count; ++i)
        {
            matrix_stack_.push_back(parent * instance_local_matrix(*instancing, i));
            node.traverse(*this);
            matrix_stack_.pop_back();
        }
        return;
    }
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
    // v8 拆分：shape 参数优先（作者显式声明的包围体；与顶点 AABB 可能不一致）。
    if (geometry.shape != nullptr)
    {
        const dbox local = shape_local_bounds(*geometry.shape);
        if (local.valid())
        {
            const mat4* world = matrix_stack_.empty() ? nullptr : &matrix_stack_.back();
            if (world == nullptr)
            {
                bounds.add(local);
            }
            else
            {
                // 局部盒 8 角点变换到世界空间（与顶点逐点变换同口径）。
                dbox world_box;
                for (int c = 0; c < 8; ++c)
                {
                    const vec3 corner(
                        static_cast<float>(local.min.x) + ((c & 1) ? static_cast<float>(local.max.x - local.min.x) : 0.0f),
                        static_cast<float>(local.min.y) + ((c & 2) ? static_cast<float>(local.max.y - local.min.y) : 0.0f),
                        static_cast<float>(local.min.z) + ((c & 4) ? static_cast<float>(local.max.z - local.min.z) : 0.0f));
                    world_box.add((*world) * corner);
                }
                bounds.add(world_box);
            }
        }
        return;
    }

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

} // namespace asg
