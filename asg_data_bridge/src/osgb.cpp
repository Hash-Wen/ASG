// ---------------------------------------------------------------------------
// OSGB 探针（v8 B.3 解析层的第一步）：用 generic-osgb（零 OSG 依赖，MIT）读
// `.osgb/.osgt`，输出**对象类名统计**，验证"文件能读 + 实际类子集"。
//
// ⚠️ `loadRewrappers()` 依赖 461 个静态注册器（`RegisterWrapperProxy`）—— CMake
//    必须对 `osgVerseGenericReserializer` 加 whole-archive，否则链接器丢弃它们，
//    loadRewrappers() 返回 false（读文件静默失败）。
// ---------------------------------------------------------------------------

#include <asg/db/model.h>

#include <asg/core/array.h> // Vec3Array / Vec2Array / Vec4Array / UIntArray
#include <asg/core/array2d.h> // Array2D<ubvec4>（Image 像素，诊断用）
#include <asg/io/image_file.h> // decode_image（内嵌 JPEG）/ read_image_file（外部贴图）
#include <asg/io/logger.h>
#include <asg/io/path.h>
#include <asg/io/path_util.h> // path_to_ansi：中文路径 → 系统 ANSI（generic-osgb 的 ifstream 只认这个）
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/nodes/lod.h>
#include <asg/nodes/matrix_transform.h>
#include <asg/nodes/paged_lod.h>
#include <asg/state/material.h>

#include <GenericReader.h>
#include <SceneIR.h>

