// OSGB 查看器（v8 B.3 解析层）：读 .osgb/.osgt → SceneIR → asg 场景图 → 显示。
// 用法：osgb_probe <file.osgb> [-m <backend>]
//
// 相比旧"探针"（只打印类名统计），本示例把 generic-osgb 的 SceneIR 经
// `asg::db::read_osgb`（AsgSceneBuilder）映射成 asg 场景图，并用 `asg::show` 渲染。
// 首期覆盖：几何（顶点/法线/颜色/UV + 索引）、树（Geode/Group/MatrixTransform）、
// LOD/PagedLOD（range/分页文件名）、基础材质（diffuse→base_color、emission→emissive）。

#include <asg/app/quickstart.h> // asg::show + QuickstartOptions
#include <asg/app/viewer.h>     // Viewer（--stats 的每帧回调要用 database_pager()）
#include <asg/core/visit.h>     // asg::visit<ComputeBounds>
#include <asg/db/model.h>       // asg::db::read_osgb / debug_osgb
#include <asg/db/osgb_reader_writer.h> // OSGB 读插件：注入 DatabasePager 使分页瓦片可加载
#include <asg/io/io_options.h>  // IoOptions（诊断：asg::read 分发）
#include <asg/io/path_util.h>   // path_from_argv：argv 是系统 ANSI（GBK）
#include <asg/io/read.h>        // asg::read（诊断）
#include <asg/maths/vec3.h> // vec3 / dvec3
#include <asg/nodes/compute_bounds.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/nodes/lod.h>
#include <asg/nodes/matrix_transform.h>
#include <asg/nodes/paged_lod.h>

#include "crash_dump.h" // 崩溃转储（.dmp，供 VS / WinDbg 打开看调用栈）

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib> // _putenv_s（--no-texture 开关）
#include <cstring> // std::strcmp
#include <filesystem> // 目录模式：扫描 Tile_*/Tile_*.osgb

// 诊断：递归打印场景结构（类型 / 顶点数 / range / 分页文件名 / 变换）。
static void dump_node(asg::Node& node, int depth)
{
    const char* kind = "Node";
    if (dynamic_cast<asg::PagedLOD*>(&node) != nullptr)
    {
        kind = "PagedLOD";
    }
    else if (dynamic_cast<asg::LOD*>(&node) != nullptr)
    {
        kind = "LOD";
    }
    else if (dynamic_cast<asg::MatrixTransform*>(&node) != nullptr)
    {
        kind = "MatrixTransform";
    }
    else if (dynamic_cast<asg::Group*>(&node) != nullptr)
    {
        kind = "Group";
    }
    else if (dynamic_cast<asg::Geometry*>(&node) != nullptr)
    {
        kind = "Geometry";
    }

    std::printf("%*s%s", depth * 2, "", kind);
    if (auto* g = dynamic_cast<asg::Geometry*>(&node); g != nullptr)
    {
        std::printf("  verts=%u idx=%u mat=%s tex=%s",
                    g->vertex_array != nullptr ? static_cast<unsigned>(g->vertex_array->value_count()) : 0u,
                    g->indices != nullptr ? static_cast<unsigned>(g->indices->value_count()) : 0u,
                    g->material != nullptr ? "yes" : "no",
                    (g->material != nullptr && g->material->base_color_image != nullptr) ? "yes" : "no");
    }
    if (auto* l = dynamic_cast<asg::LOD*>(&node); l != nullptr)
    {
        const asg::dvec3 bc = (l->bound != nullptr) ? l->bound->center : asg::dvec3{};
        const double br = (l->bound != nullptr) ? l->bound->radius : -1.0;
        std::printf("  ranges=%u children=%u bound_c=(%.2f,%.2f,%.2f) bound_r=%.2f mode=%s",
                    static_cast<unsigned>(l->ranges.size()), static_cast<unsigned>(l->children().size()), bc.x, bc.y,
                    bc.z, br, l->range_mode == asg::RangeMode::PixelSizeOnScreen ? "pixel" : "dist");
        for (const auto& r : l->ranges)
        {
            std::printf(" [%.4g,%.4g]", r.min_range, r.max_range);
        }
    }
    if (auto* p = dynamic_cast<asg::PagedLOD*>(&node); p != nullptr)
    {
        std::printf("  files=%u dbpath='%s'", static_cast<unsigned>(p->filenames.size()), p->database_path.c_str());
        for (const auto& f : p->filenames)
        {
            std::printf(" '%s'", f.c_str());
        }
    }
    if (auto* mt = dynamic_cast<asg::MatrixTransform*>(&node); mt != nullptr)
    {
        const auto& m = mt->matrix;
        std::printf("  tx=(%.2f,%.2f,%.2f)", m[3][0], m[3][1], m[3][2]);
    }
    std::printf("\n");

    if (auto* grp = dynamic_cast<asg::Group*>(&node); grp != nullptr)
    {
        for (const auto& child : grp->children())
        {
            if (child != nullptr)
            {
                dump_node(*child, depth + 1);
            }
        }
    }
}

