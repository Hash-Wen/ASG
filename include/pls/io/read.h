#pragma once

// ---------------------------------------------------------------------------
// read 便捷函数（参考 vsg/io/read.h 迁移，原版 MIT License）。
//
// read(filename, options) 按序遍历 options->reader_writers，把文件名交给
// 第一个「支持并成功」的插件；全部不支持返回空 ref_ptr；解析出错返回
// ReadError 对象（见 reader_writer.h）。options 为空时无插件可分派，直接返回空。
//
// 与 VSG 原版的差异（有意裁剪，详见 08_io_mapping.md「读写分派（阶段 7）」）：
//   - 砍多文件 read(Paths) 并行加载（无消费者）。
//   - 砍 read(istream)/read(memory) 重载（无消费者）。
//   - 砍 read_cast<T> 便捷模板（无消费者）。
// ---------------------------------------------------------------------------

#include <pls/core/object.h>
#include <pls/io/options.h>
#include <pls/io/path.h>

namespace pls
{

// 按扩展名遍历已注册 ReaderWriter 插件读取文件（见文件头注释）。
[[nodiscard]] extern PLS_API ref_ptr<Object> read(const Path& filename, ref_ptr<const Options> options = {});

} // namespace pls
