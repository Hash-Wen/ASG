#pragma once

// ---------------------------------------------------------------------------
// PLS 动态库导出宏（跨平台，统一）
//
// 构建动态库（DLL/SO）时由 CMake 定义 PLS_BUILD_DLL：
//   - Windows 动态库：dllexport；使用方：dllimport（PLS_USE_DLL）
//   - Windows 静态库：不导入导出（空宏）
//   - Linux/macOS（GCC/Clang）：visibility("default")
//   - 其他编译器：空宏（退化为全导出，兼容但不压缩符号）
// ---------------------------------------------------------------------------

#if defined(_WIN32)
#    if defined(PLS_BUILD_DLL)
#        define PLS_API __declspec(dllexport)
#    elif defined(PLS_USE_DLL)
#        define PLS_API __declspec(dllimport)
#    else
#        define PLS_API
#    endif
#elif defined(__GNUC__) || defined(__clang__)
#    define PLS_API __attribute__((visibility("default")))
#else
#    define PLS_API
#endif
