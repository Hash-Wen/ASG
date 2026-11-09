#include <asg/nodes/geometry_builder.h>

#include <asg/core/array.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/shape.h>

#include <algorithm>
#include <cmath>

namespace asg
{

namespace
{
constexpr float k_pi = 3.14159265f;
constexpr float k_two_pi = 6.2831853f;
constexpr float k_half_pi = 1.5707963f;
} // namespace

ref_ptr<Geometry> create_box(const box& bb)
{
    // 对齐 VSG Builder::createBox（非 wireframe 分支）：8 角点由 min/max 直接求得
    // （VSG origin = position - (dx+dy+dz)*0.5 = min，语义等价）。
    const vec3 dx(bb.max.x - bb.min.x, 0.0f, 0.0f);
    const vec3 dy(0.0f, bb.max.y - bb.min.y, 0.0f);
    const vec3 dz(0.0f, 0.0f, bb.max.z - bb.min.z);

    const vec3 v000 = bb.min;
    const vec3 v100 = bb.min + dx;
    const vec3 v110 = bb.min + dx + dy;
    const vec3 v010 = bb.min + dy;
    const vec3 v001 = bb.min + dz;
    const vec3 v101 = bb.min + dx + dz;
    const vec3 v111 = bb.min + dx + dy + dz;
    const vec3 v011 = bb.min + dy + dz;

    // 每面独立 UV，固定 VSG y_texcoord 默认分支（t_origin=0, t_top=1，(0,0) 左下）；
    // asg 无 StateInfo/image origin 感知，翻转需求由 backend 消费时按需处理。
    const vec2 t00(0.0f, 0.0f);
    const vec2 t01(0.0f, 1.0f);
    const vec2 t10(1.0f, 0.0f);
    const vec2 t11(1.0f, 1.0f);

    // 24 顶点：6 面 × 4 顶点（front/right/far/left/bottom/top，顺序对齐 VSG）。
    auto vertices = Vec3Array::create({v000, v100, v101, v001,
                                       v100, v110, v111, v101,
                                       v110, v010, v011, v111,
                                       v010, v000, v001, v011,
                                       v010, v110, v100, v000,
                                       v001, v101, v111, v011});

    // 24 UV：每面按 t00/t10/t11/t01（左下/右下/右上/左上）排列，6 面全同。
    auto texcoords = Vec2Array::create({t00, t10, t11, t01,
                                        t00, t10, t11, t01,
                                        t00, t10, t11, t01,
                                        t00, t10, t11, t01,
                                        t00, t10, t11, t01,
                                        t00, t10, t11, t01});

    // 36 索引：6 面 × 三角对 (0,1,2)(0,2,3)，每面基址偏移 4。
    auto indices = UShortArray::create({0, 1, 2, 0, 2, 3,
                                        4, 5, 6, 4, 6, 7,
                                        8, 9, 10, 8, 10, 11,
                                        12, 13, 14, 12, 14, 15,
                                        16, 17, 18, 16, 18, 19,
                                        20, 21, 22, 20, 22, 23});

    // 24 法线：**每面一个平坦法线**（与上面的顶点分组一一对应，顺序由顶点坐标推出）：
    //   组1 y 全 = min ⇒ -Y ；组2 x 全 = max ⇒ +X ；组3 y 全 = max ⇒ +Y ；
    //   组4 x 全 = min ⇒ -X ；组5 z 全 = min ⇒ -Z ；组6 z 全 = max ⇒ +Z。
    // ⚠️ 以前这里**没有法线**：后端拿到空数组仍按"指针非空"去 `memcpy` ⇒ **越界读垃圾法线**，
    //    表现为立方体棱边出现一条不属于任何面的亮线、面与面明暗不连续（用户实测反馈"看着奇怪"）。
    const vec3 n_bottom(0.0f, -1.0f, 0.0f);
    const vec3 n_right(1.0f, 0.0f, 0.0f);
    const vec3 n_top(0.0f, 1.0f, 0.0f);
    const vec3 n_left(-1.0f, 0.0f, 0.0f);
    const vec3 n_near(0.0f, 0.0f, -1.0f);
    const vec3 n_far(0.0f, 0.0f, 1.0f);
    auto normals = Vec3Array::create({n_bottom, n_bottom, n_bottom, n_bottom,
                                      n_right, n_right, n_right, n_right,
                                      n_top, n_top, n_top, n_top,
                                      n_left, n_left, n_left, n_left,
                                      n_near, n_near, n_near, n_near,
                                      n_far, n_far, n_far, n_far});

    auto geometry = Geometry::create();
    geometry->vertex_array = vertices;
    geometry->normal_array = normals;
    geometry->tex_coord_array = texcoords;
    geometry->indices = indices;
    return geometry;
}

// 经纬球（对齐 VSG Builder::createSphere 的经纬网思路）：(rings+1) 行 × (segments+1) 列，
// 纬度从 -90°（南）到 +90°（北）、经度从 0 到 2π；法线 = 归一化位置（球面法线即径向）。
// 绕序 (a,b,c),(a,c,d)（a=当前行 j，b=下一行 j，c=下一行 j+1）⇒ 法线朝外。
ref_ptr<Geometry> create_sphere(float radius, std::uint32_t segments)
{
    if (segments < 3u)
    {
        segments = 3u;
    }
    const std::uint32_t rings = std::max(2u, segments / 2u);
    const std::uint32_t rows = rings + 1u;
    const std::uint32_t cols = segments + 1u;
    const std::uint32_t vertex_count = rows * cols;

    auto vertices = Vec3Array::create(vertex_count);
    auto normals = Vec3Array::create(vertex_count);
    auto texcoords = Vec2Array::create(vertex_count);

    for (std::uint32_t i = 0; i < rows; ++i)
    {
        const float phi = -k_half_pi + static_cast<float>(i) * k_pi / static_cast<float>(rings);
        const float sp = std::sin(phi);
        const float cp = std::cos(phi);
        const float v = static_cast<float>(i) / static_cast<float>(rings);
        for (std::uint32_t j = 0; j < cols; ++j)
        {
            const float theta = static_cast<float>(j) * k_two_pi / static_cast<float>(segments);
            const float st = std::sin(theta);
            const float ct = std::cos(theta);
            const vec3 normal(cp * ct, sp, cp * st);
            const std::uint32_t index = i * cols + j;
            vertices->set(index, normal * radius);
            normals->set(index, normal);
            texcoords->set(index, vec2(static_cast<float>(j) / static_cast<float>(segments), v));
        }
    }

    auto indices = UIntArray::create(rings * segments * 6u);
    std::uint32_t k = 0;
    for (std::uint32_t i = 0; i < rings; ++i)
    {
        for (std::uint32_t j = 0; j < segments; ++j)
        {
            const std::uint32_t a = i * cols + j;
            const std::uint32_t b = (i + 1u) * cols + j;
            const std::uint32_t c = (i + 1u) * cols + j + 1u;
            const std::uint32_t d = i * cols + j + 1u;
            indices->set(k++, a);
            indices->set(k++, b);
            indices->set(k++, c);
            indices->set(k++, a);
            indices->set(k++, c);
            indices->set(k++, d);
        }
    }

    auto geometry = Geometry::create();
    auto shape = SphereShape::create();
    shape->radius = radius;
    geometry->shape = shape;
    geometry->vertex_array = vertices;
    geometry->normal_array = normals;
    geometry->tex_coord_array = texcoords;
    geometry->indices = indices;
    return geometry;
}

// 对称胶囊：南半球（中心 -height/2）+ 北半球（中心 +height/2）+ 中间圆柱侧面。
// 南/北半球各 rings_half 段；"南赤道"（φ=0）与"北赤道"（φ=0）之间由圆柱侧面四边形连接
// （两行的法线在赤道处同为径向 ⇒ 侧面法线天然朝外）。绕序同 create_sphere。
ref_ptr<Geometry> create_capsule(float radius, float height, std::uint32_t segments)
{
    if (segments < 3u)
    {
        segments = 3u;
    }
    const std::uint32_t rings_half = std::max(1u, segments / 2u);
    const std::uint32_t rows = rings_half + 1u;
    const std::uint32_t cols = segments + 1u;
    const float half_h = height * 0.5f;

    auto vertices = Vec3Array::create(rows * cols * 2u);
    auto normals = Vec3Array::create(rows * cols * 2u);
    auto texcoords = Vec2Array::create(rows * cols * 2u);

    // 南半球（φ ∈ [-π/2, 0]）与北半球（φ ∈ [0, +π/2]）。
    for (std::uint32_t half = 0; half < 2u; ++half)
    {
        const float center_y = (half == 0u) ? -half_h : half_h;
        const std::uint32_t base = half * rows * cols;
        for (std::uint32_t i = 0; i < rows; ++i)
        {
            const float phi = (half == 0u) ? (-k_half_pi + static_cast<float>(i) * k_half_pi / static_cast<float>(rings_half))
                                           : (static_cast<float>(i) * k_half_pi / static_cast<float>(rings_half));
            const float sp = std::sin(phi);
            const float cp = std::cos(phi);
            for (std::uint32_t j = 0; j < cols; ++j)
            {
                const float theta = static_cast<float>(j) * k_two_pi / static_cast<float>(segments);
                const float st = std::sin(theta);
                const float ct = std::cos(theta);
                const vec3 normal(cp * ct, sp, cp * st);
                const vec3 position(radius * cp * ct, center_y + radius * sp, radius * cp * st);
                const std::uint32_t index = base + i * cols + j;
                vertices->set(index, position);
                normals->set(index, normal);
                texcoords->set(index, vec2(static_cast<float>(j) / static_cast<float>(segments),
                                           static_cast<float>(i) / static_cast<float>(rings_half)));
            }
        }
    }

    // 索引：南半球内部 + 中间圆柱侧面 + 北半球内部。
    const std::uint32_t north_base = rows * cols;
    auto indices = UIntArray::create(rings_half * segments * 12u + segments * 6u);
    std::uint32_t k = 0;
    const auto emit_quad = [&indices, &k](std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d)
    {
        indices->set(k++, a);
        indices->set(k++, b);
        indices->set(k++, c);
        indices->set(k++, a);
        indices->set(k++, c);
        indices->set(k++, d);
    };
    for (std::uint32_t i = 0; i < rings_half; ++i)
    {
        for (std::uint32_t j = 0; j < segments; ++j)
        {
            emit_quad(i * cols + j, (i + 1u) * cols + j, (i + 1u) * cols + j + 1u, i * cols + j + 1u);
            emit_quad(north_base + i * cols + j, north_base + (i + 1u) * cols + j,
                      north_base + (i + 1u) * cols + j + 1u, north_base + i * cols + j + 1u);
        }
    }
    // 中间圆柱侧面：南赤道（南半球最后一行）↔ 北赤道（北半球第一行）。
    for (std::uint32_t j = 0; j < segments; ++j)
    {
        emit_quad(rings_half * cols + j, north_base + j, north_base + j + 1u, rings_half * cols + j + 1u);
    }

    auto geometry = Geometry::create();
    auto shape = CapsuleShape::create();
    shape->height = height;
    shape->radius_bottom = radius;
    shape->radius_top = radius;
    geometry->shape = shape;
    geometry->vertex_array = vertices;
    geometry->normal_array = normals;
    geometry->tex_coord_array = texcoords;
    geometry->indices = indices;
    return geometry;
}

// 圆柱：侧面（上/下环各 segments+1 列，法线径向）+ 顶/底圆盘（中心 + segments 边缘）。
// 绕序：侧面 (bottom0,top0,bottom1)(bottom1,top0,top1)；底盘 (center,edge_j,edge_j+1)；顶盘 (center,edge_j+1,edge_j)。
ref_ptr<Geometry> create_cylinder(float radius, float height, std::uint32_t segments)
{
    if (segments < 3u)
    {
        segments = 3u;
    }
    const std::uint32_t cols = segments + 1u;
    const float half_h = height * 0.5f;

    auto vertices = Vec3Array::create(cols * 4u);
    auto normals = Vec3Array::create(cols * 4u);
    auto texcoords = Vec2Array::create(cols * 4u);

    // 侧面：下环 [0, cols)、上环 [cols, 2*cols)。
    for (std::uint32_t j = 0; j < cols; ++j)
    {
        const float theta = static_cast<float>(j) * k_two_pi / static_cast<float>(segments);
        const float st = std::sin(theta);
        const float ct = std::cos(theta);
        const vec3 normal(ct, 0.0f, st);
        const float u = static_cast<float>(j) / static_cast<float>(segments);
        vertices->set(j, vec3(radius * ct, -half_h, radius * st));
        normals->set(j, normal);
        texcoords->set(j, vec2(u, 0.0f));
        vertices->set(cols + j, vec3(radius * ct, half_h, radius * st));
        normals->set(cols + j, normal);
        texcoords->set(cols + j, vec2(u, 1.0f));
    }
    // 顶/底圆盘：首格中心，其余 segments 格为边缘。
    for (std::uint32_t j = 0; j < cols; ++j)
    {
        // 底圆盘 [2*cols, 3*cols)：首格中心，其余边缘。
        if (j == 0u)
        {
            vertices->set(2u * cols, vec3(0.0f, -half_h, 0.0f));
            normals->set(2u * cols, vec3(0.0f, -1.0f, 0.0f));
            texcoords->set(2u * cols, vec2(0.5f, 0.5f));
            vertices->set(3u * cols, vec3(0.0f, half_h, 0.0f));
            normals->set(3u * cols, vec3(0.0f, 1.0f, 0.0f));
            texcoords->set(3u * cols, vec2(0.5f, 0.5f));
        }
        else
        {
            const float theta_edge = static_cast<float>(j - 1u) * k_two_pi / static_cast<float>(segments);
            const float se = std::sin(theta_edge);
            const float ce = std::cos(theta_edge);
            vertices->set(2u * cols + j, vec3(radius * ce, -half_h, radius * se));
            normals->set(2u * cols + j, vec3(0.0f, -1.0f, 0.0f));
            texcoords->set(2u * cols + j, vec2(0.5f + 0.5f * ce, 0.5f + 0.5f * se));
            vertices->set(3u * cols + j, vec3(radius * ce, half_h, radius * se));
            normals->set(3u * cols + j, vec3(0.0f, 1.0f, 0.0f));
            texcoords->set(3u * cols + j, vec2(0.5f + 0.5f * ce, 0.5f + 0.5f * se));
        }
    }

    // 索引：侧面 2×segments + 底盘 segments + 顶盘 segments。
    auto indices = UIntArray::create(segments * 2u * 3u + segments * 3u + segments * 3u);
    std::uint32_t k = 0;
    for (std::uint32_t j = 0; j < segments; ++j)
    {
        const std::uint32_t bottom0 = j;
        const std::uint32_t bottom1 = j + 1u;
        const std::uint32_t top0 = cols + j;
        const std::uint32_t top1 = cols + j + 1u;
        indices->set(k++, bottom0);
        indices->set(k++, top0);
        indices->set(k++, bottom1);
        indices->set(k++, bottom1);
        indices->set(k++, top0);
        indices->set(k++, top1);
    }
    for (std::uint32_t j = 0; j < segments; ++j)
    {
        const std::uint32_t base_bottom = 2u * cols;
        indices->set(k++, base_bottom);                       // 底盘：朝下（-Y）
        indices->set(k++, base_bottom + 1u + j);
        indices->set(k++, base_bottom + 1u + (j + 1u) % segments);
        const std::uint32_t base_top = 3u * cols;
        indices->set(k++, base_top);                          // 顶盘：朝上（+Y）
        indices->set(k++, base_top + 1u + (j + 1u) % segments);
        indices->set(k++, base_top + 1u + j);
    }

    auto geometry = Geometry::create();
    auto shape = CylinderShape::create();
    shape->height = height;
    shape->radius_bottom = radius;
    shape->radius_top = radius;
    geometry->shape = shape;
    geometry->vertex_array = vertices;
    geometry->normal_array = normals;
    geometry->tex_coord_array = texcoords;
    geometry->indices = indices;
    return geometry;
}

// 平面：4 顶点四边形，XZ 平面居中、法线 +Y。绕序 (0,2,1)(0,3,2) ⇒ 法线 +Y。
ref_ptr<Geometry> create_plane(float size_x, float size_z)
{
    auto geometry = Geometry::create();
    auto shape = PlaneShape::create();
    shape->size_x = size_x;
    shape->size_z = size_z;
    geometry->shape = shape;

    const float hx = size_x * 0.5f;
    const float hz = size_z * 0.5f;
    auto vertices = Vec3Array::create({vec3(-hx, 0.0f, -hz), vec3(hx, 0.0f, -hz), vec3(hx, 0.0f, hz),
                                       vec3(-hx, 0.0f, hz)});
    auto normals = Vec3Array::create(
        {vec3(0.0f, 1.0f, 0.0f), vec3(0.0f, 1.0f, 0.0f), vec3(0.0f, 1.0f, 0.0f), vec3(0.0f, 1.0f, 0.0f)});
    auto texcoords = Vec2Array::create({vec2(0.0f, 0.0f), vec2(1.0f, 0.0f), vec2(1.0f, 1.0f), vec2(0.0f, 1.0f)});
    auto indices = UIntArray::create({0u, 2u, 1u, 0u, 3u, 2u});

    geometry->vertex_array = vertices;
    geometry->normal_array = normals;
    geometry->tex_coord_array = texcoords;
    geometry->indices = indices;
    return geometry;
}

} // namespace asg
