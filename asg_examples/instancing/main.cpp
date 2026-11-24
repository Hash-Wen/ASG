// instancing —— 百万~千万级实例化演示（v6 `V6.5` 之后；程序化场景，**不支持模型路径**）。
//
// 展示 `asg::InstancingNode` 的**一次提交画 N 实例**：逐实例 大小(T/S) + 位置(T) + 颜色(colors)
// 各不相同（颜色 = 现代三端逐实例属性；GL 因 16 属性顶格忽略 ⇒ 退化为单色，见下 ⚠️）。
// 标题栏每 0.5s 刷新 FPS（Viewer 内建）。
//
// **分块视锥剔除（默认开）**：把网格切成 tile、每 tile 一个 `InstancingNode`，每帧按相机视锥
// 只显隐可见 tile（`Node::mask`）⇒ 拉近时 FPS 随可见量变化。`--no-cull` 回到"单节点 1 次 draw"
// （无剔除），供 A/B 对比。
//
// 用法：
//   instancing                          # 默认 VK，100 万实例，分块剔除
//   instancing -m d3d12                 # 指定后端（d3d12 / gl / vk / webgpu）
//   instancing --instances 10000000     # 实例数（默认 1,000,000，可到千万）
//   instancing --tile-size 128          # 分块边长（默认 64：块越大 draw 越少、剔除越粗）
//   instancing --no-cull                # 关剔除（单 InstancingNode，1 次 draw）
//   instancing --gpu-cull               # GPU 剔除（**四端**：compute cull + DrawIndexedIndirect；GL 从 v7 `M3` 起支持）
//   instancing --threads 4              # worker 线程数（现代三端；GL 忽略）
//   instancing --msaa 4                 # 4× MSAA
//   instancing --env sky.hdr            # HDR 环境（等距柱状 2:1）+ --env-intensity N
//
// ⚠️ 颜色/多线程/大实例数都是**现代两端**（VK/D3D12）的强项：
//   · GL 端实例缓冲是 4×3 矩阵整槽、已顶格 16 属性 ⇒ `colors` 被忽略（白色）；多线程上传也不可行
//     （V6.3 结论）⇒ GL 只展示"大小/位置各异"，颜色与多线程降级。

#include <asg/app/camera.h>
#include <asg/app/close_handler.h>
#include <asg/app/trackball.h>
#include <asg/app/view.h>
#include <asg/app/view_matrix.h> // LookAt（剔除取 eye/center/up）
#include <asg/app/viewer.h>
#include <asg/backend/render_engine.h>
#include <asg/config/argv_utf8.h> // v8：中文路径（argv 编码转换）
#include <asg/config/command_line.h>
#include <asg/config/settings.h>
#include <asg/core/inherit.h>
#include <asg/core/mask.h> // mask_all / mask_off（分块显隐）
#include <asg/io/image_file.h> // --env 的 HDR 读入（asg::read_hdr）
#include <asg/io/logger.h>
#include <asg/maths/vec3.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/geometry_builder.h>
#include <asg/nodes/group.h>
#include <asg/nodes/instancing_node.h>
#include <asg/state/light.h>
#include <asg/state/render_settings.h>
#include <asg/ui/frame_event.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{

constexpr float k_golden = 0.6180339887f; // 黄金角：逐实例 hue 分散开，"各不相同"
constexpr float k_spacing = 1.4f;         // 单位立方体 + 间隙

// 确定性伪随机（[0,1)，按实例序号）：避免 srand/rand 的全局状态与平台差异。
float hash01(std::uint32_t n)
{
    n = (n ^ 61u) ^ (n >> 16u);
    n = n + (n << 3u);
    n = n ^ (n >> 4u);
    n = n * 0x27d4eb2du;
    n = n ^ (n >> 15u);
    return static_cast<float>(n & 0xFFFFFFu) / 16777216.0f;
}

