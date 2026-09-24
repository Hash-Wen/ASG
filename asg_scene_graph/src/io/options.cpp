#include <asg/io/options.h>

#include <asg/io/input.h>
#include <asg/io/output.h>
#include <asg/io/path.h>
#include <asg/io/reader_writer.h>

namespace asg
{

Options::Options()
{
    // ⚠️ D93（2026-09-18）：**不再预建元数据容器** —— `Options` 是 io 运行时配置、
    // **不进 glTF**（`target_format_mapping.md` §16.2），故不在"需要 extras 的资产对象"清单内
    // ⇒ 它没有 `metadata()`/`get_or_create_metadata()`（那套只在 `Asset` 派生类型上）。
    //（M2 期间这里曾 `get_or_create_metadata()`，是本库唯一预建容器的类型 —— 随清单位置化而撤。）

    // 各格式假定的坐标系约定默认表（VSG 原版同款）：
    // glTF / glb / Collada 约定为 Y 轴向上，STL / OBJ 无强约定（模型自带朝向）。
    format_coordinate_conventions[".gltf"] = CoordinateConvention::YUp;
    format_coordinate_conventions[".glb"] = CoordinateConvention::YUp;
    format_coordinate_conventions[".dae"] = CoordinateConvention::YUp;
    format_coordinate_conventions[".stl"] = CoordinateConvention::NoPreference;
    format_coordinate_conventions[".obj"] = CoordinateConvention::NoPreference;
}

Options::Options(const Options& options, const CopyOp& copyop) :
    Inherit(options, copyop),
    check_filename_hint(options.check_filename_hint),
    paths(options.paths),
    find_file_callback(options.find_file_callback),
    file_cache(options.file_cache),
    extension_hint(options.extension_hint),
    map_rgb_to_rgba_hint(options.map_rgb_to_rgba_hint),
    scene_coordinate_convention(options.scene_coordinate_convention),
    format_coordinate_conventions(options.format_coordinate_conventions),
    reader_writers(options.reader_writers)
{
    // reader_writers 浅拷贝：共享插件实例（VSG 同款，插件按全局单例注册）。
    //
    // 元数据：`Options` 不参与（D93 —— 它是 io 运行时配置、不进 glTF，不在"需要 extras
    // 的资产对象"清单内）⇒ 无容器可复制、也无"整表拷贝接口"问题。
}

Options::~Options() = default;

const char* Options::class_name() const noexcept
{
    return "asg::Options";
}

void Options::add(const ref_ptr<ReaderWriter>& reader_writer)
{
    if (reader_writer) reader_writers.emplace_back(reader_writer);
}

void Options::add(ReaderWriter* reader_writer)
{
    if (reader_writer) reader_writers.emplace_back(reader_writer);
}

// 序列化（io 阶段 6 回补）：只序列化 extension_hint（对齐 VSG 只写
// extension_hints 的先例），其余成员为运行时配置不落盘。
void Options::read(Input& input)
{
    Object::read(input);
    input.read_value<Path>("extension_hint", extension_hint);
}

void Options::write(Output& output) const
{
    Object::write(output);
    output.write_value<Path>("extension_hint", extension_hint);
}

int Options::compare(const Object& rhs_object) const
{
    int result = Object::compare(rhs_object);
    if (result != 0)
    {
        return result;
    }

    const auto& rhs = static_cast<const Options&>(rhs_object);

    // reader_writers 逐元素三态比较（对齐 VSG compare_pointer_container 语义：
    // 指针相同视为相等；空指针最小；否则按内容比较）。
    if (reader_writers.size() != rhs.reader_writers.size())
    {
        return reader_writers.size() < rhs.reader_writers.size() ? -1 : 1;
    }
    for (size_t i = 0; i < reader_writers.size(); ++i)
    {
        const auto& lhs_rw = reader_writers[i];
        const auto& rhs_rw = rhs.reader_writers[i];
        if (lhs_rw != rhs_rw)
        {
            if (!lhs_rw) return -1;
            if (!rhs_rw) return 1;
            if (int result = lhs_rw->compare(*rhs_rw)) return result;
        }
    }
    if (check_filename_hint != rhs.check_filename_hint) return check_filename_hint < rhs.check_filename_hint ? -1 : 1;
    if (paths != rhs.paths) return paths < rhs.paths ? -1 : 1;
    if (file_cache != rhs.file_cache) return file_cache < rhs.file_cache ? -1 : 1;
    if (extension_hint != rhs.extension_hint) return extension_hint < rhs.extension_hint ? -1 : 1;
    if (map_rgb_to_rgba_hint != rhs.map_rgb_to_rgba_hint) return map_rgb_to_rgba_hint ? 1 : -1;
    if (scene_coordinate_convention != rhs.scene_coordinate_convention)
    {
        return scene_coordinate_convention < rhs.scene_coordinate_convention ? -1 : 1;
    }
    if (format_coordinate_conventions != rhs.format_coordinate_conventions)
    {
        return format_coordinate_conventions < rhs.format_coordinate_conventions ? -1 : 1;
    }
    return 0;
}

ref_ptr<const Options> prepend_path_to_options_if_required(const Path& filename, ref_ptr<const Options> options)
{
    // 纯文件名（无目录前缀）直接复用原 options，避免无谓拷贝。
    const Path path = file_path(filename);
    if (!path)
    {
        return options;
    }

    // 带目录前缀：复制并把该目录插入 paths 头部，使文件内相对引用按
    // 文件名所在目录解析（如 .obj 内引用的 .mtl 相对 .obj 所在目录）。
    auto duplicate = Options::create(*options);
    duplicate->paths.insert(duplicate->paths.begin(), path);

    return duplicate;
}

} // namespace asg
