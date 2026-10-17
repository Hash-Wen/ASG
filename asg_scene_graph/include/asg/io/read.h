#pragma once

// ---------------------------------------------------------------------------
// read 便捷函数（参考 vsg/io/read.h 迁移，原版 MIT License）。
//
// read(filename, options) 按序遍历 options->reader_writers，把文件名交给
// 第一个「支持并成功」的插件。返回 Result<ref_ptr<Object>>：
//   - Ok(ref_ptr)        —— 加载成功；
//   - Err(NotSupported)  —— 全部插件都不支持该格式（options 为空亦如此）；
//   - Err(其他码 + 消息) —— 某插件识别格式但解析出错（透传该错误）。
//
// 与 VSG 原版的差异（有意裁剪，详见 08_io_mapping.md「读写分派（阶段 7）」）：
//   - 返回 Result 而非 ref_ptr + ReadError（错误处理统一到 Status/Result）。
//   - 砍多文件 read(Paths) 并行加载（无消费者）。
//   - 砍 read(istream)/read(memory) 重载（无消费者）。
//   - 砍 read_cast<T> 便捷模板（无消费者）。
// ---------------------------------------------------------------------------

#include <asg/core/object.h>
#include <asg/core/result.h>
#include <asg/io/io_options.h>
#include <asg/io/path.h>

namespace asg
{

// 按扩展名遍历已注册 ReaderWriter 插件读取文件（见文件头注释）。
[[nodiscard]] extern ASG_API Result<ref_ptr<Object>> read(const Path& filename, ref_ptr<const IoOptions> options = {});

} // namespace asg
