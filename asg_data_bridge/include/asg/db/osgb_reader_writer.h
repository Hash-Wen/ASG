#pragma once

// ---------------------------------------------------------------------------
// OsgbReaderWriter —— `.osgb/.osgt` 读取插件（对齐 vsgXchange）。
//
// 把 `asg::db::read_osgb` 接进库本体的 `asg::read` / `asg::write` 插件分发
// （`io/reader_writer.h`），使 `DatabasePager` 这类"只认 `asg::read`"的库本体
// 消费方也能加载 OSGB 瓦片——库本体不依赖本桥，由**上层应用**把本插件实例
// 注册进 `IoOptions::reader_writers`（或 `DatabasePager::options()`）。
//
// 契约（与 `GltfReaderWriter` 同款）：
//   - 扩展名不是 `.osgb` / `.osgt` ⇒ `NotSupported`（分发层继续试下一插件）；
//   - 识别格式但解析失败 ⇒ `ParseError`（透传，不回退）。
// 只读不写：OSGB 目前只做"读入 → 场景图"（写侧无需求，write 返回 false）。
// ---------------------------------------------------------------------------

#include <asg/db/export.h>

#include <asg/io/reader_writer.h>

namespace asg::db
{

class ASG_DB_API OsgbReaderWriter : public ReaderWriter
{
public:
    // 工厂：侵入式引用计数的受控构造点。
    static ref_ptr<OsgbReaderWriter> create() { return ref_ptr<OsgbReaderWriter>{new OsgbReaderWriter()}; }

    // 读：`.osgb` / `.osgt` → `read_osgb`。扩展名不符 ⇒ NotSupported；解析失败 ⇒ ParseError。
    Result<ref_ptr<Object>> read(const Path& filename, ref_ptr<const IoOptions> options) const override;

protected:
    ~OsgbReaderWriter() override;
};

} // namespace asg::db
