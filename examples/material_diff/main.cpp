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
#include <pls/app/viewer.h>
#include <pls/backend/render_engine.h>
#include <pls/core/array.h>
#include <pls/maths/vec3.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/geometry_builder.h>
#include <pls/nodes/group.h>
#include <pls/nodes/node.h>
#include <pls/state/material.h>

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

// 构造一个带指定主色系数、无贴图的纯色立方体（单位盒沿 X 平移 ox）。
pls::ref_ptr<pls::Geometry> make_colored_box(float ox, pls::vec4 factor)
{
    auto geom = pls::create_box(); // 单位立方体，24 顶点 / 36 索引 + UV
    auto* verts = dynamic_cast<pls::Vec3Array*>(geom->vertex_array.get());
    if (verts != nullptr)
    {
        for (auto& v : *verts)
        {
            v = pls::vec3{v.x + ox, v.y, v.z};
        }
        verts->dirty();
    }

    // E3-b：材质显式挂 Geometry.material（决策 D3）。base_color_image 留空 → 采样白层，
    // base_color_factor 由 GeometryCache 打包折进每顶点 color（attribute 路线）。
    auto material = pls::Material::create();
    material->base_color_factor = factor;
    geom->material = material;
    return geom;
}

// 一排 4 个立方体：红 / 绿 / 蓝 / 黄（主色系数仅影响 base_color_factor）。
pls::ref_ptr<pls::Node> build_scene()
{
    auto root = pls::Group::create();
    root->add_child(make_colored_box(-3.0f, pls::vec4{0.85f, 0.2f, 0.2f, 1.0f})); // 红
    root->add_child(make_colored_box(-1.0f, pls::vec4{0.2f, 0.85f, 0.2f, 1.0f})); // 绿
    root->add_child(make_colored_box(1.0f, pls::vec4{0.2f, 0.2f, 0.85f, 1.0f}));  // 蓝
    root->add_child(make_colored_box(3.0f, pls::vec4{0.9f, 0.8f, 0.2f, 1.0f}));   // 黄
    return root;
}

} // namespace

int main(int argc, char* argv[])
{
    // 相机：反深度透视 + 正视一排立方体（fov 60°，16:9）。
    auto camera = pls::Camera::create();
    camera->set_perspective(3.14159265f / 3.0f, 16.0f / 9.0f, 0.1f, 100.0f);
    camera->set_look_at(pls::vec3{0.0f, 0.8f, 6.5f}, pls::vec3{0.0f, 0.0f, 0.0f},
                        pls::vec3{0.0f, 1.0f, 0.0f});

    auto viewer = pls::Viewer::create();
    viewer->window_traits().backend = parse_backend(argc, argv);
    viewer->window_traits().vsync = true;
    viewer->set_view(camera, build_scene());

    viewer->add_event_handler(pls::CloseHandler::create());
    viewer->add_event_handler(pls::Trackball::create(camera));
    viewer->run();

    return 0;
}
