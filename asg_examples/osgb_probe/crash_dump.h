#pragma once

// ---------------------------------------------------------------------------
// 崩溃转储（Windows Minidump）
//
// 安装后，进程在下列情况会先写出 `.dmp` 再终止：
//   · 访问违例 / 除零 / 栈溢出等 SEH 未处理异常（`SetUnhandledExceptionFilter`）；
//   · C++ 异常一路逃出 `main`（`std::terminate`）；
//   · 纯虚函数调用（`_set_purecall_handler`）；
//   · CRT 参数检查失败（`_set_invalid_parameter_handler`）。
//
// `.dmp` 用 Visual Studio「打开文件 → 转储」或 WinDbg 打开即可看调用栈
// （需要与 dump 同一次构建的 `.pdb`，Debug 目录里就有）。
//
// 输出目录优先级：参数 `dump_dir` > 环境变量 `ASG_CRASH_DUMP_DIR` > exe 所在目录。
// ---------------------------------------------------------------------------

#if defined(_WIN32)
void install_crash_dump_handler(const char* dump_dir = nullptr);
#else
inline void install_crash_dump_handler(const char* /*dump_dir*/ = nullptr) {}
#endif
