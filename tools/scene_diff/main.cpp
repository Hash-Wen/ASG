// F.1 对拍基建：四端离屏渲染同一场景 → 出 PNG → 两步像素对拍（一切以 VK 为基准）。
//
// 用法：
//   scene_diff [--scene toycar|materials|transform|custom|customvs|t1|t1base|grid] [--grid N] [--size WxH] [--out DIR]
//              [--backends vk,d3d12,d3d11,gl] [--threads N] [--modern-tol N] [--gl-tol N]
//              [--gl-over PCT] [--min-content PCT] [--repeat N]
//
// 判定（容差分档，见 docs/planning/roadmap_v4.md §3 MD6，2026-09-11 实测校准）：
//   ① 现代三端同源档：VK / D3D11 / D3D12 共享同一提交路径 → **逐像素严格**（超限像素占比 0，
//      等价于 max ≤ --modern-tol，默认 3/255）；
//   ② 跨实现档：GL（attribute 折入 + 双 TextureArray + 无 mip）vs VK（per-draw 槽 + 独立 mip 纹理）
//      → 判定「超限像素占比 ≤ --gl-over（默认 2%）」：两条路径的浮点顺序不同，几何**边缘**
//      像素必然落在不同三角形覆盖上（max 可以是 255），但占比极小、视觉无感。
// 跨端判定在**同一次运行内互比**（VK 为基准）；跨端 golden 图不入库（受驱动/硬件影响）。
//
// `--scene t1` 额外启用**阶段③ T1 复刻对照**：同一次运行内每后端各渲「T1 复刻材质」与「内置材质」
// 两版（同几何/相机/灯光），逐后端按 `exact` 档互比 —— 用于判定 T1 的 `pls_*()` ABI 语义零偏差
// （见 docs/planning/t1_contract_abi.md §6 T1-P1 的比较对象②）。
//
// `--repeat N`：重复渲染同一帧（只保留最后一帧对拍），配合 PLS_BENCH=1 量测每帧 CPU 提交耗时。
// ⚠️ Vulkan **离屏**下重复帧不触发帧完成回收，DG 动态堆（默认 8MB）会累积耗尽 → 该模式下
//    请用 D3D12/D3D11 量吞吐（或减小 N）。
//
// 退出码：0 = 全部通过；1 = 渲染失败或对拍超限。
//
// 离屏渲染依赖 pls::RenderEngine::initialize_offscreen（窗口 / 离屏目标解耦，backend 域）。
// GL 后端受 DG 限制（无「无窗口创建设备」API），须借一个隐藏 GLFW 窗口取 GL context——本工具
// 负责创建该窗口；其余后端不需要。

// NOMINMAX：GLFW 头会引入 windows.h，其 min/max 宏会破坏 std::min/std::max（pls 库内已全局
// 定义 NOMINMAX，example 需自行定义，且必须早于任何可能引入 windows.h 的头）。
#if defined(_WIN32)
#define NOMINMAX
#endif

#include <pls_data_bridge/assimp_reader_writer.h>
#include <pls_data_bridge/write_image.h>

#include <pls/app/camera.h>
#include <pls/app/view.h>
#include <pls/backend/render_engine.h>
#include <pls/core/array.h>
#include <pls/core/array2d.h>
#include <pls/io/file_system.h>
#include <pls/io/logger.h>
#include <pls/io/options.h>
#include <pls/io/path.h>
#include <pls/io/read.h>
#include <pls/maths/transform.h>
#include <pls/maths/vec3.h>
#include <pls/maths/vec4.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/geometry_builder.h>
#include <pls/nodes/group.h>
#include <pls/nodes/matrix_transform.h>
#include <pls/nodes/node.h>
#include <pls/state/light.h>
#include <pls/state/material.h>

