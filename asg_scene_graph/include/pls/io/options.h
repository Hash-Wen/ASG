#pragma once

// ---------------------------------------------------------------------------
// 输入输出选项，参考 VulkanSceneGraph 的 vsg/io/Options.h 迁移（原版 MIT License）。
//
// Options 是 read/write 系列函数的统一参数：集中承载「去哪里找文件、按什么
// 扩展名判定、坐标系约定、缓存位置」等 IO 选项，避免每个读写函数都拉一串参数。
// 挂载 ReaderWriter 插件后（io 阶段 7），read/write 会按扩展名遍历插件分发。
//
// 与 VSG 原版的差异（有意裁剪，详见 08_io_mapping.md「Options（阶段 5）」）：
//   - 砍 sharedObjects/operationThreads/shaderSets/inheritedState/instrumentation/
//     findDynamicObjects/propagateDynamicObjects/instanceNodeHint：依赖 utils /
//     state / threading 域，PLS 无这些域（bridge 用 assimp，无 shaderSet、动态
//     对象体系需求）。
//   - 砍 readOptions(CommandLine&)：CommandLine 是 utils 域，PLS 无命令行解析。
//   - read()/write()（Input/Output 序列化）推迟到 io 阶段 6：PLS Object 届时
//     才增加 read/write 虚函数，Options 一并回补。
//   - reader_writers 容器 + add() + 变参构造整体推迟到 io 阶段 7（ReaderWriter
//     落地）：ref_ptr<ReaderWriter> 作成员需完整类型才能编译（析构调用
//     unref()），阶段 5 无 ReaderWriter.h 故不保留；阶段 7 局部补回（成员 +
//     两个 add + 变参构造 + 拷贝/compare 各一行），接口形态不变。
//   - 元数据（D93，2026-09-18）：**`Options` 不携带元数据** —— 元数据只挂在
//     `Asset` 派生类型（会被写出到 glTF 的资产对象）上，而 `Options` 是 io 运行时
//     配置、明文"不进 glTF"（`target_format_mapping.md` §16.2）。故它没有
//     `metadata()` / `get_or_create_metadata()`，也不预建任何容器。
//     （与 VSG 的差异：VSG 的 `Options` 构造即 `getOrCreateAuxiliary()`；PLS 不跟。）
// ---------------------------------------------------------------------------

#include <pls/core/contains.h>
#include <pls/core/copy_op.h>
#include <pls/core/inherit.h>
#include <pls/io/file_system.h>
#include <pls/maths/transform.h>

#include <functional>
#include <map>
#include <type_traits>
#include <vector>

namespace pls
{

class ReaderWriter;  // io 域前向声明：reader_writers 成员仅需声明，析构/拷贝在 options.cpp

// ---------------------------------------------------------------------------
// Options —— read/write 系列函数的统一选项
//
// 公共数据成员风格与 VSG 生态一致（直接读写），无 getter/setter。各成员含义：
//   - paths：文件搜索路径列表，find_file 按序拼接 filename 查找；
//   - find_file_callback：自定义查找回调，非空时 find_file 直接分派；
//   - check_filename_hint：find_file 对「原文件名直查」的位置控制；
//   - extension_hint / format_coordinate_conventions：扩展名判定与坐标系约定；
//   - file_cache / map_rgb_to_rgba_hint：缓存与纹理通道提示（bridge 消费）。
// ---------------------------------------------------------------------------
class PLS_API Options : public Inherit<Object, Options>
{
public:
    // find_file 的搜索顺序提示（见 pls::find_file(filename, options)）。
    enum class FindFileHint
    {
        CheckOriginalFilenameExistsFirst, // 先直查原文件名，未命中再搜 paths
        CheckOriginalFilenameExistsLast,  // 先搜 paths，未命中再直查原文件名
        OnlyCheckPaths,                   // 仅搜 paths，不直查原文件名
    };

    // 自定义文件查找回调：非空时 find_file 优先分派给它（插件可接管搜索策略，
    // 如从打包资源中取文件）。
    using FindFileCallback = std::function<Path(const Path& filename, const Options* options)>;

    Options();
    Options(const Options& rhs, const CopyOp& copyop = {});

