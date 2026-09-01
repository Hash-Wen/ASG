#pragma once

// ---------------------------------------------------------------------------
// ReaderWriter 插件基类与 ReadError 错误对象，参考 VulkanSceneGraph 的
// vsg/io/ReaderWriter.h 迁移（原版 MIT License）。
//
// read()/write() 便捷函数（io 阶段 7）按序遍历 Options::reader_writers 分发，
// 首个「支持并成功」的插件负责实际读写。各插件覆写 read/write 虚函数，
// 内部用 compatible_extension() 判断是否支持该扩展名。
//
// 与 VSG 原版的差异（有意裁剪，详见 08_io_mapping.md「读写分派（阶段 7）」）：
//   - 不继承 Inherit：PLS Visitor 的 apply 是虚函数具体重载、无模板兜底，
//     非场景图节点不参与 accept/apply 派发，直接继承 Object（create/析构自备）。
//   - 砍 read(istream)/read(memory)/write(ostream) 重载：PLS 无流式消费者，
//     阶段 8 ascii/binary 插件直接 fopen 文件（字节级 I/O 在 file_system）。
//   - 砍 read_cast<T> 便捷模板（无消费者，阶段 9 按需回补）。
//   - 砍 readOptions(Options&, CommandLine&)：PLS 无 CommandLine（utils 域）。
//   - 砍 getFeatures/FeatureMask：无消费者，插件自行用 compatible_extension 判定。
// ---------------------------------------------------------------------------

#include <pls/core/object.h>
#include <pls/io/options.h>
#include <pls/io/path.h>

#include <string>
#include <utility>

namespace pls
{

// ---------------------------------------------------------------------------
// ReadError —— 读失败错误包装
//
// VSG 语义：某插件「识别该格式但解析出错」时返回 ReadError 对象（read 返回
// 类型是 ref_ptr<Object>，错误不能抛异常，故用对象携带错误信息）。
// 与「返回空 ref_ptr」（全体插件都不支持）区分：后者表示不支持该格式。
// ---------------------------------------------------------------------------
class PLS_API ReadError : public Object
{
public:
    explicit ReadError(std::string msg) : message(std::move(msg)) {}

    // 工厂：侵入式引用计数的受控构造点。
    static ref_ptr<ReadError> create(std::string message) { return ref_ptr<ReadError>{new ReadError(std::move(message))}; }

    // 错误描述（格式与原因由产生错误的插件填充）。
    std::string message;

protected:
    ~ReadError() override;
};

// ---------------------------------------------------------------------------
// ReaderWriter —— 读写插件基类
// ---------------------------------------------------------------------------
class PLS_API ReaderWriter : public Object
{
public:
    // 引入 Object::read(Input&)/write(Output&) 序列化重载，避免被下述
    // read/write 重载隐藏（与本类虚函数同名不同参）。
    using Object::read;
    using Object::write;

    // 读取文件：支持该扩展名且成功 → 返回对象；不支持 → 空；解析出错 → ReadError。
    virtual ref_ptr<Object> read(const Path& filename, ref_ptr<const Options> options) const
    {
        (void)filename;
        (void)options;
        return {};
    }
    // 写入文件：成功 → true；不支持或失败 → false。
    virtual bool write(const Object* object, const Path& filename, ref_ptr<const Options> options) const
    {
        (void)object;
        (void)filename;
        (void)options;
        return false;
    }

protected:
    ~ReaderWriter() override;
};

} // namespace pls
