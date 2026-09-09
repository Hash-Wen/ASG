// E3-v 验收示例：材质参数（base_color_factor）区分渲染。
//
// 同一 create_box 几何数据 × 4 个不同 Material（base_color_factor = 红/绿/蓝/黄，
// 无贴图 → 采样白层，PS 输出 = 白 × 顶点色）。四后端（D3D11/D3D12/Vulkan/OpenGL）
// 应看到同一排四种颜色的立方体——证明「每几何材质参数」经 attribute 路线（打包时
// factor 折进顶点色，见 geometry_cache / material_util）在含 GL 的全后端一致生效。
//
// 渲染后端可选：material_diff [-m d3d11|d3d12|gl|vk]（默认 Vulkan，与 model_viewer 一致）。
//
// 背景：DG GL 后端无法按 draw 改 uniform/绑定（§8.3 家族），材质参数采用与 DG
// Tutorial05 一致的「每对象差异冗余到顶点属性」表达，而非 per-draw uniform。

#include <pls/app/camera.h>
#include <pls/app/close_handler.h>
#include <pls/app/trackball.h>
#include <pls/app/view.h>
#include <pls/app/viewer.h>
#include <pls/backend/render_engine.h>
#include <pls/core/array.h>
#include <pls/maths/vec3.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/geometry_builder.h>
#include <pls/maths/transform.h>
#include <pls/nodes/group.h>
#include <pls/nodes/matrix_transform.h>
#include <pls/nodes/node.h>
#include <pls/state/light.h>
#include <pls/state/material.h>

#include <cmath>
#include <cstring>

namespace
{

// 解析命令行后端参数（-m d3d11/d3d12/gl/vk），默认 Vulkan（与 model_viewer 一致）。
pls::RenderEngine::Backend parse_backend(int argc, char* argv[])
{
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::strcmp(argv[i], "-m") == 0 || std::strcmp(argv[i], "--mode") == 0)
        {
            const char* mode = argv[i + 1];
            if (std::strcmp(mode, "d3d11") == 0) return pls::RenderEngine::Backend::D3D11;
            if (std::strcmp(mode, "d3d12") == 0) return pls::RenderEngine::Backend::D3D12;
            if (std::strcmp(mode, "gl") == 0 || std::strcmp(mode, "opengl") == 0)
                return pls::RenderEngine::Backend::OpenGL;
            if (std::strcmp(mode, "vk") == 0 || std::strcmp(mode, "vulkan") == 0)
                return pls::RenderEngine::Backend::Vulkan;
        }
    }
    return pls::RenderEngine::Backend::Vulkan;
}

// 构造一个带指定主色系数、无贴图的纯色单位立方体（留在原点，摆位交给 MatrixTransform）。
pls::ref_ptr<pls::Geometry> make_colored_box(pls::vec4 factor)
{
    auto geom = pls::create_box(); // 单位立方体，24 顶点 / 36 索引 + UV
    auto* verts = dynamic_cast<pls::Vec3Array*>(geom->vertex_array.get());
    if (verts != nullptr)
    {
        // E.4 法线：create_box 角点处 |x|=|y|=|z|=0.5，按"绝对值最大轴"判定会三面抢轴
        // 误判（见提交前调试）。改用"径向外法线"——取位置向量归一化，消除歧义且给
        // 立方体以连续明暗。ST：法线相对单位盒局部空间，随 MatrixTransform 由 backend
        // 烘焙（平移不影响方向）。
        auto normals = pls::Vec3Array::create(static_cast<uint32_t>(verts->size()));
        for (size_t i = 0; i < verts->size(); ++i)
        {
            const auto& v = (*verts)[i];
            (*normals)[i] = pls::normalize(v);
        }
        geom->normal_array = normals;
    }

    // E3-b：材质显式挂 Geometry.material（决策 D3）。base_color_image 留空 → 采样白层，
    // base_color_factor 由 GeometryCache 打包折进每顶点 color（attribute 路线）。
    auto material = pls::Material::create();
    material->base_color_factor = factor;
    geom->material = material;
    return geom;
}

// 一排 4 个立方体：红 / 绿 / 蓝 / 黄，各挂一个 MatrixTransform 平移摆位。
// ST：局部矩阵经收集器累乘成世界矩阵，backend 在打包时烘焙进顶点——不依赖
// per-draw uniform（DG GL 不可用），四端一致。
pls::ref_ptr<pls::Node> build_scene()
{
    auto root = pls::Group::create();
    const float xs[4] = {-3.0f, -1.0f, 1.0f, 3.0f};
    const pls::vec4 colors[4] = {
        {0.85f, 0.2f, 0.2f, 1.0f}, // 红
        {0.2f, 0.85f, 0.2f, 1.0f}, // 绿
        {0.2f, 0.2f, 0.85f, 1.0f}, // 蓝
        {0.9f, 0.8f, 0.2f, 1.0f},  // 黄
    };
    for (int i = 0; i < 4; ++i)
    {
        auto mt = pls::MatrixTransform::create(pls::translate(pls::vec3{xs[i], 0.0f, 0.0f}));
        mt->add_child(make_colored_box(colors[i]));
        root->add_child(mt);
    }
    return root;
}

} // namespace

int main(int argc, char* argv[])
{
    // 相机：俯视略斜——同时看到顶/前/左/右四个面，便于观察逐面法线带来的明暗差。
    auto camera = pls::Camera::create();
    camera->set_perspective(3.14159265f / 3.0f, 16.0f / 9.0f, 0.1f, 100.0f);
    camera->set_look_at(pls::vec3{2.5f, 3.2f, 5.0f}, pls::vec3{0.0f, 0.0f, 0.0f},
                        pls::vec3{0.0f, 1.0f, 0.0f});

    // E.4：视图级默认灯（环境 + 平行光，从右上斜下），让逐面法线的明暗差可见。
    auto view = pls::View::create(camera, build_scene());
    auto ambient = pls::AmbientLight::create();
    ambient->intensity = 0.22f;
    view->add_light(ambient);
    auto sun = pls::DirectionalLight::create();
    sun->color = pls::vec3{1.0f, 0.98f, 0.92f};
    sun->intensity = 1.0f;
    sun->direction = pls::normalize(pls::vec3{-0.5f, -1.0f, 0.3f});
    view->add_light(sun);

    auto viewer = pls::Viewer::create();
    viewer->window_traits().backend = parse_backend(argc, argv);
    viewer->window_traits().vsync = true;
    viewer->set_view(view);

    viewer->add_event_handler(pls::CloseHandler::create());
    viewer->add_event_handler(pls::Trackball::create(camera));
    viewer->run();

    return 0;
}
