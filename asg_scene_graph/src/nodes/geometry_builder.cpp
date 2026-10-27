#include <asg/nodes/geometry_builder.h>

#include <asg/core/array.h>
#include <asg/nodes/geometry.h>

namespace asg
{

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

} // namespace asg
