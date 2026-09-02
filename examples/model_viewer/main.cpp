// D5 验收示例：加载真实 obj 模型（带 UV + 贴图），Trackball 控制查看。
// 用 pls::read 经 AssimpReaderWriter 读模型（assimp 导入 + stb 解码贴图），
// 场景挂到 Viewer，Trackball/CloseHandler 接管交互。
//
// 用法：
//   model_viewer                          # 默认读 female02/female02.obj（同目录 mtl+贴图）
//   model_viewer -m d3d12 <model.obj>     # 指定后端 + 模型路径
//
// 资源：examples 构建时把 pls_data_bridge/resource/model/obj/female02/ 拷到运行目录。

#include <pls_data_bridge/assimp_reader_writer.h>

#include <pls/app/camera.h>
#include <pls/app/close_handler.h>
#include <pls/app/trackball.h>
#include <pls/app/viewer.h>
#include <pls/backend/render_engine.h>
#include <pls/io/logger.h>
#include <pls/io/options.h>
#include <pls/io/read.h>
#include <pls/core/array.h>
#include <pls/maths/vec3.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>
#include <pls/nodes/node.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{

// ---------------------------------------------------------------------------
// 模型 AABB 收集（模型查看器通用）：递归收集所有 Geometry 顶点包围盒，用于按
// 真实尺寸自动适配相机（不归一化顶点数据，保持模型原始坐标）。
// ---------------------------------------------------------------------------

// 递归收集所有 Geometry 顶点 AABB（mn/mx 由调用方初始化）。返回是否收集到顶点。
bool collect_bounds(const pls::Node& node, pls::vec3& mn, pls::vec3& mx)
{
    bool found = false;
    if (const auto* geometry = dynamic_cast<const pls::Geometry*>(&node))
    {
        const auto* vertices = dynamic_cast<const pls::Vec3Array*>(geometry->vertex_array.get());
        if (vertices)
        {
            for (const auto& v : *vertices)
            {
                mn = pls::vec3{std::min(mn.x, v.x), std::min(mn.y, v.y), std::min(mn.z, v.z)};
                mx = pls::vec3{std::max(mx.x, v.x), std::max(mx.y, v.y), std::max(mx.z, v.z)};
            }
            found = true;
        }
        return found;
    }
    if (const auto* group = dynamic_cast<const pls::Group*>(&node))
    {
        for (const auto& child : group->children())
        {
            found = collect_bounds(*child, mn, mx) || found;
        }
    }
    return found;
}

} // namespace

namespace
{

// 解析命令行后端参数（-m d3d11/d3d12/gl/vk）。默认 D3D12。
pls::RenderEngine::Backend parse_backend(int argc, char* argv[])
{
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::strcmp(argv[i], "-m") == 0 || std::strcmp(argv[i], "--mode") == 0)
        {
            const char* mode = argv[i + 1];
            if (std::strcmp(mode, "d3d11") == 0) return pls::RenderEngine::Backend::D3D11;
            if (std::strcmp(mode, "d3d12") == 0) return pls::RenderEngine::Backend::D3D12;
            if (std::strcmp(mode, "vk") == 0 || std::strcmp(mode, "vulkan") == 0)
                return pls::RenderEngine::Backend::Vulkan;
            if (std::strcmp(mode, "gl") == 0) return pls::RenderEngine::Backend::OpenGL;
        }
    }
    return pls::RenderEngine::Backend::Vulkan;
}

// 取命令行最后一个非 -m 参数作为模型路径（跳过 -m/--mode 及其值）。
const char* parse_model(int argc, char* argv[])
{
    const char* result = nullptr;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "-m") == 0 || std::strcmp(argv[i], "--mode") == 0)
        {
            ++i; // 跳过 -m/--mode 的值（如 d3d12）
            continue;
        }
        result = argv[i]; // 非 -m 参数视为模型路径（取最后一个）
    }
    return result;
}

} // namespace

int main(int argc, char* argv[])
{
    const char* model_path = parse_model(argc, argv);
    if (!model_path)
    {
        model_path = "female02/female02.obj"; // 默认模型（CMake 拷到运行目录）
    }

    // 加载模型：Options 挂 assimp 插件，pls::read 按扩展名分发。
    auto options = pls::Options::create(pls_data_bridge::AssimpReaderWriter::create());
    auto object = pls::read(model_path, options);
    if (auto* error = dynamic_cast<pls::ReadError*>(object.get()))
    {
        pls::error("[model_viewer] failed to load '{}': {}", model_path, error->message);
        return 1;
    }
    // object.cast<Node>()：ref_ptr 安全向下转型（动态类型非 Node 时返回空）。
    auto scene = object.cast<pls::Node>();
    if (!scene)
    {
        pls::error("[model_viewer] '{}' did not produce a scene node", model_path);
        return 1;
    }

    // 收集模型 AABB（只读，不改顶点数据）：按真实尺寸显示，相机据此自动适配。
    pls::vec3 mn{1e9f, 1e9f, 1e9f};
    pls::vec3 mx{-1e9f, -1e9f, -1e9f};
    if (!collect_bounds(*scene, mn, mx))
    {
        pls::error("[model_viewer] '{}' has no vertex data", model_path);
        return 1;
    }

    // 模型包围球：中心 + 半对角线半径，任意朝向都能完整包住 AABB。
    const pls::vec3 center = (mn + mx) * 0.5f;
    const pls::vec3 size = mx - mn;
    const float radius = pls::length(size) * 0.5f;

    // 相机视野：垂直 60°，aspect 与默认窗口 1280x720 匹配。
    constexpr float k_fov_y = 3.14159265f / 3.0f;
    constexpr float k_aspect = 16.0f / 9.0f;

    // 观察距离：让包围球完整进入视野（垂直方向约束，留 1.2 余量）。
    const float dist = radius / std::tan(k_fov_y * 0.5f) * 1.2f;

    // 观察方向：从 +x,+y,+z 方向略侧视以显立体，eye 按 dist 落位。
    const pls::vec3 eye = center + pls::normalize(pls::vec3{0.6f, 0.4f, 1.0f}) * dist;

    // near/far 按模型尺度适配：过大模型不被远平面裁剪，near 又不致过小损深度精度。
    const float z_near = std::max(dist - radius, radius * 0.01f);
    const float z_far = dist + radius * 2.0f;

    pls::info("[model_viewer] model AABB center=({:.2f},{:.2f},{:.2f}) size=({:.2f},{:.2f},{:.2f}) radius={:.2f} dist={:.2f}",
              center.x, center.y, center.z, size.x, size.y, size.z, radius, dist);

    auto camera = pls::Camera::create();
    camera->set_perspective(k_fov_y, k_aspect, z_near, z_far);
    camera->set_look_at(eye, center, pls::vec3{0.0f, 1.0f, 0.0f});

    // Viewer：渲染后端由 -m 指定（默认 D3D12）。
    auto viewer = pls::Viewer::create();
    viewer->window_traits().backend = parse_backend(argc, argv);
    viewer->set_view(camera, scene);

    viewer->add_event_handler(pls::CloseHandler::create());
    viewer->add_event_handler(pls::Trackball::create(camera));

    viewer->run();
    return 0;
}