// HSV → RGB（h ∈ [0,1)，s/v ∈ [0,1]）：调色板只靠 hue 扫一圈，饱和/明度固定。
asg::vec3 hsv_to_rgb(float h, float s, float v)
{
    const float hh = h * 6.0f;
    const int i = static_cast<int>(std::floor(hh)) % 6;
    const float f = hh - std::floor(hh);
    const float p = v * (1.0f - s);
    const float q = v * (1.0f - s * f);
    const float t = v * (1.0f - s * (1.0f - f));
    switch (i)
    {
        case 0: return asg::vec3{v, t, p};
        case 1: return asg::vec3{q, v, p};
        case 2: return asg::vec3{p, v, t};
        case 3: return asg::vec3{p, q, v};
        case 4: return asg::vec3{t, p, v};
        default: return asg::vec3{v, p, q};
    }
}

// 默认光照：环境光 + 平行光（口径同 model_viewer 的 attach_default_lights）。
void attach_default_lights(asg::View& view, const asg::ref_ptr<asg::Image>& environment, float ambient_intensity)
{
    auto ambient = asg::AmbientLight::create();
    ambient->color = asg::vec3{1.0f, 1.0f, 1.0f};
    ambient->intensity = ambient_intensity;
    ambient->environment_image = environment;

    auto sun = asg::DirectionalLight::create();
    sun->color = asg::vec3{1.0f, 0.97f, 0.9f};
    sun->intensity = 1.3f;
    sun->direction = asg::normalize(asg::vec3{0.45f, -1.0f, -0.35f});

    view.add_light(ambient);
    view.add_light(sun);
}

// 单个实例的数据（全局网格坐标 (i,j) → 平移 / 缩放 / 颜色）。全局线性索引 `idx = j*side+i`
// 保证单档 / 分块档的抖动与颜色**逐实例确定一致**（分块只是把同一批实例拆成多组）。
void fill_instance_data(std::uint32_t i, std::uint32_t j, std::uint32_t side, asg::vec3& translation,
                        asg::vec3& scaling, asg::vec3& color)
{
    const std::uint32_t idx = j * side + i;
    const float x = (static_cast<float>(i) - static_cast<float>(side - 1) * 0.5f) * k_spacing
        + (hash01(idx) - 0.5f) * 0.6f;
    const float z = (static_cast<float>(j) - static_cast<float>(side - 1) * 0.5f) * k_spacing
        + (hash01(idx * 2u + 1u) - 0.5f) * 0.6f;
    translation = asg::vec3{x, 0.0f, z};

    const float s = 0.35f + hash01(idx * 3u + 2u) * 0.85f;
    scaling = asg::vec3{s, s, s};

    const float hue = std::fmod(static_cast<float>(idx) * k_golden, 1.0f);
    color = hsv_to_rgb(hue, 0.75f, 1.0f);
}

// 网格边长（ceil(sqrt(N))）。
std::uint32_t grid_side(std::uint32_t count)
{
    return std::max(1u, static_cast<std::uint32_t>(std::ceil(std::sqrt(static_cast<double>(count)))));
}

// 单档：一个 `InstancingNode` 画全部 N 实例（无剔除，`--no-cull` 用）。
asg::ref_ptr<asg::Node> build_scene_single(std::uint32_t count, float& field_extent)
{
    const std::uint32_t side = grid_side(count);
    field_extent = static_cast<float>(side) * k_spacing;

    auto translations = asg::Vec3Array::create(count);
    auto scales = asg::Vec3Array::create(count);
    auto colors = asg::Vec3Array::create(count);
    for (std::uint32_t idx = 0; idx < count; ++idx)
    {
        asg::vec3 t;
        asg::vec3 s;
        asg::vec3 c;
        fill_instance_data(idx % side, idx / side, side, t, s, c);
        (*translations)[idx] = t;
        (*scales)[idx] = s;
        (*colors)[idx] = c;
    }

    auto node = asg::InstancingNode::create();
    node->translations = translations;
    node->scales = scales;
    node->colors = colors;
    node->add_child(asg::create_box());

    auto root = asg::Group::create();
    root->add_child(node);
    return root;
}

// 分块剔除用的一格：节点 + 其包围球（center/radius）。
struct Tile
{
    asg::ref_ptr<asg::InstancingNode> node;
    asg::vec3 center{};
    float radius = 0.0f;
};