#include <GLFW/glfw3.h>
#if defined(_WIN32)
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace
{

using Backend = pls::RenderEngine::Backend;

constexpr float k_pi = 3.14159265f;
// 对拍相机统一垂直视野（弧度）：所有场景共用，避免相机差异污染像素对拍。
constexpr float k_fov_y = k_pi / 3.0f;

// ---------------------------------------------------------------------------
// 命令行
// ---------------------------------------------------------------------------

struct Options
{
    std::string scene = "toycar";
    int width = 1280;
    int height = 720;
    std::string out_dir = ".ai_scratch/scene_diff";
    std::vector<Backend> backends{Backend::Vulkan, Backend::D3D12, Backend::D3D11, Backend::OpenGL};
    int worker_threads = 0;
    int modern_tol = 3;          // 现代三端同源档：逐通道最大差（≤ 3/255）
    int gl_tol = 8;              // GL↔VK 跨实现档：单像素差阈值（统计超限占比用）
    double gl_over_ratio = 0.02; // GL↔VK 允许的超限像素占比（默认 2%，实测校准）
    double min_content = 0.005;  // 每端画面最低内容占比（默认 0.5%）——低于此值判「空画面」失败
    int grid_side = 40;          // --scene grid 的边长（N×N 个 draw；默认 40 → 1600）
    int repeat = 1;              // 重复渲染帧数（只保留最后一帧对拍；配合 PLS_BENCH 量吞吐）
    std::string shader_override; // 覆盖 `custom` 场景的材质 shader（试任意用户 shader / 负例验证）
    // 用户 shader 的**期望落地状态**（场景给了 shader 时才断言，见下方断言段）：
    //   false（默认，等价 `--expect active`）→ 每个参与后端都必须**真的用上它**；
    //   true （`--expect rejected`）        → 每个参与后端都必须**显式拒绝它**（契约负例的自动断言）。
    // 不设这道判据时，"被静默拒绝 → 回退内置 → 画面照旧正常"会让任何图像对拍都失去意义。
    bool expect_shader_rejected = false;
    // 用户自定义 shader 参数（v4 F.4 收尾**验证实例**，见 shader_contract.md §13）：写进
    // `Material::shader_params`，经槽（现代端）/顶点折入（GL）送达 `PlsFragmentIn::params`。
    // 默认 (1,1,1,1) = 恒等 → 与内置画面**逐位一致**（不改变任何既有验收）。
    pls::vec4 shader_params{1.0f, 1.0f, 1.0f, 1.0f};
    // 副本对照的**期望**（仅 `--scene t1` 有意义）：
    //   false（默认）→ 副本必须与内置**逐位一致**（T1 复刻的判定锚点）；
    //   true（`--expect-replica differ`）→ 副本必须与内置**不同**——用于断言自定义参数
    //   真的送达了 shader（参数静默失效时，二者会平凡相同）。
    bool expect_replica_differ = false;
};

const char* find_option(int argc, char* argv[], const char* name)
{
    for (int i = 1; i + 1 < argc; ++i)
    {
        if (std::strcmp(argv[i], name) == 0)
        {
            return argv[i + 1];
        }
    }
    return nullptr;
}

const char* backend_tag(Backend backend)
{
    switch (backend)
    {
        case Backend::D3D11: return "d3d11";
        case Backend::D3D12: return "d3d12";
        case Backend::OpenGL: return "gl";
        case Backend::Vulkan: return "vk";
    }
    return "?";
}

const char* shader_state_name(pls::UserShaderState state)
{
    switch (state)
    {
        case pls::UserShaderState::Active: return "active";
        case pls::UserShaderState::Rejected: return "rejected";
        case pls::UserShaderState::NotRequested: return "not-requested";
    }
    return "?";
}

bool parse_backend_name(const std::string& name, Backend& out)
{
    if (name == "d3d11") { out = Backend::D3D11; return true; }
    if (name == "d3d12") { out = Backend::D3D12; return true; }
    if (name == "gl" || name == "opengl") { out = Backend::OpenGL; return true; }
    if (name == "vk" || name == "vulkan") { out = Backend::Vulkan; return true; }
    return false;
}

// 解析 `--backends vk,d3d12,d3d11,gl`（逗号分隔）。
bool parse_backends(const char* value, std::vector<Backend>& out)
{
    out.clear();
    std::string list{value};
    size_t begin = 0;
    while (begin <= list.size())
    {
        const size_t comma = list.find(',', begin);
        const std::string item = list.substr(begin, comma == std::string::npos ? std::string::npos : comma - begin);
        if (!item.empty())
        {
            Backend backend{};
            if (!parse_backend_name(item, backend))
            {
                pls::error("[scene_diff] unknown backend '{}' (expect vk/d3d12/d3d11/gl)", item);
                return false;
            }
            out.push_back(backend);
        }
        if (comma == std::string::npos)
        {
            break;
        }
        begin = comma + 1;
    }
    return !out.empty();
}

bool parse_options(int argc, char* argv[], Options& opts)
{
    if (const char* value = find_option(argc, argv, "--scene"))
    {
        opts.scene = value;
    }
    if (const char* value = find_option(argc, argv, "--out"))
    {
        opts.out_dir = value;
    }
    if (const char* value = find_option(argc, argv, "--size"))
    {
        int w = 0;
        int h = 0;
        if (std::sscanf(value, "%dx%d", &w, &h) != 2 || w <= 0 || h <= 0)
        {
            pls::error("[scene_diff] invalid --size '{}' (expect WxH, e.g. 1280x720)", value);
            return false;
        }
        opts.width = w;
        opts.height = h;
    }
    if (const char* value = find_option(argc, argv, "--backends"))
    {
        if (!parse_backends(value, opts.backends))
        {
            return false;
        }
    }
    if (const char* value = find_option(argc, argv, "--threads"))
    {
        opts.worker_threads = std::max(std::atoi(value), 0);
    }
    if (const char* value = find_option(argc, argv, "--modern-tol"))
    {
        opts.modern_tol = std::max(std::atoi(value), 0);
    }
    if (const char* value = find_option(argc, argv, "--gl-tol"))
    {
        opts.gl_tol = std::max(std::atoi(value), 0);
    }
    if (const char* value = find_option(argc, argv, "--gl-over"))
    {
        opts.gl_over_ratio = std::max(std::atof(value), 0.0) / 100.0; // 入参为百分比
    }
    if (const char* value = find_option(argc, argv, "--min-content"))
    {
        opts.min_content = std::max(std::atof(value), 0.0) / 100.0; // 入参为百分比
    }
    if (const char* value = find_option(argc, argv, "--grid"))
    {
        opts.grid_side = std::max(std::atoi(value), 1);
    }
    if (const char* value = find_option(argc, argv, "--repeat"))
    {
        opts.repeat = std::max(std::atoi(value), 1);
    }
    if (const char* value = find_option(argc, argv, "--shader"))
    {
        opts.shader_override = value;
    }
    if (const char* value = find_option(argc, argv, "--expect"))
    {
        const std::string text{value};
        if (text == "active")
        {
            opts.expect_shader_rejected = false;
        }
        else if (text == "rejected")
        {
            opts.expect_shader_rejected = true;
        }
        else
        {
            pls::error("[scene_diff] invalid --expect '{}' (expect active|rejected)", text);
            return false;
        }
        // `--expect rejected` 断言的是"点名那个 shader 被拒"——没点名就无从判起。
        if (opts.expect_shader_rejected && opts.shader_override.empty())
        {
            pls::error("[scene_diff] --expect rejected requires --shader <file>（要断言哪个 shader 被拒）");
            return false;
        }
    }
    if (const char* value = find_option(argc, argv, "--params"))
    {
        float r = 0.0f;
        float g = 0.0f;
        float b = 0.0f;
        float a = 0.0f;
        if (std::sscanf(value, "%f,%f,%f,%f", &r, &g, &b, &a) != 4)
        {
            pls::error("[scene_diff] invalid --params '{}' (expect r,g,b,a)", value);
            return false;
        }
        opts.shader_params = pls::vec4{r, g, b, a};
        // 仅 custom / customvs / t1 三个场景消费 shader_params（其余场景静默忽略会让人误判
        // "参数无效果"）→ 显式拒绝。
        if (opts.scene != "custom" && opts.scene != "customvs" && opts.scene != "t1")
        {
            pls::error("[scene_diff] --params only applies to --scene custom|customvs|t1 (got '{}')",
                       opts.scene);
            return false;
        }
    }
    if (const char* value = find_option(argc, argv, "--expect-replica"))
    {
        const std::string text{value};
        if (text == "match")
        {
            opts.expect_replica_differ = false;
        }
        else if (text == "differ")
        {
            opts.expect_replica_differ = true;
        }
        else
        {
            pls::error("[scene_diff] invalid --expect-replica '{}' (expect match|differ)", text);
            return false;
        }
        if (opts.scene != "t1")
        {
            pls::error("[scene_diff] --expect-replica only applies to --scene t1 (replica baseline)");
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// 场景构建（对拍场景集，见 roadmap_v4 F.1：① ToyCar ② 材质球矩阵 ③ 动态变换压力）
// ---------------------------------------------------------------------------

struct SceneSetup
{
    pls::ref_ptr<pls::Node> scene;
    pls::ref_ptr<pls::Camera> camera;
    // 本场景为材质指定的**用户 shader**（文件名，相对 shaders/；空 = 全部走内置着色）。
    // 由场景构建方**如实填写**（勿在别处另抄一份"场景 → shader"映射），供下方「shader 落地断言」
    // 使用：不填则断言不生效，静默回退内置又会被放过。
    std::string user_shader;
};

// 绕包围球自动摆位相机（与 model_viewer 同一策略：按真实尺寸显示，不归一化顶点）。
pls::ref_ptr<pls::Camera> make_orbit_camera(const pls::vec3& center, float radius, float aspect)
{
    const float dist = radius / std::tan(k_fov_y * 0.5f) * 1.2f;
    const pls::vec3 eye = center + pls::normalize(pls::vec3{0.45f, 0.35f, 1.0f}) * dist;
    const float z_near = std::max((dist - radius) * 0.05f, radius * 0.001f);
    const float z_far = dist + radius * 2.0f;

    auto camera = pls::Camera::create();
    camera->set_perspective(k_fov_y, aspect, z_near, z_far);
    camera->set_look_at(eye, center, pls::vec3{0.0f, 1.0f, 0.0f});
    return camera;
}

// 世界空间 AABB 收集（沿 MatrixTransform 累乘局部矩阵，与 backend collect_draw_items 同语义）。
bool collect_bounds_rec(const pls::Node& node, const pls::mat4& world, pls::vec3& mn, pls::vec3& mx)
{
    bool found = false;
    if (const auto* geometry = dynamic_cast<const pls::Geometry*>(&node))
    {
        const auto* vertices = dynamic_cast<const pls::Vec3Array*>(geometry->vertex_array.get());
        if (vertices)
        {
            for (const auto& v : *vertices)
            {
                const pls::vec3 w = world * v;
                mn = pls::vec3{std::min(mn.x, w.x), std::min(mn.y, w.y), std::min(mn.z, w.z)};
                mx = pls::vec3{std::max(mx.x, w.x), std::max(mx.y, w.y), std::max(mx.z, w.z)};
            }
            found = true;
        }
        return found;
    }
    if (const auto* mt = dynamic_cast<const pls::MatrixTransform*>(&node))
    {
        const pls::mat4 child_world = world * mt->matrix;
        for (const auto& child : mt->children())
        {
            found = collect_bounds_rec(*child, child_world, mn, mx) || found;
        }
        return found;
    }
    if (const auto* group = dynamic_cast<const pls::Group*>(&node))
    {
        for (const auto& child : group->children())
        {
            found = collect_bounds_rec(*child, world, mn, mx) || found;
        }
    }
    return found;
}

// 单位立方体 + 指定主色 + 径向外法线（与 material_diff 同一做法：法线折进顶点，
// 保证 GL 与现代化端在光照下有可比像素）。
pls::ref_ptr<pls::Geometry> make_colored_box(pls::vec4 factor)
{
    auto geometry = pls::create_box();
    auto* vertices = dynamic_cast<pls::Vec3Array*>(geometry->vertex_array.get());
    if (vertices != nullptr)
    {
        auto normals = pls::Vec3Array::create(static_cast<uint32_t>(vertices->size()));
        for (size_t i = 0; i < vertices->size(); ++i)
        {
            (*normals)[i] = pls::normalize((*vertices)[i]);
        }
        geometry->normal_array = normals;
    }
    auto material = pls::Material::create();
    material->base_color_factor = factor;
    geometry->material = material;
    return geometry;
}

// 场景 ①：ToyCar（glTF，真实资产；emissive 贴图留待 F.2 消费，本步只用 base color）。
bool build_toycar(const std::string& model_path, float aspect, SceneSetup& out)
{
    // 资产随 exe 部署（CMake POST_BUILD copy_directory）：优先按可执行文件目录解析，
    // 使工具在任意工作目录下都能跑（相对 cwd 的路径在 IDE/CI 下不可靠）。
    pls::Path model_file(model_path);
    const pls::Path exe_candidate = pls::file_path(pls::executable_file_path()) / pls::Path(model_path);
    if (pls::file_exists(exe_candidate))
    {
        model_file = exe_candidate;
    }

    auto options = pls::Options::create(pls_data_bridge::AssimpReaderWriter::create());
    auto result = pls::read(model_file, options);
    if (!result.is_ok())
    {
        pls::error("[scene_diff] failed to read '{}': {}", model_file.string(), result.status().to_string());
        return false;
    }
    auto scene = result.value().cast<pls::Node>();
    if (!scene)
    {
        pls::error("[scene_diff] '{}' did not produce a scene node", model_path);
        return false;
    }

    pls::vec3 mn{1e9f, 1e9f, 1e9f};
    pls::vec3 mx{-1e9f, -1e9f, -1e9f};
    if (!collect_bounds_rec(*scene, pls::mat4{}, mn, mx))
    {
        pls::error("[scene_diff] '{}' has no vertex data", model_path);
        return false;
    }
    const pls::vec3 center = (mn + mx) * 0.5f;
    const float radius = pls::length(mx - mn) * 0.5f;
    pls::info("[scene_diff] toycar AABB center=({:.2f},{:.2f},{:.2f}) radius={:.2f}", center.x, center.y,
              center.z, radius);

    out.scene = scene;
    out.camera = make_orbit_camera(center, radius, aspect);
    return true;
}

// 场景 ②：材质球矩阵（4×4 = 16 个立方体，base_color_factor 覆盖色相 × 亮度）。
pls::vec4 hsv_to_rgb(float h, float s, float v)
{
    const float i = std::floor(h * 6.0f);
    const float f = h * 6.0f - i;
    const float p = v * (1.0f - s);
    const float q = v * (1.0f - f * s);
    const float t = v * (1.0f - (1.0f - f) * s);
    switch (static_cast<int>(i) % 6)
    {
        case 0: return {v, t, p, 1.0f};
        case 1: return {q, v, p, 1.0f};
        case 2: return {p, v, t, 1.0f};
        case 3: return {p, q, v, 1.0f};
        case 4: return {t, p, v, 1.0f};
        default: return {v, p, q, 1.0f};
    }
}

SceneSetup build_materials(float aspect)
{
    constexpr int k_cols = 4;
    constexpr int k_rows = 4;
    constexpr float k_spacing = 1.7f;

    auto root = pls::Group::create();
    for (int row = 0; row < k_rows; ++row)
    {
        for (int col = 0; col < k_cols; ++col)
        {
            const float hue = static_cast<float>(col) / static_cast<float>(k_cols);
            const float value = 0.3f + 0.7f * static_cast<float>(row) / static_cast<float>(k_rows - 1);
            const pls::vec3 position{(static_cast<float>(col) - 1.5f) * k_spacing,
                                     (static_cast<float>(row) - 1.5f) * k_spacing, 0.0f};
            auto mt = pls::MatrixTransform::create(pls::translate(position));
            mt->add_child(make_colored_box(hsv_to_rgb(hue, 0.85f, value)));
            root->add_child(mt);
        }
    }

    SceneSetup setup;
    setup.scene = root;
    setup.camera = make_orbit_camera(pls::vec3{0.0f, 0.0f, 0.0f},
                                     (static_cast<float>(k_cols) + 1.0f) * k_spacing * 0.5f, aspect);
    return setup;
}

// 场景 ④/⑥：自定义着色程序（v4 F.4b-2 的 T2a / F.4b 的 T2b）——材质挂指定用户 shader 文件。
// 分轨由**文件自身**决定：含 `#pragma vertex` = T2b（用户 VS + 用户 PS），否则 T2a（内置 VS + 用户 PS）。
// ⚠️ GL 端**不支持**自定义 shader（会告警并回退内置）→ 该场景请在
//    `--backends vk,d3d12,d3d11` 下判定（验证现代三端一致）；含 GL 跑时差异属预期。
SceneSetup build_custom(const char* shader, float aspect,
                        const pls::vec4& shader_params = pls::vec4{1.0f, 1.0f, 1.0f, 1.0f})
{
    constexpr int k_cols = 3;
    constexpr int k_rows = 3;
    constexpr float k_spacing = 2.0f;

    auto root = pls::Group::create();
    for (int row = 0; row < k_rows; ++row)
    {
        for (int col = 0; col < k_cols; ++col)
        {
            const float hue = static_cast<float>(col) / static_cast<float>(k_cols);
            const float value = 0.4f + 0.6f * static_cast<float>(row) / static_cast<float>(k_rows - 1);
            const pls::vec3 position{(static_cast<float>(col) - 1.0f) * k_spacing,
                                     (static_cast<float>(row) - 1.0f) * k_spacing, 0.0f};
            auto geometry = make_colored_box(hsv_to_rgb(hue, 0.85f, value));
            // 材质级自定义着色程序（文件名相对 shaders/；子目录与同级 include 亦支持）。
            geometry->material->shader = shader;
            // v4 F.4 收尾（验证实例）：自定义参数按几何写进材质（缺省 = 恒等）。
            geometry->material->shader_params = shader_params;
            auto mt = pls::MatrixTransform::create(pls::translate(position));
            mt->add_child(geometry);
            root->add_child(mt);
        }
    }

    SceneSetup setup;
    setup.scene = root;
    setup.camera = make_orbit_camera(pls::vec3{0.0f, 0.0f, 0.0f},
                                     (static_cast<float>(k_cols) + 1.0f) * k_spacing * 0.5f, aspect);
    return setup;
}

// 场景 ③：动态变换压力（3×3 立方体，各带「旋转 × 平移」世界矩阵——验证 attribute 路线
// 把世界矩阵烘焙进顶点后，四端在含旋转/缩放时仍像素一致）。
SceneSetup build_transform(float aspect)
{
    constexpr int k_cols = 3;
    constexpr int k_rows = 3;
    constexpr float k_spacing = 2.2f;

    auto root = pls::Group::create();
    for (int row = 0; row < k_rows; ++row)
    {
        for (int col = 0; col < k_cols; ++col)
        {
            const int index = row * k_cols + col;
            const float angle = static_cast<float>(index) * (k_pi / 12.0f);
            const pls::vec3 position{(static_cast<float>(col) - 1.0f) * k_spacing,
                                     (static_cast<float>(row) - 1.0f) * k_spacing, 0.0f};
            const pls::mat4 world =
                pls::translate(position) * pls::rotate(angle, pls::vec3{0.3f, 1.0f, 0.2f});
            auto mt = pls::MatrixTransform::create(world);
            mt->add_child(make_colored_box(pls::vec4{0.8f, 0.82f, 0.88f, 1.0f}));
            root->add_child(mt);
        }
    }

    SceneSetup setup;
    setup.scene = root;
    setup.camera = make_orbit_camera(pls::vec3{0.0f, 0.0f, 0.0f},
                                     (static_cast<float>(k_cols) + 1.0f) * k_spacing * 0.5f, aspect);
    return setup;
}

// 场景 ⑤：材质球矩阵**扫描**（v4 F.3：per-draw 参数带宽）——N×N 个立方体，每个自带
// 「色相 × 亮度」材质 + 逐 draw 世界矩阵（平移 × 微旋转），用途：
//   ① 验证槽位通道在 **> 单块（256 draw）** 时的正确性：`--grid 40` → 1600 draw（跨 7 块）；
//   ② 量测 per-draw 参数吞吐（配合 `PLS_BENCH=1` 的 CPU 提交耗时）。
SceneSetup build_grid(int n, float aspect)
{
    const int side = std::max(n, 1);
    constexpr float k_spacing = 1.35f;
    const float half = (static_cast<float>(side) - 1.0f) * 0.5f;

    auto root = pls::Group::create();
    for (int row = 0; row < side; ++row)
    {
        for (int col = 0; col < side; ++col)
        {
            const float hue = static_cast<float>(col) / static_cast<float>(side);
            const float value =
                0.35f + 0.65f * static_cast<float>(row) / static_cast<float>(std::max(side - 1, 1));
            const pls::vec3 position{(static_cast<float>(col) - half) * k_spacing,
                                     (static_cast<float>(row) - half) * k_spacing, 0.0f};
            // 逐 draw 世界矩阵：平移 × 微旋转（确保每份 per-draw 槽内容都不同，不是重复数据）。
            const float angle = 0.35f * static_cast<float>((row * side + col) % 7);
            const pls::mat4 world =
                pls::translate(position) * pls::rotate(angle, pls::vec3{0.3f, 1.0f, 0.2f});
            auto mt = pls::MatrixTransform::create(world);
            mt->add_child(make_colored_box(hsv_to_rgb(hue, 0.85f, value)));
            root->add_child(mt);
        }
    }

    SceneSetup setup;
    setup.scene = root;
    setup.camera = make_orbit_camera(pls::vec3{0.0f, 0.0f, 0.0f},
                                     (static_cast<float>(side) + 1.0f) * k_spacing * 0.5f, aspect);
    return setup;
}

bool build_scene_setup(const Options& opts, SceneSetup& out)
{
    const float aspect = static_cast<float>(opts.width) / static_cast<float>(opts.height);
    if (opts.scene == "toycar")
    {
        // 资产由 CMake POST_BUILD 拷到运行目录（pls_data_bridge/resource/model/gltf/ToyCar）。
        return build_toycar("ToyCar/glTF/ToyCar.gltf", aspect, out);
    }
    if (opts.scene == "materials")
    {
        out = build_materials(aspect);
        return true;
    }
    if (opts.scene == "transform")
    {
        out = build_transform(aspect);
        return true;
    }
    if (opts.scene == "custom")
    {
        // 自定义 PS（T2a）；GL 端不支持 → 建议 --backends vk,d3d12,d3d11。
        // `--shader` 可覆盖材质 shader（试任意用户 shader；也用于校验器的负例验证）。
        const std::string shader =
            opts.shader_override.empty() ? std::string("user/example_ps.hlsl") : opts.shader_override;
        out = build_custom(shader.c_str(), aspect, opts.shader_params);
        out.user_shader = shader;
        return true;
    }
    if (opts.scene == "customvs")
    {
        // 自定义完整 VS+PS（T2b，F.4）；VS 做确定性顶点形变 → 若用户 VS 未生效，形状即不同。
        out = build_custom("user/example_vsps.hlsl", aspect, opts.shader_params);
        out.user_shader = "user/example_vsps.hlsl";
        return true;
    }
    if (opts.scene == "t1")
    {
        // T1 契约轨（pls_*() ABI，F.4b-4）：材质挂 t1_replica.hlsl —— 逐式复刻内置效果，
        // 故可与内置材质**逐位对拍**（验收见 docs/planning/t1_contract_abi.md §6 T1-P1）。
        // 该样例另乘 `f.params.rgb`（v4 F.4 收尾验证实例）：默认恒等 → 仍逐位一致；
        // 配 `--params`/`--expect-replica differ` 即可断言参数真的送达了 shader。
        out = build_custom("user/t1_replica.hlsl", aspect, opts.shader_params);
        out.user_shader = "user/t1_replica.hlsl";
        return true;
    }
    if (opts.scene == "t1base")
    {
        // `t1` 场景的**内置材质对照版**（几何/相机/灯光完全相同，只是材质走内置着色程序）。
        // 两者应逐位一致（同机同端 `exact` 档）→ 这是 T1 复刻正确性的判定锚点。
        out = build_custom("", aspect);
        return true;
    }
    if (opts.scene == "grid")
    {
        // 材质球矩阵扫描（F.3）：--grid N → N×N 个 draw（默认 40 → 1600，跨 7 个槽位块）。
        out = build_grid(opts.grid_side, aspect);
        return true;
    }
    pls::error("[scene_diff] unknown --scene '{}' (expect toycar/materials/transform/custom/customvs/t1/t1base/grid)",
               opts.scene);
    return false;
}

// 固定光照（对拍可复现；与相机一样，任何场景都不允许各端使用不同光照参数）。
void attach_lights(pls::View& view)
{
    auto ambient = pls::AmbientLight::create();
    ambient->color = pls::vec3{1.0f, 1.0f, 1.0f};
    ambient->intensity = 0.2f;

    auto sun = pls::DirectionalLight::create();
    sun->color = pls::vec3{1.0f, 0.98f, 0.92f};
    sun->intensity = 1.1f;
    sun->direction = pls::normalize(pls::vec3{-0.4f, -1.0f, 0.3f});

    view.add_light(ambient);
    view.add_light(sun);
}

// ---------------------------------------------------------------------------
// 离屏渲染与读回
// ---------------------------------------------------------------------------

// GL 后端必须有 GL context：用隐藏的 GLFW 窗口提供 HWND（DG 自己建 GL context）。
// 返回窗口指针（nullptr = 失败/非 Windows）；调用方结束时 glfwTerminate。
GLFWwindow* create_hidden_window()
{
#if defined(_WIN32)
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* window = glfwCreateWindow(1, 1, "scene_diff-gl", nullptr, nullptr);
    if (window == nullptr)
    {
        pls::error("[scene_diff] failed to create hidden GLFW window (needed by OpenGL backend)");
    }
    return window;
#else
    pls::error("[scene_diff] OpenGL backend offscreen needs a native window; not implemented on this platform");
    return nullptr;
#endif
}

void* window_handle_of(GLFWwindow* window)
{
#if defined(_WIN32)
    return window != nullptr ? static_cast<void*>(glfwGetWin32Window(window)) : nullptr;
#else
    (void)window;
    return nullptr;
#endif
}

// ---------------------------------------------------------------------------
// 像素对拍
// ---------------------------------------------------------------------------

struct DiffStats
{
    int max_diff = 0;
    double mean_diff = 0.0;
    double over_ratio = 0.0; // 超过容差的像素占比
    bool valid = false;
};

const pls::Array2D<pls::ubvec4>* rgba_pixels(const pls::Image& image)
{
    return dynamic_cast<const pls::Array2D<pls::ubvec4>*>(image.data.get());
}

DiffStats diff_images(const pls::Image& reference, const pls::Image& candidate, int tolerance)
{
    DiffStats stats;
    const auto* ref = rgba_pixels(reference);
    const auto* cand = rgba_pixels(candidate);
    if (ref == nullptr || cand == nullptr || ref->width() != cand->width() ||
        ref->height() != cand->height())
    {
        return stats; // valid = false
    }

    const auto* a = reinterpret_cast<const uint8_t*>(ref->data());
    const auto* b = reinterpret_cast<const uint8_t*>(cand->data());
    const size_t count = static_cast<size_t>(ref->width()) * ref->height();
    uint64_t sum = 0;
    size_t over = 0;
    for (size_t i = 0; i < count; ++i)
    {
        int pixel_max = 0;
        for (int c = 0; c < 4; ++c)
        {
            const int delta = std::abs(static_cast<int>(a[i * 4 + c]) - static_cast<int>(b[i * 4 + c]));
            pixel_max = std::max(pixel_max, delta);
            sum += static_cast<uint64_t>(delta);
        }
        stats.max_diff = std::max(stats.max_diff, pixel_max);
        if (pixel_max > tolerance)
        {
            ++over;
        }
    }
    stats.mean_diff = static_cast<double>(sum) / static_cast<double>(count * 4);
    stats.over_ratio = static_cast<double>(over) / static_cast<double>(count);
    stats.valid = true;
    return stats;
}

// 画面「内容占比」：把 RGB 各量化到 4bit（4096 桶）后取最高频桶占比，content = 1 - 该占比
//（最高频桶 ≈ 背景色）。用途——**防止假 PASS**：若整批 draw 被静默跳过（绑定失败 / 资源被剔除 /
// 槽位越界），所有后端都会输出同一张纯背景图，逐像素对拍反而「完美一致」地通过。内容占比过低即判失败。
double content_ratio(const pls::Image& image)
{
    const auto* pixels = rgba_pixels(image);
    if (pixels == nullptr)
    {
        return 0.0;
    }
    const auto* data = reinterpret_cast<const uint8_t*>(pixels->data());
    const size_t count = static_cast<size_t>(pixels->width()) * pixels->height();
    if (count == 0)
    {
        return 0.0;
    }
    std::array<uint32_t, 4096> hist{};
    for (size_t i = 0; i < count; ++i)
    {
        const uint32_t key = (static_cast<uint32_t>(data[i * 4] >> 4) << 8) |
                             (static_cast<uint32_t>(data[i * 4 + 1] >> 4) << 4) |
                             static_cast<uint32_t>(data[i * 4 + 2] >> 4);
        ++hist[key];
    }
    uint32_t modal = 0;
    for (const uint32_t value : hist)
    {
        modal = std::max(modal, value);
    }
    return 1.0 - static_cast<double>(modal) / static_cast<double>(count);
}

// 打印整图平均 RGB 与内容占比（诊断用：区分「整体亮度/编码偏移」与「局部结构差异」）。
// 返回内容占比（供调用方做「空画面」门禁）。
double report_image_stats(const char* tag, const pls::Image& image)
{
    const auto* pixels = rgba_pixels(image);
    if (pixels == nullptr)
    {
        return 0.0;
    }
    const auto* data = reinterpret_cast<const uint8_t*>(pixels->data());
    const size_t count = static_cast<size_t>(pixels->width()) * pixels->height();
    double sum[3] = {0.0, 0.0, 0.0};
    for (size_t i = 0; i < count; ++i)
    {
        for (int c = 0; c < 3; ++c)
        {
            sum[c] += data[i * 4 + c];
        }
    }
    const double content = content_ratio(image);
    pls::info("[scene_diff] {} mean rgb = ({:.2f}, {:.2f}, {:.2f}) content = {:.2f}%", tag, sum[0] / count,
              sum[1] / count, sum[2] / count, content * 100.0);
    return content;
}

// 打印一对对比结果并返回是否通过。
// 判定：**超限像素占比 ≤ over_ratio_limit**（同源档传 0 → 等价于「逐通道最大差 ≤ tolerance」）。
// 跨实现档用「占比」而非 max，是因为两条路径的几何边缘像素必然落在不同三角形覆盖上
//（max 可达 255），但占比极小、视觉无感（见文件头容差说明）。
bool report_pair(const char* stage, const char* ref_tag, const char* cand_tag, const DiffStats& stats,
                 int tolerance, double over_ratio_limit)
{
    if (!stats.valid)
    {
        pls::error("[scene_diff][{}] {} vs {}: image mismatch (render failed / size differs)", stage,
                   ref_tag, cand_tag);
        return false;
    }
    const bool pass = stats.over_ratio <= over_ratio_limit;
    pls::info("[scene_diff][{}] {} vs {}: max={} mean={:.3f} over({})={:.4f}% limit={:.4f}% -> {}", stage,
              ref_tag, cand_tag, stats.max_diff, stats.mean_diff, tolerance, stats.over_ratio * 100.0,
              over_ratio_limit * 100.0, pass ? "PASS" : "FAIL");
    return pass;
}

} // namespace

int main(int argc, char* argv[])
{
    Options opts;
    if (!parse_options(argc, argv, opts))
    {
        return 1;
    }
    pls::info("[scene_diff] scene={} size={}x{} backends={} threads={} modern_tol={} gl_tol={} gl_over={}%",
              opts.scene, opts.width, opts.height, opts.backends.size(), opts.worker_threads,
              opts.modern_tol, opts.gl_tol, opts.gl_over_ratio * 100.0);

    SceneSetup setup;
    if (!build_scene_setup(opts, setup))
    {
        return 1;
    }

    // 输出目录（对拍产物属临时验证输出，默认落 .ai_scratch/scene_diff，见 AGENTS §7.8）。
    const pls::Path out_dir(opts.out_dir);
    if (!pls::make_directory(out_dir))
    {
        pls::error("[scene_diff] failed to create output directory '{}'", opts.out_dir);
        return 1;
    }

    // 同一 View 供所有后端共享：场景 / 相机 / 光照一致是像素可比的前提。
    auto view = pls::View::create(setup.camera, setup.scene);
    attach_lights(*view);

    // T1 复刻对照（v4 F.4b-4 验收，仅 `--scene t1`）：**同一次运行内**再建一份"内置材质"的同布局场景
    // （几何/相机/灯光完全相同，只把 `Material::shader` 置空）→ 每后端各出一张图，随后逐后端互比。
    // 二者是**同一实现、同一数据**，故判定走 `exact` 档（超限占比必须为 0）——这是 T1 ABI 语义错误的
    // 判定锚点（world/model 空间搞反、主色未折、slice 取错都会在此暴露），且不再依赖手工比对哈希。
    const bool replica_mode = (opts.scene == "t1");
    pls::ref_ptr<pls::View> replica_base_view;
    if (replica_mode)
    {
        const float aspect = static_cast<float>(opts.width) / static_cast<float>(opts.height);
        SceneSetup base_setup = build_custom("", aspect);
        if (!base_setup.scene || !base_setup.camera)
        {
            pls::error("[scene_diff] failed to build replica baseline (built-in materials)");
            return 1;
        }
        replica_base_view = pls::View::create(base_setup.camera, base_setup.scene);
        attach_lights(*replica_base_view);
    }

    // GL 后端需要 GL context：创建隐藏窗口提供 HWND（DG 自己建 GL context）；其余后端不需要窗口。
    const bool need_gl =
        std::find(opts.backends.begin(), opts.backends.end(), Backend::OpenGL) != opts.backends.end();
    GLFWwindow* gl_window = nullptr;
    if (need_gl)
    {
        if (glfwInit() != GLFW_TRUE)
        {
            pls::error("[scene_diff] glfwInit failed; OpenGL backend unavailable");
            return 1;
        }
        gl_window = create_hidden_window();
        if (gl_window == nullptr)
        {
            glfwTerminate();
            return 1;
        }
    }

    // 逐后端离屏渲染 → 落盘 PNG。
    struct Rendered
    {
        Backend backend = Backend::Vulkan;
        pls::ref_ptr<pls::Image> image;
    };
    std::vector<Rendered> rendered;
    std::vector<Rendered> rendered_base; // T1 复刻对照的内置材质基线图（仅 --scene t1 填充）
    bool render_failed = false;
    for (const Backend backend : opts.backends)
    {
        const char* tag = backend_tag(backend);
        pls::RenderEngine engine(backend);
        void* gl_handle = (backend == Backend::OpenGL) ? window_handle_of(gl_window) : nullptr;
        if (!engine.initialize_offscreen(opts.width, opts.height, gl_handle,
                                         static_cast<uint32_t>(opts.worker_threads)))
        {
            pls::error("[scene_diff] {} initialize_offscreen failed", tag);
            render_failed = true;
            continue;
        }
        // --repeat N：重复渲染同一帧（**只保留最后一帧参与对拍**）。用于让 PLS_BENCH 的
        // 每帧提交耗时统计（需 ≥30 帧才输出）在离屏工具里也可用 → per-draw 参数吞吐「可测」。
        pls::ref_ptr<pls::Image> image;
        for (int frame = 0; frame < opts.repeat; ++frame)
        {
            image = engine.render_to_image(view);
            if (!image)
            {
                break;
            }
        }
        if (!image)
        {
            pls::error("[scene_diff] {} render_to_image failed", tag);
            render_failed = true;
            continue;
        }
        const pls::Path file = out_dir / pls::Path(std::string(opts.scene) + "_" + tag + ".png");
        if (!pls_data_bridge::write_png(*image, file))
        {
            pls::error("[scene_diff] {} write_png failed: {}", tag, file.string());
            render_failed = true;
            continue;
        }
        pls::info("[scene_diff] {} rendered -> {}", tag, file.string());
        const double content = report_image_stats(tag, *image);
        if (content < opts.min_content)
        {
            pls::error("[scene_diff] {} content ratio {:.2f}% < {:.2f}% — 画面近乎纯背景，"
                       "整批 draw 可能被静默跳过；判失败以防「空画面假 PASS」",
                       tag, content * 100.0, opts.min_content * 100.0);
            render_failed = true;
        }
        rendered.push_back({backend, image});

        // 用户 shader 落地断言（v4 F.4 收尾）：把「真生效」与「被拒/未加载后回退内置」变成可判定。
        // 缺这一步时，用户 shader 被静默拒绝会走"回退内置 → 画面照旧正常 → exit 0"，任何图像对拍
        // 都不再有意义（T1 场景下 `[replica] builtin vs t1: max=0` 会平凡成立 = 典型假绿）。
        if (!setup.user_shader.empty())
        {
            const pls::UserShaderState state = engine.user_shader_state(setup.user_shader);
            const bool as_expected = opts.expect_shader_rejected ? (state == pls::UserShaderState::Rejected)
                                                                : (state == pls::UserShaderState::Active);
            const char* expect_text = opts.expect_shader_rejected ? "rejected" : "active";
            if (as_expected)
            {
                pls::info("[scene_diff][shader] {} '{}': state={} (expect {}) -> OK", tag, setup.user_shader,
                          shader_state_name(state), expect_text);
            }
            else
            {
                pls::error("[scene_diff][shader] {} '{}': state={} but expect {} -> FAIL"
                           "（用户 shader 未生效时会静默回退内置，本端图像对拍结果不可信）",
                           tag, setup.user_shader, shader_state_name(state), expect_text);
                render_failed = true;
            }
        }

        // T1 复刻对照：同一后端再渲一版**内置材质**（只渲 1 帧——两版输出都确定，重复渲染无额外信息）。
        if (replica_mode)
        {
            auto base_image = engine.render_to_image(replica_base_view);
            if (!base_image)
            {
                pls::error("[scene_diff] {} render_to_image failed (replica baseline)", tag);
                render_failed = true;
                continue;
            }
            const pls::Path base_file =
                out_dir / pls::Path(std::string(opts.scene) + "base_" + tag + ".png");
            if (!pls_data_bridge::write_png(*base_image, base_file))
            {
                pls::error("[scene_diff] {} write_png failed: {}", tag, base_file.string());
                render_failed = true;
                continue;
            }
            pls::info("[scene_diff] {} baseline rendered -> {}", tag, base_file.string());
            rendered_base.push_back({backend, base_image});
        }
    }

    // 一切以 VK 为基准。
    const pls::Image* reference = nullptr;
    for (const auto& item : rendered)
    {
        if (item.backend == Backend::Vulkan)
        {
            reference = item.image.get();
        }
    }

    int failures = 0;
    if (reference == nullptr)
    {
        pls::warn("[scene_diff] no Vulkan result — cross-backend comparison skipped");
        ++failures;
    }
    else
    {
        // 阶段 ①：现代三端同源档（D3D12 / D3D11 vs VK，共享同一提交路径）。
        for (const auto& item : rendered)
        {
            if (item.backend == Backend::D3D11 || item.backend == Backend::D3D12)
            {
                const DiffStats stats = diff_images(*reference, *item.image, opts.modern_tol);
                // 同源档：超限占比必须为 0（逐像素严格）。
                if (!report_pair("modern", "vk", backend_tag(item.backend), stats, opts.modern_tol, 0.0))
                {
                    ++failures;
                }
            }
        }
        // 阶段 ②：跨实现档（GL vs VK；GL 走 attribute 折入 + TextureArray，容差独立，见 MD6）。
        for (const auto& item : rendered)
        {
            if (item.backend == Backend::OpenGL)
            {
                const DiffStats stats = diff_images(*reference, *item.image, opts.gl_tol);
                // 跨实现档：允许少量边缘像素超限（占比阈值，实测校准，见文件头）。
                if (!report_pair("cross-impl", "vk", "gl", stats, opts.gl_tol, opts.gl_over_ratio))
                {
                    ++failures;
                }
            }
        }

        // 阶段 ③（T1 复刻对照，仅 `--scene t1`）：**同一次运行内**逐后端比较
        // 「T1 复刻材质」vs「内置材质」（同几何/相机/灯光，只换材质 shader）。
        // 二者是同一实现、同一数据 → 走 `exact` 档（单像素差 ≤1/255 且超限占比为 0 ≈ 逐位一致）。
        // 这是 T1 ABI 语义错误最灵敏的锚点；同时它不适用跨实现档的宽松阈值（勿混用）。
        for (const auto& item : rendered)
        {
            const auto base_it =
                std::find_if(rendered_base.begin(), rendered_base.end(),
                             [&item](const Rendered& r) { return r.backend == item.backend; });
            if (base_it == rendered_base.end())
            {
                continue;
            }
            const DiffStats stats = diff_images(*base_it->image, *item.image, 1);
            const bool matched = report_pair("replica", "builtin", "t1", stats, 1, 0.0);
            if (opts.expect_replica_differ)
            {
                // `--expect-replica differ`（v4 F.4 收尾验证实例）：断言自定义参数**确实改变了画面**。
                // 二者逐位相同时说明参数没有送达 shader（静默失效）→ 判失败。
                if (matched)
                {
                    pls::error("[scene_diff][replica] {} builtin vs t1 逐位相同，但期望不同"
                               "（自定义参数疑似未送达 shader）-> FAIL",
                               backend_tag(item.backend));
                    ++failures;
                }
                else
                {
                    pls::info("[scene_diff][replica] {} 存在差异（符合 --expect-replica differ）-> OK",
                              backend_tag(item.backend));
                }
            }
            else if (!matched)
            {
                ++failures;
            }
        }
    }

    if (gl_window != nullptr)
    {
        glfwDestroyWindow(gl_window);
        glfwTerminate();
    }

    if (render_failed || failures > 0)
    {
        pls::error("[scene_diff] FAILED (render_failed={} diff_failures={})", render_failed, failures);
        return 1;
    }
    pls::info("[scene_diff] PASSED ({} backend image(s) compared against VK)", rendered.size());
    return 0;
}
