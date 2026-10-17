#pragma once

// ---------------------------------------------------------------------------
// ReaderWriter 插件基类，参考 VulkanSceneGraph 的 vsg/io/ReaderWriter.h 迁移
// （原版 MIT License）。
//
// read()/write() 便捷函数（io 阶段 7）按序遍历 IoOptions::reader_writers 分发，
// 首个「支持并成功」的插件负责实际读写。各插件覆写 read/write 虚函数，
// 内部用 compatible_extension() 判断是否支持该扩展名。
//
// read 返回 Result<ref_ptr<Object>>（错误处理值类型体系，见 core/result.h）：
//   - Ok(ref_ptr)          —— 识别格式且解析成功；
//   - Err(NotSupported)    —— 插件不处理该格式（分发层据此继续尝试下一插件）；
//   - Err(其他码 + 消息)   —— 识别格式但解析出错（分发层停止并透传）。
//
// 与 VSG 原版的差异（有意裁剪，详见 08_io_mapping.md「读写分派（阶段 7）」）：
//   - 不继承 Inherit：asg Visitor 的 apply 是虚函数具体重载、无模板兜底，
//     非场景图节点不参与 accept/apply 派发，直接继承 Object（create/析构自备）。
//   - read 返回 Result 而非 ref_ptr + ReadError：错误处理统一到 Status/Result
//     值类型体系（废弃 VSG 的 ReadError 对象错误，见 core/status.h）。
//   - 砍 read(istream)/read(memory)/write(ostream) 重载：asg 无流式消费者，
//     阶段 8 ascii/binary 插件直接 fopen 文件（字节级 I/O 在 file_system）。
//   - 砍 read_cast<T> 便捷模板（无消费者，阶段 9 按需回补）。
//   - 砍 readOptions(IoOptions&, CommandLine&)：asg 无 CommandLine（utils 域）。
//   - 砍 getFeatures/FeatureMask：无消费者，插件自行用 compatible_extension 判定。
// ---------------------------------------------------------------------------

#include <asg/core/object.h>
#include <asg/core/result.h>
#include <asg/io/io_options.h>
#include <asg/io/path.h>

namespace asg
{

// ---------------------------------------------------------------------------
// ReaderWriter —— 读写插件基类
// ---------------------------------------------------------------------------
class ASG_API ReaderWriter : public Object
{
public:
    // 引入 Object::read(Input&)/write(Output&) 序列化重载，避免被下述
    // read/write 重载隐藏（与本类虚函数同名不同参）。
    using Object::read;
    using Object::write;

    // 读取文件：Ok(对象) 表示成功；Err(NotSupported) 表示不支持该格式；
    // Err(其他码) 表示识别格式但解析出错。默认实现返回 NotSupported。
    virtual Result<ref_ptr<Object>> read(const Path& filename, ref_ptr<const IoOptions> options) const
    {
        (void)filename;
        (void)options;
        return StatusCode::NotSupported;
    }
    // 写入文件：成功 → true；不支持或失败 → false。
    virtual bool write(const Object* object, const Path& filename, ref_ptr<const IoOptions> options) const
    {
        (void)object;
        (void)filename;
        (void)options;
        return false;
    }

protected:
    ~ReaderWriter() override;
};

} // namespace asg