// 分块档：网格切成 `tile_size × tile_size`，每块一个 `InstancingNode`（逐块可独立显隐）。
asg::ref_ptr<asg::Node> build_scene_tiled(std::uint32_t count, std::uint32_t tile_size, float& field_extent,
                                          std::vector<Tile>& tiles)
{
    const std::uint32_t side = grid_side(count);
    field_extent = static_cast<float>(side) * k_spacing;

    auto root = asg::Group::create();
    const std::uint32_t tiles_per_side = (side + tile_size - 1) / tile_size;
    // AABB 外扩余量：抖动 ±0.3 + 最大半边长 0.6（scale 1.2 × 0.5）。
    const float pad = 0.9f;

    for (std::uint32_t ty = 0; ty < tiles_per_side; ++ty)
    {
        for (std::uint32_t tx = 0; tx < tiles_per_side; ++tx)
        {
            const std::uint32_t i0 = tx * tile_size;
            const std::uint32_t j0 = ty * tile_size;
            const std::uint32_t i1 = std::min(side, i0 + tile_size);
            const std::uint32_t j1 = std::min(side, j0 + tile_size);
            const std::uint32_t n = (i1 - i0) * (j1 - j0);
            if (n == 0)
            {
                continue;
            }

            auto translations = asg::Vec3Array::create(n);
            auto scales = asg::Vec3Array::create(n);
            auto colors = asg::Vec3Array::create(n);
            std::uint32_t local = 0;
            for (std::uint32_t j = j0; j < j1; ++j)
            {
                for (std::uint32_t i = i0; i < i1; ++i, ++local)
                {
                    asg::vec3 t;
                    asg::vec3 s;
                    asg::vec3 c;
                    fill_instance_data(i, j, side, t, s, c);
                    (*translations)[local] = t;
                    (*scales)[local] = s;
                    (*colors)[local] = c;
                }
            }

            auto node = asg::InstancingNode::create();
            node->translations = translations;
            node->scales = scales;
            node->colors = colors;
            node->add_child(asg::create_box());
            root->add_child(node);

            const float half = static_cast<float>(side - 1) * 0.5f;
            const asg::vec3 mn{(static_cast<float>(i0) - half) * k_spacing - pad, -0.6f,
                               (static_cast<float>(j0) - half) * k_spacing - pad};
            const asg::vec3 mx{(static_cast<float>(i1 - 1) - half) * k_spacing + pad, 0.6f,
                               (static_cast<float>(j1 - 1) - half) * k_spacing + pad};
            Tile tile;
            tile.node = node;
            tile.center = (mn + mx) * 0.5f;
            tile.radius = asg::length((mx - mn) * 0.5f);
            tiles.push_back(std::move(tile));
        }
    }
    return root;
}

// 每帧视锥剔除（`apply(FrameEvent&)` 在 render 之前被 Viewer 派发）：
// 以包围球对相机视锥（视锥方向 + 近/远平面）做**保守**测试，可见 tile 置 `mask_all`、否则 `mask_off`。
// 渲染遍历在 `scene_collect.h` 的掩码门处剪掉 `mask_off` 子树 ⇒ 只提交可见 tile。
class CullHandler : public asg::Inherit<asg::Visitor, CullHandler>
{
public:
    CullHandler(asg::ref_ptr<asg::Camera> camera, const std::vector<Tile>* tiles, float fov_y, float z_near,
                float z_far) :
        camera_(std::move(camera)),
        tiles_(tiles),
        fov_y_(fov_y),
        z_near_(z_near),
        z_far_(z_far)
    {
    }

    void apply(asg::FrameEvent&) override { cull(); }

