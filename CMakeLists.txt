cmake_minimum_required(VERSION 3.24)

project(PLS
        VERSION 0.1.0
        DESCRIPTION "PLS - Please, Let it show. A VulkanSceneGraph-inspired scene graph backed by Diligent Engine."
        LANGUAGES CXX)

# ---------------------------------------------------------------------------
# 全局设置
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 统一源文件为 UTF-8：MSVC 默认按本机代码页解读无 BOM 的源文件，中文会乱码；
# 加 /utf-8 让 MSVC 将源码视为 UTF-8（GCC/Clang 默认即 UTF-8，无需设置）。
if(MSVC)
    add_compile_options(/utf-8)
endif()

# 统一运行时输出目录：所有 DLL/exe 输出到 bin/<配置>/。
# 若不统一，pls.dll 在 src/Debug/、示例 exe 在 examples/Debug/，运行时互相找不到。
# （VSG 等成熟项目同此做法）
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")

# 默认安装前缀：项目根 .install（用户未显式指定时）。
# 产物结构：include/ + lib/<配置>/ + bin/<配置>/，与 Diligent install 目录结构一致。
if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(CMAKE_INSTALL_PREFIX "${CMAKE_SOURCE_DIR}/.install"
        CACHE PATH "Install prefix (default: <project>/.install)" FORCE)
endif()

# vcpkg toolchain（manifest 模式）。toolchain 文件通过 CMakePresets.json 里的
# CMAKE_TOOLCHAIN_FILE 注入，这里无需额外处理，只需定位依赖包即可。
if(DEFINED CMAKE_TOOLCHAIN_FILE)
    message(STATUS "Using toolchain: ${CMAKE_TOOLCHAIN_FILE}")
endif()

# ---------------------------------------------------------------------------
# 选项
# ---------------------------------------------------------------------------
option(PLS_BUILD_EXAMPLES "Build example applications" ON)
option(PLS_BUILD_TESTS "Build unit tests" ON)
option(PLS_BUILD_DATA_BRIDGE "Build pls_data_bridge (external data bridge, depends on assimp)" ON)

# ---------------------------------------------------------------------------
# 核心库（单库 + 功能域划分：core / maths / nodes / io / backend）
# ---------------------------------------------------------------------------
add_subdirectory(src)

# ---------------------------------------------------------------------------
# 数据桥（外部模型/图片 → pls 纯数据，依赖 assimp）。
# 在 examples 之前添加，使 examples 里依赖 pls_data_bridge 的示例可引用其 target。
# ---------------------------------------------------------------------------
if(PLS_BUILD_DATA_BRIDGE)
    add_subdirectory(pls_data_bridge)
endif()

# ---------------------------------------------------------------------------
# 示例程序
# ---------------------------------------------------------------------------
if(PLS_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# ---------------------------------------------------------------------------
# 单元测试
# ---------------------------------------------------------------------------
if(PLS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
