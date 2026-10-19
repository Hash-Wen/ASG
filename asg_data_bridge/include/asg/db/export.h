#pragma once

// ---------------------------------------------------------------------------
// 数据桥导出宏（与 `asg/export.h` 同构，独立一套）。
//
// 桥是**独立动态库**（对齐 VSG 的 `vsgXchange`）：ASG 主线不依赖它，
// 只有需要"ASG 不支持的格式"的消费方（示例 / 工具）才链接它。
//   - 构建桥自身：CMake 定义 `ASG_DB_BUILD_DLL` ⇒ `dllexport`
//   - 使用方：定义 `ASG_DB_USE_DLL` ⇒ `dllimport`
//   - Linux/macOS：visibility("default")
// ---------------------------------------------------------------------------

#if defined(_WIN32)
#    if defined(ASG_DB_BUILD_DLL)
#        define ASG_DB_API __declspec(dllexport)
#    elif defined(ASG_DB_USE_DLL)
#        define ASG_DB_API __declspec(dllimport)
#    else
#        define ASG_DB_API
#    endif
#elif defined(__GNUC__) || defined(__clang__)
#    define ASG_DB_API __attribute__((visibility("default")))
#else
#    define ASG_DB_API
#endif