#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace asg::db
{

std::string debug_osgb(const Path& filename)
{
    // 1. 确保 rewrapper 已注册（静态注册器，whole-archive 保活）。
    if (!osgVerse::loadRewrappers())
    {
        return "generic-osgb: loadRewrappers() failed（wrapper 注册器被链接器丢弃？检查 whole-archive）";
    }

    // 2. 读成中立 IR（不产生任何引擎对象）。
    // ⚠️ 中文路径：generic-osgb 内部用 `std::ifstream(const std::string&)`（系统 ANSI），
    //    而 `Path::string()` 是 UTF-8 ⇒ 必须转 ANSI 再传，否则中文目录乱码、文件打不开。
    const std::string ansi = path_to_ansi(filename);
    osgVerse::SceneIR ir;
    if (!osgVerse::readSceneIR(ansi, ir))
    {
        return "generic-osgb: readSceneIR() failed: " + filename.string();
    }

    // 3. 统计类名（IR 视图：这个文件里有哪些 osg 类）。
    std::map<std::string, int> counts;
    for (const auto& obj : ir.objects)
    {
        ++counts[obj.className];
    }

    std::ostringstream oss;
    oss << "generic-osgb: " << filename.string() << '\n'
        << "  objects=" << ir.objects.size() << " events=" << ir.events.size() << '\n';
    for (const auto& [name, count] : counts)
    {
        oss << "  " << name << " x" << count << '\n';
    }
    return oss.str();
}

// ---------------------------------------------------------------------------
// AsgSceneBuilder：把 generic-osgb 的 SceneIR（中立 IR）映射成 asg 场景图。
//
// ISceneBuilder 契约（SceneIR.h）：buildScene() 按读序回放 events ——
//   CREATE_OBJECT → onObject（据 className / payload 建 asg 对象）；
//   APPLY_COMMAND → onCommand（据 cmd.name 设字段 / 挂载）。
// 引用（IRArg::OBJECT）经 `ir.resolve(type, id)` 定位到目标对象索引，再取 built_[idx]。
// ---------------------------------------------------------------------------
namespace
{

// ---------------------------------------------------------------------------
// 图集 padding edge-extend（倾斜摄影专用）。
//
// OSGB 的贴图是**纹理图集**：有效块之间/边缘是大片**纯黑 padding**（这批数据 256×256 里
// 下半 34% 全黑）。而 asg 的 `TextureCache::prepare_texture` 对整张图**无条件**做 box-filter
// 生成 mip 链 ⇒ 高 mip 会把黑 padding 平均进有效纹素，表现为「中远距整片发黑、块边界黑三角」。
//
// Smart3D 导出时会把 padding 用最近的有效像素填满（edge-extend），这批数据没做。这里在
// 读入时补上：多轮 4-邻域膨胀，把「纯黑（RGB<4）」像素替换为邻居平均值，直到填满或达上限。
// 纯黑在倾斜摄影里几乎只可能是 padding（真实场景极少有 RGB=0 的纹理），因此足够安全。
// ---------------------------------------------------------------------------
void extend_image_padding(Image& image)
{
    auto* pixels = dynamic_cast<Array2D<ubvec4>*>(image.data.get());
    if (pixels == nullptr)
    {
        return;
    }
    const std::uint32_t w = pixels->width();
    const std::uint32_t h = pixels->height();
    if (w < 2 || h < 2)
    {
        return;
    }

    const std::size_t n = static_cast<std::size_t>(w) * h;
    // JPEG 有损压缩后的「padding 黑」不是精确 (0,0,0)，实测落在 RGB 5~15；阈值取 12。
    // 倾斜摄影里真实暗纹理（阴影）一般 > 20，不会误伤。
    constexpr std::uint8_t k_black = 12;
    auto is_black = [](const ubvec4& p) { return p.x < k_black && p.y < k_black && p.z < k_black; };

    std::vector<ubvec4> prev(n);
    std::size_t remaining = 0;
    for (std::uint32_t y = 0; y < h; ++y)
    {
        for (std::uint32_t x = 0; x < w; ++x)
        {
            const ubvec4 p = (*pixels)(x, y);
            prev[static_cast<std::size_t>(y) * w + x] = p;
            if (is_black(p))
            {
                ++remaining;
            }
        }
    }
    if (remaining == 0 || remaining == n)
    {
        return; // 没有 padding（或全黑）⇒ 不动
    }

    std::vector<ubvec4> next = prev;
    // 只需把 padding **边界**填几像素（防 mip 链把黑色平均进有效纹素），不需要填满整片 padding：
    // 深层的 padding 本来就采样不到，填满只会白白拖慢加载（512×512 从 ~250ms 降到 ~30ms）。
    const std::uint32_t k_max_expand = 64;
    const std::uint32_t full_iter = w > h ? w : h;
    const std::uint32_t max_iter = full_iter > k_max_expand ? k_max_expand : full_iter;
    for (std::uint32_t iter = 0; iter < max_iter && remaining > 0; ++iter)
    {
        std::size_t still_black = 0;
        std::size_t filled = 0;
        for (std::uint32_t y = 0; y < h; ++y)
        {
            for (std::uint32_t x = 0; x < w; ++x)
            {
                const std::size_t i = static_cast<std::size_t>(y) * w + x;
                if (!is_black(prev[i]))
                {
                    next[i] = prev[i];
                    continue;
                }
                // 4-邻域里非黑邻居的平均（用整数累加，避免浮点/溢出问题）
                std::uint32_t r = 0;
                std::uint32_t g = 0;
                std::uint32_t b = 0;
                std::uint32_t a = 0;
                std::uint32_t count = 0;
                auto take = [&](const ubvec4& p) {
                    if (!is_black(p))
                    {
                        r += p.x;
                        g += p.y;
                        b += p.z;
                        a += p.w;
                        ++count;
                    }
                };
                if (x > 0) { take(prev[i - 1]); }
                if (x + 1 < w) { take(prev[i + 1]); }
                if (y > 0) { take(prev[i - w]); }
                if (y + 1 < h) { take(prev[i + w]); }

                if (count > 0)
                {
                    next[i] = ubvec4(static_cast<std::uint8_t>(r / count), static_cast<std::uint8_t>(g / count),
                                     static_cast<std::uint8_t>(b / count), static_cast<std::uint8_t>(a / count));
                    ++filled;
                }
                else
                {
                    next[i] = prev[i];
                    ++still_black;
                }
            }
        }
        prev.swap(next);
        remaining = still_black;
        if (filled == 0)
        {
            // 这一轮**没有任何像素被填** ⇒ 剩下的黑全是「四邻域全黑」的 padding 内部，
            // 再迭代也不会有进展（除非图有上百万像素级的超深 padding）。提前结束，
            // 省掉剩下的全图扫描（这类贴图在加载线程里，直接决定瓦片 ready 时间）。
            break;
        }
    }

    // 写回
    for (std::uint32_t y = 0; y < h; ++y)
    {
        for (std::uint32_t x = 0; x < w; ++x)
        {
            (*pixels)(x, y) = prev[static_cast<std::size_t>(y) * w + x];
        }
    }
}

class AsgSceneBuilder : public osgVerse::ISceneBuilder
{
public:
    explicit AsgSceneBuilder(const osgVerse::SceneIR& ir, std::string directory)
        : ir_(ir), directory_(std::move(directory))
    {
    }

    void onObject(const osgVerse::IRObject& obj, int index) override
    {
        grow(index);
        built_[index] = create_object(obj);
        // 根 = 第一个 parent==-1 的场景节点（osg 读序：根对象最先 CREATE）。
        if (root_ == nullptr && obj.parent < 0 && built_[index] != nullptr)
        {
            if (auto* node = built_[index]->cast<Node>(); node != nullptr)
            {
                root_ = built_[index].cast<Node>();
            }
        }
    }

    void onCommand(const osgVerse::IRObject& object, int index, const osgVerse::IRCommand& cmd) override
    {
        if (index < 0 || index >= static_cast<int>(built_.size()))
        {
            return;
        }
        // Texture2D / StateSet：asg 无对应类 ⇒ 命令走专门的记录逻辑（不依赖 built_[index]）。
        if (object.className == "osg::Texture2D")
        {
            handle_texture2d_command(index, cmd);
            return;
        }
        if (object.className == "osg::StateSet")
        {
            handle_stateset_command(index, cmd);
            return;
        }
        const auto target = built_[index];
        if (target == nullptr)
        {
            return;
        }
        apply_command(index, cmd, target);
    }

    // Texture2D：只关心它的 `Image` 属性（→ 贴图 Image）。
    void handle_texture2d_command(int index, const osgVerse::IRCommand& cmd)
    {
        if (cmd.name == "Image" && !cmd.args.empty())
        {
            texture_image_[index] = resolve_ref(cmd.args[0]);
        }
    }

    // StateSet：记录 `Material`（setAttribute）与第 0 纹理单元的 `Texture2D`（setTextureAttribute）。
    void handle_stateset_command(int index, const osgVerse::IRCommand& cmd)
    {
        if (cmd.name == "setAttribute" && !cmd.args.empty())
        {
            auto attribute = resolve_ref(cmd.args[0]);
            if (attribute != nullptr)
            {
                if (auto* material = attribute->cast<Material>(); material != nullptr)
                {
                    stateset_material_[index] = attribute.cast<Material>();
                }
            }
        }
        else if (cmd.name == "setTextureAttribute" && cmd.args.size() >= 3)
        {
            // 参数 = (单元索引 i, Texture2D 引用, 值)；只取第 0 单元做主色贴图。
            // ⚠️ 单元索引是 `unsigned int` ⇒ IRArg::UINT（值在 `.u`，不是 `.i`）。
            const bool unit_zero = (cmd.args[0].kind == osgVerse::IRArg::UINT && cmd.args[0].u == 0)
                                   || (cmd.args[0].kind == osgVerse::IRArg::INT && cmd.args[0].i == 0);
            if (unit_zero)
            {
                stateset_texture_[index] = resolve_index(cmd.args[1]);
            }
        }
    }

    void finish() override
    {
        // 1. OSGB 的 PagedLOD 文件名是相对路径（相对主瓦片目录），文件里通常不带 databasePath
        // ⇒ 补上主瓦片目录，否则 DatabasePager 用纯 filename 找不到子瓦片。
        for (std::size_t bi = 0; bi < built_.size(); ++bi)
        {
            ref_ptr<Object> obj = built_[bi];
            if (obj != nullptr)
            {
                // 包围体：把暂存的 center/radius 材料化成 `SphereBound`（`radius < 0` ⇒ 不设）。
                if (auto* lod = obj->cast<LOD>(); lod != nullptr && bi < lod_bound_radius_.size()
                    && lod_bound_radius_[bi] >= 0.0)
                {
                    dsphere s;
                    s.center = (bi < lod_bound_center_.size()) ? lod_bound_center_[bi] : dvec3{};
                    s.radius = lod_bound_radius_[bi];
                    lod->bound = SphereBound::create(s);
                }

                if (auto* paged = obj->cast<PagedLOD>(); paged != nullptr)
                {
                    if (paged->database_path.empty())
                    {
                        paged->database_path = directory_;
                    }
                    // ⚠️ 强制像素模式。`osgconv` 写出的 .osgt 明确是
                    //    `RangeMode PIXEL_SIZE_ON_SCREEN`，但 `generic-osgb` 解析出来是 0（距离）。
                    //    用距离解释会「越远加载越细的子瓦片」（反直觉，实测如此）；用像素尺寸解释才符合
                    //    「越近 → 像素越大 → 命中更大 range → 切更细的层」。
                    //    在解析器修正前，这里以 .osgt 为准。
                    paged->range_mode = RangeMode::PixelSizeOnScreen;
                    // 补齐空槽：`addChild` 只发 1 次（本地几何），但文件里声明了多条 range
                    // （实测 .osgt：`RangeList 2 { [0,R] , [R,1e30] }` + `RangeDataList 2 { "" , "L16" }`）。
                    // 这些「只有 range/filename、没有 child」的级必须建成 nullptr 占位，否则：
                    //   · `select_child` 长度校验失败（它要求 ranges.size() == children().size()）⇒ 返回 -1；
                    //   · `DatabasePager` 无法按索引回填。
                    const auto& declared =
                        (bi < lod_ranges_.size()) ? lod_ranges_[bi] : std::vector<LOD::Range>{};
                    while (paged->children().size() < declared.size())
                    {
                        const std::size_t c = paged->children().size();
                        const float lo = declared[c].min_range;
                        const float hi = declared[c].max_range;
                        const std::string fn =
                            (bi < paged_filenames_.size() && c < paged_filenames_[bi].size())
                                ? paged_filenames_[bi][c]
                                : std::string{};
                        paged->add_child(nullptr, lo, hi, fn);
                    }
                }
            }
        }

        // 2. 应用 StateSet → Geometry 的 Material + 主色贴图。
        //    链路：Geometry --StateSet--> StateSet --setAttribute--> Material
        //                                    --setTextureAttribute(0)--> Texture2D --Image--> Image
        for (std::size_t i = 0; i < built_.size() && i < geometry_stateset_.size(); ++i)
        {
            if (geometry_stateset_[i] < 0 || built_[i] == nullptr)
            {
                continue;
            }
            auto* geometry = built_[i]->cast<Geometry>();
            if (geometry == nullptr)
            {
                continue;
            }
            const std::size_t stateset = static_cast<std::size_t>(geometry_stateset_[i]);

            ref_ptr<Material> shared_material =
                (stateset < stateset_material_.size()) ? stateset_material_[stateset] : nullptr;
            ref_ptr<Material> material;
            // ⚠️ 共享的 osg::Material 会被**多个 Geometry** 引用（OSG 里很常见），但贴图是
            //    **每个 Geometry 自己的 StateSet**。若直接在共享 Material 上写 `base_color_image`，
            //    第一个几何的图会「赢」，其余几何全部贴错图 —— 实测表现就是「瓦片中间一段纹理
            //    是别人的」。⇒ 每个 Geometry 用**独立 Material 副本**（复制颜色/因子字段，
            //    贴图各自设置）。
            if (shared_material != nullptr)
            {
                material = Material::create();
                material->base_color_factor = shared_material->base_color_factor;
                material->emissive_factor = shared_material->emissive_factor;
                material->double_sided = shared_material->double_sided;
                material->unlit = shared_material->unlit;
                material->alpha_mode = shared_material->alpha_mode;
                material->alpha_cutoff = shared_material->alpha_cutoff;
                material->sampler = shared_material->sampler;
            }
            else
            {
                material = Material::create();
            }
            // 倾斜摄影：① 单面薄壳 ⇒ 双面渲染；② **几何没有法线**（顶点只读 Vec3Array，无 NormalArray）、
            // 贴图已烘焙航拍光照 ⇒ 必须 unlit。否则 PBR 光照按缺失/退化法线计算，把建筑墙面和背向面
            // 算成纯黑（地面朝上正常、墙面黑 —— 正是截图里"黑三角"的来源）。
            material->double_sided = true;
            material->unlit = true;

            // 诊断开关：ASG_OSGB_NO_TEXTURE=1 ⇒ 不贴图（纯色），区分"几何/索引问题"与"贴图采样问题"。
            static const bool no_texture = std::getenv("ASG_OSGB_NO_TEXTURE") != nullptr;
            if (!no_texture)
            {
                const int texture_index = (stateset < stateset_texture_.size()) ? stateset_texture_[stateset] : -1;
                ref_ptr<Object> texture_ref =
                    (texture_index >= 0 && static_cast<std::size_t>(texture_index) < texture_image_.size())
                        ? texture_image_[texture_index]
                        : nullptr;
                if (texture_ref != nullptr)
                {
                    if (auto* image = texture_ref->cast<Image>(); image != nullptr)
                    {
                        if (material->base_color_image == nullptr)
                        {
                            material->base_color_image = image;
                        }
                    }
                }
            }
            geometry->material = material;


        }
    }

    ref_ptr<Node> root() const { return root_; }

private:
    void grow(int index)
    {
        if (static_cast<int>(built_.size()) <= index) built_.resize(index + 1);
        if (static_cast<int>(lod_ranges_.size()) <= index) lod_ranges_.resize(index + 1);
        if (static_cast<int>(paged_filenames_.size()) <= index) paged_filenames_.resize(index + 1);
        if (static_cast<int>(lod_child_count_.size()) <= index) lod_child_count_.resize(index + 1);
        // LOD 包围体暂存（radius 默认 -1 = 无效，对齐 `dsphere::valid()`）。
        if (static_cast<int>(lod_bound_center_.size()) <= index) lod_bound_center_.resize(index + 1);
        if (static_cast<int>(lod_bound_radius_.size()) <= index) lod_bound_radius_.resize(index + 1, -1.0);
        // 贴图链路（asg 无 Texture2D/StateSet 类 ⇒ 用 IR index 做中间映射）。
        if (static_cast<int>(texture_image_.size()) <= index) texture_image_.resize(index + 1);
        if (static_cast<int>(stateset_material_.size()) <= index) stateset_material_.resize(index + 1);
        if (static_cast<int>(stateset_texture_.size()) <= index) stateset_texture_.resize(index + 1, -1);
        if (static_cast<int>(geometry_stateset_.size()) <= index) geometry_stateset_.resize(index + 1, -1);
    }

    // OBJECT 引用 → IR 对象索引（-1 = 无效）。用于无 asg 对应类的中间对象（StateSet/Texture2D）。
    int resolve_index(const osgVerse::IRArg& arg) const
    {
        if (arg.kind != osgVerse::IRArg::OBJECT)
        {
            return -1;
        }
        return ir_.resolve(arg.objType, arg.objId);
    }

    ref_ptr<Object> resolve_ref(const osgVerse::IRArg& arg) const
    {
        if (arg.kind != osgVerse::IRArg::OBJECT)
        {
            return {};
        }
        const int target = ir_.resolve(arg.objType, arg.objId);
        if (target < 0 || target >= static_cast<int>(built_.size()))
        {
            return {};
        }
        return built_[target];
    }

    ref_ptr<Object> create_object(const osgVerse::IRObject& obj)
    {
        // 数组对象（数据在 vectorData；常规读器产的对象 payload==NONE，只能靠 className 识别，
        // 排除 DrawArrays —— 那是图元不是数组）。
        if (obj.payload == osgVerse::IRObject::ARRAY
            || (obj.className.find("Array") != std::string::npos && obj.className.find("Draw") == std::string::npos))
        {
            return build_array(obj);
        }
        // 图元对象（DrawElements* / DrawArrays*）
        if (obj.payload == osgVerse::IRObject::PRIMITIVE || obj.className.find("DrawElements") != std::string::npos
            || obj.className.find("DrawArrays") != std::string::npos)
        {
            return build_indices(obj);
        }
        // 图片：内嵌编码文件（INLINE_FILE，OSGB 倾斜摄影惯用）或外部文件 → asg Image。
        if (obj.payload == osgVerse::IRObject::IMAGE || obj.className == "osg::Image")
        {
            return build_image(obj);
        }

        if (obj.className == "osg::Group" || obj.className == "osg::Geode")
        {
            return Group::create();
        }
        if (obj.className == "osg::MatrixTransform")
        {
            return MatrixTransform::create();
        }
        if (obj.className == "osg::Geometry")
        {
            return Geometry::create();
        }
        if (obj.className == "osg::LOD")
        {
            return LOD::create();
        }
        if (obj.className == "osg::PagedLOD")
        {
            return PagedLOD::create();
        }
        if (obj.className == "osg::Material")
        {
            return Material::create();
        }
        // 其它**节点类**（osg::Switch / PositionAttitudeTransform / AutoTransform / Billboard /
        // Sequence / ProxyNode / Camera ...）兜底成空 Group —— **保住它们的 children**：
        // 否则 `addChild` 拿到 target == nullptr 会把整棵子树静默丢掉（官方 vsg 适配器同款做法）。
        // 非节点对象（StateSet / Texture / Shader / Program / Uniform）仍返回 nullptr，各有专门处理。
        const bool probably_node = obj.className.find("osg::") == 0
                                   && obj.className.find("StateSet") == std::string::npos
                                   && obj.className.find("Texture") == std::string::npos
                                   && obj.className.find("Shader") == std::string::npos
                                   && obj.className.find("Program") == std::string::npos
                                   && obj.className.find("Uniform") == std::string::npos;
        if (probably_node)
        {
            warn("[osgb] 未映射的节点类 '{}' → 兜底为空 Group（保住子树）", obj.className);
            return Group::create();
        }
        return nullptr; // 其余（StateSet/Texture/Shader 等）首期忽略
    }

    // 顶点/颜色/UV 数组：数据在 vectorData（flatten double）+ vectorComponents（分量数）。
    ref_ptr<Object> build_array(const osgVerse::IRObject& obj) const
    {
        const int comps = obj.vectorComponents;
        const auto& data = obj.vectorData;
        if (data.empty() || comps <= 0)
        {
            return nullptr;
        }

        if (comps == 3)
        {
            auto arr = Vec3Array::create(data.size() / 3u);
            for (std::size_t i = 0; i < data.size() / 3u; ++i)
            {
                // OSGB/OSG 是 Z-up，asg 是 Y-up ⇒ 绕 X 轴 -90°：(x, y, z) → (x, z, -y)。
                // 顶点与法线同用此变换（法线是纯旋转，3 分量数组都走这里）。
                const float x = static_cast<float>(data[i * 3]);
                const float y = static_cast<float>(data[i * 3 + 1]);
                const float z = static_cast<float>(data[i * 3 + 2]);
                arr->set(i, vec3(x, z, -y));
            }
            return arr;
        }
        if (comps == 2)
        {
            auto arr = Vec2Array::create(data.size() / 2u);
            for (std::size_t i = 0; i < data.size() / 2u; ++i)
            {
                const float u = static_cast<float>(data[i * 2]);
                const float v = static_cast<float>(data[i * 2 + 1]);
                // OSG 的 UV 原点在左下角，glTF/asg 在左上角 ⇒ V 翻转。
                arr->set(i, vec2(u, 1.0f - v));
            }
            return arr;
        }
        if (comps == 4)
        {
            auto arr = Vec4Array::create(data.size() / 4u);
            for (std::size_t i = 0; i < data.size() / 4u; ++i)
            {
                arr->set(i, vec4(static_cast<float>(data[i * 4]), static_cast<float>(data[i * 4 + 1]),
                                 static_cast<float>(data[i * 4 + 2]), static_cast<float>(data[i * 4 + 3])));
            }
            return arr;
        }
        // 单分量：索引（UInt）或标量（Float）
        if (obj.className.find("UInt") != std::string::npos || obj.className.find("Index") != std::string::npos)
        {
            auto arr = UIntArray::create(data.size());
            for (std::size_t i = 0; i < data.size(); ++i)
            {
                arr->set(i, static_cast<std::uint32_t>(data[i]));
            }
            return arr;
        }
        auto arr = FloatArray::create(data.size());
        for (std::size_t i = 0; i < data.size(); ++i)
        {
            arr->set(i, static_cast<float>(data[i]));
        }
        return arr;
    }

    // 图元索引：DrawElements 的索引（primIndices 或 vectorData）；DrawArrays 无索引 ⇒ nullptr。
    ref_ptr<Object> build_indices(const osgVerse::IRObject& obj) const
    {
        std::vector<std::uint32_t> src;
        if (!obj.primIndices.empty())
        {
            src.assign(obj.primIndices.begin(), obj.primIndices.end());
        }
        else
        {
            src.reserve(obj.vectorData.size());
            for (const double value : obj.vectorData)
            {
                src.push_back(static_cast<std::uint32_t>(value));
            }
        }
        if (src.empty())
        {
            return nullptr;
        }

        // 按图元模式展开成「三角列表」（对齐官方 vsg/opengl 适配器的 expand()）。
        // ⚠️ OSGB 的 DrawElements 也允许 TRIANGLE_STRIP/FAN/QUADS；asg 的 Geometry 只有
        //    「三角列表」一种拓扑，不展开就会把 strip/fan 的索引按每 3 个一组连，
        //    产生大片「折叠/穿插」的错误三角形（贴图表现为纹理撕裂）。
        std::vector<std::uint32_t> out;
        expand_primitive(obj.primMode, src, out);
        if (out.empty())
        {
            return nullptr;
        }

        auto arr = UIntArray::create(out.size());
        for (std::size_t i = 0; i < out.size(); ++i)
        {
            arr->set(i, out[i]);
        }
        return arr;
    }

    // 把一段索引按 GL 图元模式展开成三角/线列表（值对齐 GL：4=TRIANGLES 5=STRIP 6=FAN 7=QUADS…）。
    static void expand_primitive(int mode, const std::vector<std::uint32_t>& src, std::vector<std::uint32_t>& out)
    {
        auto triangle = [&out](std::uint32_t a, std::uint32_t b, std::uint32_t c, bool swap) {
            out.push_back(a);
            out.push_back(swap ? c : b);
            out.push_back(swap ? b : c);
        };

        switch (mode)
        {
        case 0x0005: // GL_TRIANGLE_STRIP
            for (std::size_t i = 2; i < src.size(); ++i)
            {
                triangle(src[i - 2], src[i - 1], src[i], (i & 1u) != 0u);
            }
            break;
        case 0x0006: // GL_TRIANGLE_FAN
        case 0x0009: // GL_POLYGON
            for (std::size_t i = 2; i < src.size(); ++i)
            {
                triangle(src[0], src[i - 1], src[i], false);
            }
            break;
        case 0x0007: // GL_QUADS
            for (std::size_t i = 0; i + 4 <= src.size(); i += 4)
            {
                triangle(src[i], src[i + 1], src[i + 2], false);
                triangle(src[i], src[i + 2], src[i + 3], false);
            }
            break;
        case 0x0008: // GL_QUAD_STRIP
            for (std::size_t i = 0; i + 4 <= src.size(); i += 2)
            {
                triangle(src[i], src[i + 1], src[i + 2], false);
                triangle(src[i + 1], src[i + 3], src[i + 2], false);
            }
            break;
        case 0x0002: // GL_LINE_LOOP
            for (std::size_t i = 0; i < src.size(); ++i)
            {
                out.push_back(src[i]);
                out.push_back(src[(i + 1) % src.size()]);
            }
            break;
        case 0x0003: // GL_LINE_STRIP
            for (std::size_t i = 0; i + 1 < src.size(); ++i)
            {
                out.push_back(src[i]);
                out.push_back(src[i + 1]);
            }
            break;
        default: // GL_TRIANGLES（4）/ GL_POINTS / GL_LINES：本身就是列表
            out.insert(out.end(), src.begin(), src.end());
            break;
        }
    }

    // 图片：OSGB 倾斜摄影的贴图几乎都是 INLINE_FILE（pixelData 里是内嵌 JPEG），
    // fileName 只是导出工具的原始路径（早已失效）⇒ 有 pixelData 就内存解码，否则退回文件读。
    ref_ptr<Object> build_image(const osgVerse::IRObject& obj) const
    {
        ref_ptr<Image> image;
        if (!obj.pixelData.empty())
        {
            image = decode_image(obj.pixelData.data(), obj.pixelData.size(), "osgb image");
        }
        else if (!obj.fileName.empty())
        {
            image = read_image_file(Path(obj.fileName));
        }
        if (image != nullptr)
        {
            // 图集 padding（纯黑）⇒ mip 链/纹理过滤会把黑混进有效纹素，这里做 edge-extend。
            extend_image_padding(*image);
        }
        return image;
    }

    void apply_command(int index, const osgVerse::IRCommand& cmd, ref_ptr<Object> target)
    {
        // LOD 的 RangeMode：0 = DISTANCE_FROM_EYE_POINT，1 = PIXEL_SIZE_ON_SCREEN。
        // ⚠️ 实测 .osgt（OSG 3.6.5 官方 osgconv 写出）里是 **PIXEL_SIZE_ON_SCREEN**，
        //    而之前这里只 warn、不落到节点上，导致整条链路按「距离」解释 range ⇒ 与 osgviewer 行为不一致。
        if (cmd.name == "RangeMode" && !cmd.args.empty())
        {
            const auto& a = cmd.args[0];
            const long long mode = static_cast<long long>(a.kind == osgVerse::IRArg::INT ? a.i : (long long)a.u);
            if (auto* lod = target->cast<LOD>(); lod != nullptr)
            {
                lod->range_mode = (mode == 1) ? RangeMode::PixelSizeOnScreen : RangeMode::DistanceFromEyePoint;
            }
            return;
        }

        // 树：addChild / addDrawable（Geode 的 drawable 列表）
        if (cmd.name == "addChild" || cmd.name == "addDrawable")
        {
            if (cmd.args.empty())
            {
                return;
            }
            const auto child = resolve_ref(cmd.args[0]).cast<Node>();
            if (child != nullptr)
            {
                add_child_to(index, target, child);
            }
            return;
        }

        // 变换
        if (cmd.name == "Matrix")
        {
            if (auto* mt = target->cast<MatrixTransform>(); mt != nullptr && !cmd.args.empty())
            {
                mt->matrix = to_mat4(cmd.args[0]);
            }
            return;
        }

        // 几何数组 / 图元（兼容旧版 `set*` 命令名：<112 用 ADD_ARRAYDATA_FUNCTIONS 产 `setVertexArray` 等）
        if (auto* geom = target->cast<Geometry>(); geom != nullptr)
        {
            const auto first_arg = cmd.args.empty() ? osgVerse::IRArg{} : cmd.args[0];
            if (cmd.name == "VertexArray" || cmd.name == "setVertexArray")
            {
                geom->vertex_array = resolve_ref(first_arg).cast<Data>();
            }
            else if (cmd.name == "NormalArray" || cmd.name == "setNormalArray")
            {
                geom->normal_array = resolve_ref(first_arg).cast<Data>();
            }
            else if (cmd.name == "ColorArray" || cmd.name == "setColorArray")
            {
                geom->color_array = resolve_ref(first_arg).cast<Data>();
            }
            else if (cmd.name == "setTexCoordArray")
            {
                // ⚠️ 旧版 `setTexCoordArray` 是**数组列表**：参数 = (单元索引 i, Array 引用)
                // ⇒ 取 args[1]（不是 args[0]，那是索引）。
                const auto& arg = cmd.args.size() >= 2 ? cmd.args[1] : first_arg;
                geom->tex_coord_array = resolve_ref(arg).cast<Data>();
            }
            else if (cmd.name == "TexCoordArrayList" || cmd.name == "TexCoordArray")
            {
                // 新版：OBJECT 列表（args 全是 Array 引用）⇒ 取第一个 = UV0。
                geom->tex_coord_array = resolve_ref(first_arg).cast<Data>();
            }
            else if (cmd.name == "PrimitiveSetList")
            {
                // 多个 PrimitiveSet（按图集块分块的文件常见）⇒ 按顺序拼接，不能只取第一个：
                // 只取 args[0] 会让后续块的三角形整片丢失，或索引连到错误顶点 ⇒ 纹理撕裂。
                std::vector<std::uint32_t> merged;
                for (const auto& argument : cmd.args)
                {
                    const auto piece = resolve_ref(argument).cast<Data>();
                    auto* u = (piece != nullptr) ? dynamic_cast<const UIntArray*>(piece.get()) : nullptr;
                    if (u == nullptr)
                    {
                        continue;
                    }
                    for (std::size_t k = 0; k < u->value_count(); ++k)
                    {
                        merged.push_back((*u)[k]);
                    }
                }
                if (!merged.empty())
                {
                    auto arr = UIntArray::create(merged.size());
                    for (std::size_t k = 0; k < merged.size(); ++k)
                    {
                        arr->set(k, merged[k]);
                    }
                    geom->indices = arr;
                }
            }
            else if (cmd.name == "StateSet" && !cmd.args.empty())
            {
                // 记录 StateSet 的 IR 索引，finish 时统一应用（Material + 贴图）。
                geometry_stateset_[index] = resolve_index(cmd.args[0]);
            }
            return;
        }

        // LOD range
        if (cmd.name == "setRange" && cmd.args.size() >= 3)
        {
            lod_ranges_[index].push_back({static_cast<float>(cmd.args[1].d), static_cast<float>(cmd.args[2].d)});
            return;
        }

        // LOD 包围球。`setCenter` / `setRadius` 是**两条独立命令**（顺序不保证），
        // 所以先暂存到 `lod_bound_*`，`finish()` 里统一材料化成 `SphereBound`
        // （`LOD::bound` 现在是 `ref_ptr<Bound>`，不能再直接改字段）。
        if (cmd.name == "setCenter" && !cmd.args.empty())
        {
            if (target->cast<LOD>() != nullptr
                && (cmd.args[0].kind == osgVerse::IRArg::VEC3 || cmd.args[0].kind == osgVerse::IRArg::VEC4))
            {
                // 与顶点同样的 Z-up → Y-up 变换，否则 select_child 的距离算错。
                lod_bound_center_[index] = dvec3(cmd.args[0].v[0], cmd.args[0].v[2], -cmd.args[0].v[1]);
            }
            return;
        }
        if (cmd.name == "setRadius" && !cmd.args.empty())
        {
            if (target->cast<LOD>() != nullptr && cmd.args[0].kind == osgVerse::IRArg::DOUBLE)
            {
                lod_bound_radius_[index] = cmd.args[0].d;
            }
            return;
        }

        // PagedLOD
        if (cmd.name == "setDatabasePath" && !cmd.args.empty())
        {
            if (auto* paged = target->cast<PagedLOD>(); paged != nullptr)
            {
                paged->database_path = cmd.args[0].s;
            }
            return;
        }
        if (cmd.name == "setFileName" && cmd.args.size() >= 2)
        {
            // 级索引是 `unsigned int` ⇒ IRArg::UINT（值在 `.u`）；只判 `.i` 会恒为 0，
            // 导致多级 filename 全挤进槽 0（实测 .osgt 里 `RangeDataList 2 { "" , "L16" }`，
            // 读错后变成 `["L16"]`，`range[0]` 的「无 filename」语义就丢了）。
            const auto& level_arg = cmd.args[0];
            const std::size_t i = static_cast<std::size_t>(level_arg.kind == osgVerse::IRArg::INT
                                                               ? level_arg.i
                                                               : static_cast<long long>(level_arg.u));
            if (paged_filenames_[index].size() <= i)
            {
                paged_filenames_[index].resize(i + 1);
            }
            paged_filenames_[index][i] = cmd.args[1].s;
            return;
        }

        // Material（diffuse→base_color、emission→emissive）
        if (auto* mat = target->cast<Material>(); mat != nullptr)
        {
            if (cmd.name == "setDiffuse" && cmd.args.size() >= 2)
            {
                mat->base_color_factor = to_vec4(cmd.args[1]);
            }
            else if (cmd.name == "setEmission" && cmd.args.size() >= 2)
            {
                mat->emissive_factor = to_vec4(cmd.args[1]);
            }
            return;
        }
    }

    void add_child_to(int index, ref_ptr<Object> target, ref_ptr<Node> child)
    {
        if (auto* group = target->cast<Group>(); group != nullptr)
        {
            // LOD / PagedLOD：add_child 要带 range（+ 分页文件名）
            if (auto* lod = target->cast<LOD>(); lod != nullptr)
            {
                const int c = lod_child_count_[index]++;
                const float min_r = (static_cast<std::size_t>(c) < lod_ranges_[index].size())
                                        ? lod_ranges_[index][c].min_range
                                        : 0.0f;
                const float max_r = (static_cast<std::size_t>(c) < lod_ranges_[index].size())
                                        ? lod_ranges_[index][c].max_range
                                        : 1.0f;
                if (auto* paged = target->cast<PagedLOD>(); paged != nullptr)
                {
                    const std::string fn = (static_cast<std::size_t>(c) < paged_filenames_[index].size())
                                               ? paged_filenames_[index][c]
                                               : std::string{};
                    // 按 `c`（第几个 addChild）填槽。真实数据是**标准两级结构**（实测 osgconv 的 .osgt）：
                    //   range[0] → 本地几何（RangeDataList[0] = ""）
                    //   range[1] → filename（RangeDataList[1] = "L16"），children[1] 待加载
                    // 前面若缺槽（例如 children[0] 是 filename 空槽），用 nullptr 占位保证索引对齐。
                    while (paged->children().size() < static_cast<std::size_t>(c))
                    {
                        paged->add_child(nullptr, 0.0f, 1.0f, {});
                    }
                    if (paged->children().size() == static_cast<std::size_t>(c))
                    {
                        paged->add_child(child, min_r, max_r, fn);
                    }
                    else
                    {
                        paged->set_child(c, child);
                        paged->ranges[c] = LOD::Range{min_r, max_r};
                        paged->filenames[c] = fn;
                    }
                }
                else
                {
                    lod->add_child(child, min_r, max_r);
                }
                return;
            }
            group->add_child(child);
        }
    }

    static vec4 to_vec4(const osgVerse::IRArg& arg)
    {
        if (arg.kind == osgVerse::IRArg::VEC4 || arg.kind == osgVerse::IRArg::VEC3)
        {
            return vec4(static_cast<float>(arg.v[0]), static_cast<float>(arg.v[1]),
                        static_cast<float>(arg.v[2]), static_cast<float>(arg.v[3]));
        }
        return vec4(1.0f, 1.0f, 1.0f, 1.0f);
    }

    // osg::Matrix 是行主序（row-major）、行向量约定；asg mat4 是列主序、列向量 ⇒ 转置。
    static mat4 to_mat4(const osgVerse::IRArg& arg)
    {
        mat4 m{};
        if (arg.kind == osgVerse::IRArg::MATRIX && arg.n >= 16)
        {
            for (int c = 0; c < 4; ++c)
            {
                for (int r = 0; r < 4; ++r)
                {
                    m[c][r] = static_cast<float>(arg.v[r * 4 + c]);
                }
            }
        }
        return m;
    }

    const osgVerse::SceneIR& ir_;
    std::string directory_; // 主瓦片目录（finish 时补进缺省的 PagedLOD::database_path）
    std::vector<ref_ptr<Object>> built_;
    ref_ptr<Node> root_;
    std::vector<std::vector<LOD::Range>> lod_ranges_;

    // 贴图链路中间映射（asg 无 Texture2D/StateSet 类，用 IR index 串联）。
    std::vector<ref_ptr<Object>> texture_image_;      // Texture2D index → Image
    std::vector<ref_ptr<Material>> stateset_material_; // StateSet index → Material
    std::vector<int> stateset_texture_;                // StateSet index → Texture2D IR index
    std::vector<int> geometry_stateset_;               // Geometry index → StateSet IR index
    std::vector<std::vector<std::string>> paged_filenames_;
    std::vector<int> lod_child_count_;
    // LOD 包围体暂存（`setCenter` / `setRadius` 两条独立命令 ⇒ finish 时统一材料化）。
    std::vector<dvec3> lod_bound_center_;
    std::vector<double> lod_bound_radius_;
};

} // namespace

ref_ptr<Node> read_osgb(const Path& filename)
{
    const std::string ansi = path_to_ansi(filename);
    osgVerse::SceneIR ir;
    if (!osgVerse::readSceneIR(ansi, ir))
    {
        warn("read_osgb: 读文件失败 '{}'", filename.string());
        return {};
    }
    if (ir.objects.empty())
    {
        warn("read_osgb: '{}' 无对象", filename.string());
        return {};
    }

    // 主瓦片目录：OSGB 的 PagedLOD 文件名是相对路径（相对主瓦片目录），补进 database_path
    // 才能让 DatabasePager 拼出子瓦片完整路径（`database_path + filename`）。
    const std::string full = filename.string();
    const auto pos = full.find_last_of("/\\");
    const std::string directory = (pos == std::string::npos) ? std::string{} : full.substr(0, pos + 1);

    AsgSceneBuilder builder(ir, directory);
    osgVerse::buildScene(ir, builder);
    return builder.root();
}

} // namespace asg::db