// 运行时统计（`--stats`）：递归统计 PagedLOD 数量与各级加载状态。
// `loaded` = 该级已有 child；`pending` = 该级有 filename 但 child 为空（等 DatabasePager 加载）。
struct SceneStats
{
    std::size_t paged = 0;    // PagedLOD 节点数
    std::size_t levels = 0;   // 这些节点声明的级总数
    std::size_t loaded = 0;   // 已加载的级
    std::size_t pending = 0;  // 待加载的级（有 filename、child 为空）
};

static void accumulate_stats(const asg::Node& node, SceneStats& stats)
{
    if (const auto* paged = dynamic_cast<const asg::PagedLOD*>(&node); paged != nullptr)
    {
        ++stats.paged;
        const auto& children = paged->children();
        stats.levels += children.size();
        for (std::size_t i = 0; i < children.size(); ++i)
        {
            const bool has_file = i < paged->filenames.size() && !paged->filenames[i].empty();
            if (children[i] != nullptr)
            {
                ++stats.loaded;
            }
            else if (has_file)
            {
                ++stats.pending;
            }
        }
    }
    if (const auto* grp = dynamic_cast<const asg::Group*>(&node); grp != nullptr)
    {
        for (const auto& child : grp->children())
        {
            if (child != nullptr)
            {
                accumulate_stats(*child, stats);
            }
        }
    }
}

// 场景里**最小有界**的 LOD range max —— 倾斜摄影"近看细模"的切换距离。
// 相机必须小于它才落在细模级内（v8 B.3 收集口径）；无界的"外部粗模级"（FLT_MAX）跳过。
static float finest_lod_range(asg::Node& node)
{
    float out = 0.0f; // 0 = 尚未找到
    if (auto* l = dynamic_cast<asg::LOD*>(&node); l != nullptr)
    {
        for (const auto& r : l->ranges)
        {
            if (r.max_range >= 1e30f)
            {
                continue; // 跳过补级出来的无界"外部粗模级"
            }
            if (out <= 0.0f || r.max_range < out)
            {
                out = r.max_range;
            }
        }
    }
    if (auto* grp = dynamic_cast<asg::Group*>(&node); grp != nullptr)
    {
        for (const auto& child : grp->children())
        {
            if (child != nullptr)
            {
                const float value = finest_lod_range(*child);
                if (value > 0.0f && (out <= 0.0f || value < out))
                {
                    out = value;
                }
            }
        }
    }
    return out;
}

// 场景里**最大的有界** LOD range max —— 目录模式用：相机必须进到「某个瓦片的 range」内，
// 否则 `select_child` 全部返回 -1 ⇒ 全部 fallback 到粗模（表现为「整体很糊」）。
static float largest_lod_range(asg::Node& node)
{
    float out = 0.0f;
    if (auto* l = dynamic_cast<asg::LOD*>(&node); l != nullptr)
    {
        for (const auto& r : l->ranges)
        {
            if (r.max_range >= 1e30f)
            {
                continue; // 跳过拆级出来的无界「外部粗模级」
            }
            if (r.max_range > out)
            {
                out = r.max_range;
            }
        }
    }
    if (auto* grp = dynamic_cast<asg::Group*>(&node); grp != nullptr)
    {
        for (const auto& child : grp->children())
        {
            if (child != nullptr)
            {
                const float value = largest_lod_range(*child);
                if (value > out)
                {
                    out = value;
                }
            }
        }
    }
    return out;
}