    const char* class_name() const noexcept override { return "instancing::CullHandler"; }

private:
    void cull()
    {
        const asg::ref_ptr<asg::LookAt> look_at = camera_->view_matrix().cast<asg::LookAt>();
        if (!look_at)
        {
            return;
        }
        const asg::vec3 forward = asg::normalize(look_at->center - look_at->eye);
        const asg::vec3 right = asg::normalize(asg::cross(forward, look_at->up));
        const asg::vec3 up = asg::cross(right, forward);
        const float tan_y = std::tan(fov_y_ * 0.5f);
        const float tan_x = tan_y * camera_->aspect_ratio();

        for (const Tile& tile : *tiles_)
        {
            const asg::vec3 delta = tile.center - look_at->eye;
            const float depth = asg::dot(delta, forward);
            bool visible = true;
            if (depth < -tile.radius)
            {
                visible = false; // 完全在眼后
            }
            else if (depth - tile.radius > z_far_)
            {
                visible = false; // 远平面外
            }
            else if (depth + tile.radius < z_near_)
            {
                visible = false; // 近平面内
            }
            else
            {
                const float t = std::max(depth, z_near_);
                const float v = t * tan_y + tile.radius;
                const float h = t * tan_x + tile.radius;
                if (std::abs(asg::dot(delta, up)) > v)
                {
                    visible = false;
                }
                else if (std::abs(asg::dot(delta, right)) > h)
                {
                    visible = false;
                }
            }
            tile.node->set_mask(visible ? asg::mask_all : asg::mask_off);
        }
    }

    asg::ref_ptr<asg::Camera> camera_;
    const std::vector<Tile>* tiles_;
    float fov_y_;
    float z_near_;
    float z_far_;
};

} // namespace

