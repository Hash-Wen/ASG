#pragma once

// ---------------------------------------------------------------------------
// asg 动态库导出宏（跨平台，统一）
//
// 构建动态库（DLL/SO）时由 CMake 定义 ASG_BUILD_DLL：
//   - Windows 动态库：dllexport；使用方：dllimport（ASG_USE_DLL）
//   - Windows 静态库：不导入导出（空宏）
//   - Linux/macOS（GCC/Clang）：visibility("default")
//   - 其他编译器：空宏（退化为全导出，兼容但不压缩符号）
// ---------------------------------------------------------------------------

#if defined(_WIN32)
#    if defined(ASG_BUILD_DLL)
#        define ASG_API __declspec(dllexport)
#    elif defined(ASG_USE_DLL)
#        define ASG_API __declspec(dllimport)
#    else
#        define ASG_API
#    endif
#elif defined(__GNUC__) || defined(__clang__)
#    define ASG_API __attribute__((visibility("default")))
#else
#    define ASG_API
#endif