// 目录模式：扫描 `<dir>/Tile_*/<Tile_*>.osgb`（ContextCapture 的瓦片组织），
// 逐个 `read_osgb` 后合并成一个 Group —— 这样传 `Data` 目录就能「整片测区一起加载」。
// 每个瓦片自己的根 PagedLOD 仍会按距离逐级加载子瓦片（DatabasePager 递归收集）。
static asg::ref_ptr<asg::Group> load_tile_directory(const asg::Path& dir, std::size_t limit = 0)
{
    auto root = asg::Group::create();
    std::error_code ec;
    std::size_t loaded = 0;
    std::size_t skipped = 0;
    // `asg::Path` 内部是宽字符（Windows）⇒ 用 `wstring()` 无损转换（`string()` 会转 ANSI，
    // 中文路径二次转换容易乱码，导致 read_osgb 找不到文件）。
    const auto fs_dir = std::filesystem::path(dir.wstring());
    for (const auto& entry : std::filesystem::directory_iterator(fs_dir, ec))
    {
        if (limit > 0 && loaded >= limit)
        {
            std::printf("[tiles] 达到 --limit %zu，停止扫描\n", limit);
            break;
        }
        if (!entry.is_directory())
        {
            continue;
        }
        const auto tile_dir = entry.path();
        const std::string name = tile_dir.filename().string();
        const auto tile_file = tile_dir / (name + ".osgb");
        if (!std::filesystem::exists(tile_file))
        {
            continue; // 不是瓦片目录（或该目录没有同名根瓦片）
        }
        auto tile = asg::db::read_osgb(asg::Path(tile_file.wstring()));
        if (tile != nullptr)
        {
            root->add_child(tile);
            std::printf("[tiles] loaded %s\n", name.c_str());
            ++loaded;
            if (limit > 0 && limit <= 3)
            {
                dump_node(*tile, 1); // 少量瓦片时打印结构，确认 PagedLOD 是否拆级
            }
        }
        else
        {
            std::printf("[tiles] SKIP   %s\n", name.c_str());
            ++skipped;
        }
    }
    std::printf("[tiles] 共 %zu 个瓦片（跳过 %zu）\n", loaded, skipped);
    return loaded > 0 ? root : asg::ref_ptr<asg::Group>();
}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0); // 无缓冲：诊断输出重定向到文件时也能即时看到
    // 选项：--no-texture（纯色渲染，区分「几何问题」与「贴图采样问题」）、
    //       --limit N（目录模式下最多加载 N 个瓦片，Data 目录常有几百个）、
    //       --stats [N]（运行时每 N 帧打印一次分页统计，默认 60）、
    //       --dump-cull（每 60 帧打印视锥剔除计数）、
    //       --dump-order（每帧打印绘制顺序，v7 探针，刷屏严重）、
    //       --no-show（只做静态诊断，不开窗口）。
    // ⇒ **对外只有命令行**；DLL 侧需要的开关在这里转成环境变量（跨 DLL 无传参通道）。
    std::size_t tile_limit = 0;
    std::size_t stats_interval = 0; // 0 = 关闭
    bool no_show = false;
    const char* dump_dir = nullptr; // 崩溃转储目录（nullptr ⇒ exe 目录 / 环境变量）
    bool enable_dump = true;
    bool crash_test = false; // 仅用于验证「崩溃 → 写出 .dmp」这条链路
    for (int i = 2; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--no-texture") == 0)
        {
            _putenv_s("ASG_OSGB_NO_TEXTURE", "1");
        }
        else if (std::strcmp(argv[i], "--limit") == 0 && i + 1 < argc)
        {
            tile_limit = static_cast<std::size_t>(std::strtoull(argv[++i], nullptr, 10));
        }
        else if (std::strcmp(argv[i], "--dump-cull") == 0)
        {
            // 视锥剔除探针（打印在 `asgd.dll` 的 `record_traversal.cpp` 里）——跨 DLL 没有传参
            // 通道，所以这里用 `_putenv_s` 设环境变量，对外仍只是一个命令行开关。
            _putenv_s("ASG_DUMP_CULL", "1");
        }
        else if (std::strcmp(argv[i], "--dump-order") == 0)
        {
            // 绘制顺序探针（v7 `V7.3`）：同样在 DLL 侧读。
            _putenv_s("ASG_DUMP_DRAW_ORDER", "1");
        }
        else if (std::strcmp(argv[i], "--stats") == 0)
        {
            stats_interval = 60; // 默认每 60 帧
            if (i + 1 < argc && argv[i + 1][0] != '-')
            {
                const unsigned long long v = std::strtoull(argv[++i], nullptr, 10);
                if (v > 0)
                {
                    stats_interval = static_cast<std::size_t>(v);
                }
            }
        }
        else if (std::strcmp(argv[i], "--no-show") == 0)
        {
            no_show = true;
        }
        else if (std::strcmp(argv[i], "--dump-dir") == 0 && i + 1 < argc)
        {
            dump_dir = argv[++i]; // 崩溃转储输出目录（默认 exe 目录 / ASG_CRASH_DUMP_DIR）
        }
        else if (std::strcmp(argv[i], "--no-dump") == 0)
        {
            enable_dump = false; // 关掉崩溃转储（例如在调试器下不想被拦）
        }
        else if (std::strcmp(argv[i], "--crash-test") == 0)
        {
            crash_test = true; // 自检：故意触发一次访问违例，验证 dump 能写出来
        }
    }

    // 崩溃转储：越早装越好（窗口/渲染初始化阶段的崩溃也能抓到）。
    if (enable_dump)
    {
        install_crash_dump_handler(dump_dir);
    }

    if (crash_test)
    {
        std::printf("[crash] --crash-test：故意触发访问违例（用于验证转储链路）\n");
        std::fflush(stdout);
        volatile int* invalid = nullptr;
        *invalid = 1; // 故意崩：应写出 crash_*.dmp 后终止
        return 1;
    }
    if (argc < 2)
    {
        std::printf("usage: osgb_probe <file.osgb | tile-dir | Data-dir>\n"
                    "                   [--limit N] [--stats [N]] [--no-texture] [--no-show]\n"
                    "                   [--dump-cull] [--dump-order]\n"
                    "                   [--dump-dir DIR] [--no-dump] [--crash-test]\n");
        return 1;
    }
    const asg::Path path = asg::path_from_argv(argv[1]);
    const bool directory_mode = std::filesystem::is_directory(std::filesystem::path(path.wstring()));

    asg::ref_ptr<asg::Node> scene;
    if (directory_mode)
    {
        // 目录模式：传 `.../Data` 即加载整片测区（每个 `Tile_*` 子目录一个根瓦片）。
        std::printf("=== 目录模式：%s ===\n", path.string().c_str());
        scene = load_tile_directory(path, tile_limit);
        if (!scene)
        {
            std::printf("read_osgb: 目录里没有找到 'Tile_*/Tile_*.osgb'\n");
            return 1;
        }
    }
    else
    {
        // 1. 类名统计（保留旧探针能力，验证"文件能读 + 实际类子集"）。
        const std::string stats = asg::db::debug_osgb(path);
        std::printf("%s\n", stats.c_str());

        // 2. 读成 asg 场景图（SceneIR → AsgSceneBuilder）。
        scene = asg::db::read_osgb(path);
        if (!scene)
        {
            std::printf("read_osgb: failed to build scene\n");
            return 1;
        }

        // 3. 诊断：打印场景树（目录模式下整片树太大，不打印）。
        std::printf("=== scene tree ===\n");
        dump_node(*scene, 0);
    }


    // 4. 世界包围盒 → 相机适配（倾斜摄影可能很大，默认 eye 会看不到）。
    const auto bounds = asg::visit<asg::ComputeBounds>(scene.get()).bounds;
    if (!bounds.valid())
    {
        std::printf("read_osgb: scene has no vertex data\n");
        return 1;
    }
    std::printf("bounds: min(%.2f, %.2f, %.2f) max(%.2f, %.2f, %.2f)\n", bounds.min.x, bounds.min.y, bounds.min.z,
                bounds.max.x, bounds.max.y, bounds.max.z);

    const asg::vec3 center{static_cast<float>((bounds.min.x + bounds.max.x) * 0.5),
                           static_cast<float>((bounds.min.y + bounds.max.y) * 0.5),
                           static_cast<float>((bounds.min.z + bounds.max.z) * 0.5)};
    const asg::vec3 size{static_cast<float>(bounds.max.x - bounds.min.x),
                         static_cast<float>(bounds.max.y - bounds.min.y),
                         static_cast<float>(bounds.max.z - bounds.min.z)};
    const float radius = asg::length(size) * 0.5f;
    constexpr float k_fov_y = 3.14159265f / 3.0f;
    float dist = radius / std::tan(k_fov_y * 0.5f) * 1.2f;
    // LOD 适配：单文件模式下相机必须落在瓦片切换距离之内，否则选级剔除一切 ⇒ 空场景。
    // 目录模式下各瓦片 range 不同，强行 clamp 会「只贴着一个瓦片」，故跳过。
    // 目录模式用「最大有界 range」（相机进到某个瓦片内即可，不能按最小 range 贴一个瓦片）；
    // 单文件模式用「最小有界 range」（那份数据的近看级阈值）。
    const float lod_limit = directory_mode ? largest_lod_range(*scene) : finest_lod_range(*scene);
    if (lod_limit > 0.0f && dist > lod_limit * 0.9f)
    {
        dist = lod_limit * 0.9f;
    }
    std::printf("camera: center(%.2f,%.2f,%.2f) dist=%.2f (lod_limit=%.2f)\n", center.x, center.y, center.z, dist,
                lod_limit);

    asg::QuickstartOptions options;
    options.eye = center + asg::normalize(asg::vec3{0.6f, 0.4f, 1.0f}) * dist;
    options.center = center;
    // 反深度投影：near 不能太小（太小压缩近处精度），far 可以很大。
    // 公式：near = radius*0.01（下限 0.01），far = radius*1000。
    options.near_z = radius * 0.01f > 0.01f ? radius * 0.01f : 0.01f;
    options.far_z = radius * 1000.0f;
    // 注册 OSGB 读插件：分页调度器拉远加载子瓦片（.osgb）时走它。
    options.reader_writers.push_back(asg::db::OsgbReaderWriter::create());

    if (no_show)
    {
        return 0; // 诊断模式：打印完直接退出（确保 stdout 正常 flush，不被强杀截断）
    }

    if (stats_interval > 0)
    {
        // 运行时统计：每 `stats_interval` 帧打印一次分页状态（不改变渲染行为）。
        // `scene` 按值捕获（ref_ptr）⇒ 场景的生命周期跟着回调走，不会悬垂。
        options.per_frame = [scene, stats_interval](asg::Viewer& viewer, std::uint64_t frame)
        {
            if (frame % stats_interval != 0)
            {
                return;
            }
            SceneStats stats;
            if (scene != nullptr)
            {
                accumulate_stats(*scene, stats);
            }
            std::printf("[stats] frame %llu paged=%zu levels=%zu loaded=%zu pending=%zu in_flight=%zu\n",
                        static_cast<unsigned long long>(frame), stats.paged, stats.levels, stats.loaded,
                        stats.pending, viewer.database_pager().in_flight());
        };
    }

    return asg::show(scene, options);
}