int main(int argc, char* argv[])
{
    // Windows 上 `argv` 是系统 ANSI（中文即 GBK）⇒ 中文路径会在此处损坏；
    // 转 UTF-8 后再交给 `CommandLine` / `Path`（见 argv_utf8.h 的说明）。
    asg::config::ArgvUtf8 utf8_args(argc, argv);
    argc = utf8_args.argc();
    argv = utf8_args.argv();
    asg::CommandLine command_line(&argc, argv);
    const auto backend = asg::backend_from_name(command_line.value("vk", {"-m", "--mode"}),
                                                asg::RenderEngine::Backend::Vulkan);
    const std::int64_t threads_value = command_line.value(0, {"--threads"});
    const int worker_threads = static_cast<int>(threads_value > 0 ? threads_value : 0);
    const std::uint32_t msaa = (command_line.value(1, {"--msaa"}) == 4) ? 4u : 1u;
    const auto env_path = command_line.value({"--env"});
    const auto env_intensity_text = command_line.value({"--env-intensity"});
    const bool no_cull = command_line.has({"--no-cull"});
    // v7 `V7.2`：GPU 剔除（compute cull + `DrawIndexedIndirect`；**仅现代三端**）。
    // 通过环境变量交给 `ModernPath::create()`（临时口径，后续接 `RenderSettings`）。
    // v7 `V7.2`：GPU 剔除（`RenderSettings::gpu_cull`；**仅现代三端**）。
    bool gpu_cull = command_line.has({"--gpu-cull"});
    // v7 `M3`：**GL 也支持 GPU 剔除**（cull CS → args CS → `DrawIndexedIndirect`，见 `gl_unify.md`）。
    // 旧的"GL 不可用 ⇒ 退回属性档"已删除（那条依据是「DG GL 不重放 per-draw 状态」，实测已推翻）。
    std::uint32_t tile_size = 64;
    if (const auto text = command_line.value({"--tile-size"}))
    {
        tile_size = std::max(16u, static_cast<std::uint32_t>(std::strtoul(text->c_str(), nullptr, 10)));
    }
    // 实例数（默认 100 万）。
    std::uint32_t instance_count = 1000000u;
    if (const auto text = command_line.value({"--instances", "-n"}))
    {
        instance_count = static_cast<std::uint32_t>(std::strtoul(text->c_str(), nullptr, 10));
        instance_count = std::max(1u, instance_count);
    }

    // HDR 环境（可选）：挂环境光上，backend 首帧烘焙 IBL；加载失败退化为程序天空。
    asg::ref_ptr<asg::Image> environment;
    // v8（2026-11-10）：默认环境强度 0.1 → 1.0（与 model_viewer 的 `attach_default_lights` 同口径）。
    // 0.1 会把环境压到 10%，只靠镜面反射的金属/玻璃几乎全黑；1.0 = 按烘焙原值使用。
    float env_intensity = 1.0f;
    if (env_path)
    {
        environment = asg::read_hdr(asg::Path{*env_path});
        if (environment)
        {
            asg::info("[instancing] environment '{}' loaded ({}x{})", *env_path, environment->width(),
                      environment->height());
        }
        else
        {
            asg::warn("[instancing] --env '{}' could not be loaded; using procedural sky", *env_path);
        }
    }
    if (env_intensity_text)
    {
        env_intensity = static_cast<float>(std::strtod(env_intensity_text->c_str(), nullptr));
    }

    // 场景：默认分块（可剔除），`--no-cull` 单档。
    float field_extent = 1.0f;
    std::vector<Tile> tiles;
    asg::ref_ptr<asg::Node> scene;
    const std::uint32_t side = grid_side(instance_count);
    if (no_cull)
    {
        scene = build_scene_single(instance_count, field_extent);
    }
    else
    {
        scene = build_scene_tiled(instance_count, tile_size, field_extent, tiles);
    }
    asg::info("[instancing] {} instances (grid {}x{}, {} tile(s)) field extent {:.0f}", instance_count, side, side,
              no_cull ? 1u : static_cast<std::uint32_t>(tiles.size()), field_extent);
    if (backend == asg::RenderEngine::Backend::OpenGL)
    {
        asg::warn("[instancing] OpenGL: per-instance color ignored (16-attr ceiling) => single-color cubes");
    }

    constexpr float k_fov_y = 3.14159265f / 3.0f;
    constexpr float k_aspect = 16.0f / 9.0f;
    const float radius = field_extent * 0.75f; // 场地半对角线近似
    const float dist = radius / std::tan(k_fov_y * 0.5f) * 1.25f;
    const asg::vec3 eye = asg::normalize(asg::vec3{0.55f, 0.75f, 1.0f}) * dist;
    auto camera = asg::Camera::create();
    // ⚠️ near 取**小常量**、与场景尺度无关：引擎走**反深度投影**（`GREATER` + 清 0.0，见 backend PSO
    // 注释）⇒ 大 far/near 比值**不牺牲精度**，near 越小越好。此前 `radius * 0.01` 会把大场景的 near
    // 顶到 33（10M 时），相机稍近 / 俯视时近处整片被近裁剪面裁掉。far 给足（整场 + 任意缩放余量）。
    const float z_near = 1e-2f;
    const float z_far = field_extent * 100.0f;
    camera->set_perspective(k_fov_y, k_aspect, z_near, z_far);
    camera->set_look_at(eye, asg::vec3{0.0f, 0.0f, 0.0f}, asg::vec3{0.0f, 1.0f, 0.0f});

    auto viewer = asg::Viewer::create();
    viewer->window_traits().backend = backend;
    viewer->window_traits().title = "instancing";
    viewer->window_traits().num_worker_threads = worker_threads;
    if (msaa > 1 || gpu_cull)
    {
        auto render_settings = asg::Settings::create();
        render_settings->set(asg::RenderSettings{.sample_count = msaa, .gpu_cull = gpu_cull});
        viewer->window_traits().render_settings = render_settings;
        if (gpu_cull)
        {
            asg::info("[instancing] GPU culling ON (compute cull + indirect draw)");
        }
    }

    auto view = asg::View::create(camera, scene);
    attach_default_lights(*view, environment, env_intensity);
    viewer->set_view(view);

    viewer->add_event_handler(asg::CloseHandler::create());
    // 相机手感（大场景专用）：默认每格滚轮只缩 0.9 倍，而本示例的启动距离 ≈ field_extent×1.6
    //（444 的场 ⇒ ≈720）⇒ 想拉到"贴脸"要滚四十多格，体感就是"拉不动"。这里放大缩放速率，
    // 并把缩放下限从默认 1% 降到 0.1%（允许在实例之间穿行）。
    auto trackball = asg::Trackball::create(camera);
    trackball->zoom_scale = 3.0f;
    trackball->zoom_min_distance_ratio = 0.001f;
    viewer->add_event_handler(trackball);
    // 剔除处理器**最后注册**：FrameEvent 派发时 Trackball 已推进惯性 ⇒ 用最新相机姿态剔除。
    if (!tiles.empty())
    {
        viewer->add_event_handler(CullHandler::create(camera, &tiles, k_fov_y, z_near, z_far));
    }

    viewer->run();
    return 0;
}