    // 变参便捷构造（对齐 VSG Options(Args&&...)）：注册一个或多个读写插件，
    // 如 Options::create(ascii_reader_writer, binary_reader_writer)。
    // SFINAE 约束：参数须可转 ReaderWriter*（裸指针）或 ref_ptr<ReaderWriter>
    // （插件 ref_ptr，PLS ref_ptr 无 operator T*）。排除 Options 自身（含
    // const/引用），否则模板会以完美匹配抢走拷贝构造/默认构造的调用。
    template<typename... Args,
             typename = std::enable_if_t<(... &&
                                          (std::is_convertible_v<Args, ReaderWriter*> ||
                                           std::is_convertible_v<Args, ref_ptr<ReaderWriter>>))>>
    Options(Args&&... args) : Options() { (add(args), ...); }

    // 注册读写插件（空指针忽略）。read/write 按注册顺序遍历分派。
    void add(const ref_ptr<ReaderWriter>& reader_writer);
    void add(ReaderWriter* reader_writer);

    Options& operator=(const Options& rhs) = delete;

    // --- 公共数据成员（与 VSG 生态一致，直接读写） ---------------------------------

    // find_file 搜索顺序提示。
    FindFileHint check_filename_hint = FindFileHint::CheckOriginalFilenameExistsFirst;
    // 搜索路径列表：find_file 按此顺序拼接 filename 查找。
    Paths paths;
    // 自定义查找回调：非空时 find_file 直接分派，绕过 paths 搜索。
    FindFileCallback find_file_callback;
    // 文件缓存目录（read 系列的可选落盘位置，当前仅承载配置，由调用方消费）。
    Path file_cache;
    // 扩展名提示：compatible_extension 优先按它判定，而不是文件名扩展名。
    Path extension_hint;
    // RGB 贴图是否提升为 RGBA（纹理加载提示，bridge 图片解析消费）。
    bool map_rgb_to_rgba_hint = true;
    // 场景坐标系约定，默认 Z 轴向上（与 maths/transform.h 的 CoordinateConvention 一致）。
    CoordinateConvention scene_coordinate_convention = CoordinateConvention::ZUp;
    // 各格式（小写扩展名，含点）假定的坐标系约定，默认表见构造函数。
    std::map<Path, CoordinateConvention> format_coordinate_conventions;
    // 已注册的读写插件列表：read/write 按序遍历分派（单线程，无互斥锁）。
    std::vector<ref_ptr<ReaderWriter>> reader_writers;

    // 无默认参数：与项目其他 override（node/group/geometry 等）保持一致，
    // 避免 clang-tidy virtual-default-arguments；无参克隆走 Object::clone() 便捷重载。
    ref_ptr<Object> clone(const CopyOp& copyop) const override { return Options::create(*this, copyop); }
    int compare(const Object& rhs) const override;

    // 序列化（io 阶段 6 回补）：读写 extension_hint（VSG 只序列化
    // extension_hints 的先例，其余成员为运行时配置不落盘）。
    void read(Input& input) override;
    void write(Output& output) const override;

    // 类名（对齐 Group 等：完整名 "pls::Options"，与 ObjectFactory 注册 key
    // type_name 去前缀名桥接靠 create 的剥前缀兜底）。Inherit 不提供
    // class_name，派生类型必须自备（inherit.h 约定）。
    const char* class_name() const noexcept override;

protected:
    ~Options() override;
};

// 若 filename 含目录前缀，复制 options 并把该目录插入 paths 头部（使文件内
// 相对引用能按文件名所在目录解析）；否则返回原 options。
PLS_API ref_ptr<const Options> prepend_path_to_options_if_required(const Path& filename, ref_ptr<const Options> options);

// 判断 filename 与给定扩展名列表是否兼容（VSG 原版语义）：
//   - extension_hint 命中列表中任一项 → true（hint 是备用扩展名：文件名无扩展名
//     或调用方显式声明时以 hint 判定）；
//   - 否则回退按 filename 的小写扩展名判断，命中任一项即 true。
template<typename... Args>
bool compatible_extension(const Path& filename, const Options* options, const Args&... args)
{
    if (options && options->extension_hint && contains(options->extension_hint, args...)) return true;
    return contains(lower_case_file_extension(filename), args...);
}

// 判断 options->extension_hint 是否命中给定扩展名列表（无 filename 参与）。
template<typename... Args>
bool compatible_extension(const Options* options, const Args&... args)
{
    return options && options->extension_hint && contains(options->extension_hint, args...);
}

} // namespace pls
