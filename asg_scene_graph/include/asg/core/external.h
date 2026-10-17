#pragma once

// ---------------------------------------------------------------------------
// External：外部文件对象加载容器（对齐 VSG vsg/core/External.h，完整迁移）。
//
// 用途：场景图序列化时把大体积/可复用的对象（纹理、模型、shader 等）拆到
// 独立外部文件，主场景流只写「object_id 区间 + filename」元数据表，对象本体
// 经 ReaderWriter 插件外链写盘（write）或在读回时从外部文件加载（read）。
// 典型用法（VSG 原文注释）：
//     auto external = External::create("mytexture.png", texture);
//     scene->set_object("external", external); // 场景内某处引用了 texture
// 此后写场景时 texture 不内嵌进序列化流，读场景时经外部文件恢复，且引用该
// 对象的其它位置（写为同一 object_id）能重新解析到同一内存对象。
//
// ⚠️ **上述用法自 D93（2026-09-18）起已不可编译**（2026-09-22 核对）：
//   `Object::set_object` 已**整体撤出**（元数据操作改为显式经 `Metadata`），且值域
//   只收 `Value` 家族（`External` 是 `Object`）⇒ 本类**当前没有任何挂载点**。
//   叠加"**零消费者**"（`git grep` 只命中自身 + 前向声明 + `apply(const External&)` 注册）
//   ⇒ 处境见 `audit/core/core_different.md` 族 7 与 `planning/gltf_export_modes.md` §7 #2
//   （**TF13**：是否改用 glTF 2.1 的 External Assets —— 那边形态是
//   顶层 `files` + `externalAssets` + node.`externalAsset` 索引，与本类的"ID 区间表 +
//   双文件往返"**不同构**，仓内已判"很可能重写"）。
//
// 与 VSG 原版的差异（记录于 08_io_mapping.md「Data 体系」段扩展条目）：
//   - 不提供 traverse(RecordTraversal&)：asg backend 域自研 RecordTraversal
//     非 Visitor 体系，External 是序列化期元数据，无渲染遍历需求。
//   - class_name() 返回完整名 "asg::External"（同 Group/IoOptions）；写盘名与
//     ObjectFactory 注册 key（type_name 去前缀 "External"）的桥接靠 create
//     的剥前缀兼容查找（object_factory.cpp）。
//   - read 端不迁移 VSG 的 vsg::read(Paths) 多文件并行加载（asg 无此重载），
//     循环调用单文件 asg::read（Result 语义，失败条目置空对象）。
//   - options 成员仅前向声明 ref_ptr<IoOptions>：本头不 include io/io_options.h
//     （构造/析构在 external.cpp 引入完整类型）。
//   - 头文件引入 io/path.h（PathObjects 公共成员需要完整 Path/PathObjects；
//     core→io 域内引用先例同 array.h 含 io/input.h、io/output.h）。
// ---------------------------------------------------------------------------

#include <asg/core/inherit.h>
#include <asg/io/path.h>

namespace asg
{

// io 域前向声明：options 公共成员仅需声明（ref_ptr 在外部.cpp 析构时完整化）。
class IoOptions;

// 外部文件对象加载容器（见文件头注释）：entries 为「文件路径 ↔ 外链对象」
// 映射，序列化时按 entries 把对象拆出/读入，并在 input/output 的 object_id
// 引用表上登记外链对象的 ID 区间，保持主流引用可解析。
class ASG_API External : public Inherit<Object, External>
{
public:
    External();
    explicit External(const PathObjects& entries);
    External(const Path& filename, ref_ptr<Object> object);

    // 遍历 entries 中的外链对象（Object::traverse 为空，External 覆写使其可被
    // 通用遍历访问；对象自身的子树遍历由各自 accept/traverse 递归完成）。
    void traverse(Visitor& visitor) override;
    void traverse(ConstVisitor& visitor) const override;

    // 序列化（完整迁移 VSG External.cpp 的 ID 区间机制，见 external.cpp）：
    // write 时给每个外链对象子树分配 object_id 区间并登记到 output，主流只写
    // 「{起始ID, 结束ID, filename}」表 + 经 asg::write 外链写盘对象本体；
    // read 时按表经 asg::read 读回对象、重建区间并回填 input.object_id_map，
    // 使主流按 ID 的引用重新解析到同一实例。
    void read(Input& input) override;
    void write(Output& output) const override;

    // 类名（对齐 Group/IoOptions 完整名）。
    const char* class_name() const noexcept override;

    // 读取外部文件用的自定义选项（注册 ReaderWriter 插件等）；为空时读回
    // 路径使用 Input::options（与 VSG 语义一致）。公共数据成员，直接读写。
    ref_ptr<IoOptions> options;

    // 文件路径 ↔ 外链对象 映射（有序，序列化时按序遍历）。
    PathObjects entries;

    // 追加/替换一个外链条目（object 缺省为空，仅占位不写文件）。
    void add(const Path& filename, ref_ptr<Object> object = {}) { entries[filename] = object; }

protected:
    ~External() override;
};

} // namespace asg
