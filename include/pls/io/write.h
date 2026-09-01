#pragma once

// ---------------------------------------------------------------------------
// write 便捷函数（参考 vsg/io/write.h 迁移，原版 MIT License）。
//
// write(object, filename, options) 按序遍历 options->reader_writers，把对象
// 交给第一个「支持并成功写出」的插件；全部不支持/失败返回 false。
// options 为空时无插件可分派，直接失败。
//
// 与 VSG 原版的差异（有意裁剪，详见 08_io_mapping.md「读写分派（阶段 7）」）：
//   - 砍 write(const Object*, ostream, options) 流式重载（无消费者）。
// ---------------------------------------------------------------------------

#include <pls/core/object.h>
#include <pls/io/options.h>
#include <pls/io/path.h>

namespace pls
{

// 按扩展名遍历已注册 ReaderWriter 插件写出对象（见文件头注释）。
extern PLS_API bool write(ref_ptr<Object> object, const Path& filename, ref_ptr<const Options> options = {});

} // namespace pls
