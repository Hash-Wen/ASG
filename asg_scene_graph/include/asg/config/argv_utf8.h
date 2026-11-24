#pragma once

#include <asg/export.h> // `ASG_API`：asg 是 DLL，跨 DLL 使用必须导出

#include <string>
#include <vector>

namespace asg::config
{

// 把 `main(int, char**)` 的参数转成 **UTF-8**。
//
// 用法（每个 `main` 开头三行）：
//     asg::config::ArgvUtf8 utf8_args(argc, argv);
//     argc = utf8_args.argc();
//     argv = utf8_args.argv();
//
// **为什么需要**：中文 Windows 的 `argv` 是系统 ANSI 代码页（GBK/CP936），而项目内部的
// `asg::Path` 按 **UTF-8** 存字节 ⇒ 中文路径在**进入文件系统之前**就已损坏。
// 实测：`D:\...\08_通用数据\瞪羚谷精模\dlg.gltf` 被解释成 `08_通觾式驖湹蓙绻堯珓dlg.gltf`，
// 加载直接失败（`read_gltf: 无法打开`）。
//
// ⚠️ **文件 IO 本身没有问题**，不要往磁盘层查：`file_system.cpp` 的 `fopen(Path)` 走
//    `_wfopen_s`（宽字符），`gltf_read.cpp` 用 `std::filesystem::path(path.native())` ——
//    只要路径字符串是对的，中文完全能读。缺的只是「argv → 字符串」这一段转换。
//
// 非 Windows：argv 本来就是 UTF-8 ⇒ 原样透传。
class ASG_API ArgvUtf8
{
public:
    // 生命周期内持有转换结果；`argv()` 返回的指针在本对象存活期间有效。
    ArgvUtf8(int argc, char** argv);

    [[nodiscard]] int argc() const { return argc_; }
    [[nodiscard]] char** argv() { return argv_.data(); }

    ArgvUtf8(const ArgvUtf8&) = delete;
    ArgvUtf8& operator=(const ArgvUtf8&) = delete;

private:
    std::vector<std::string> storage_; // 每个参数一份（先 reserve 再取 data()，地址稳定）
    std::vector<char*> argv_;          // 末尾恒为 nullptr（C 约定）
    int argc_ = 0;
};

} // namespace asg::config
