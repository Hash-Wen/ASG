cmake_minimum_required(VERSION 3.24)

# ---------------------------------------------------------------------------
# asg_data_bridge：数据桥（对齐 vsgXchange），外部数据（模型 / 图片）→ asg 纯数据。
#
# 命名空间 asg::db（不并入 asg::）；当前为**静态库**（最简：避免 DLL 导出宏额外工作）。
#
# ⚠️ 本文件**既是独立仓的顶层**，也可被总集以 `add_subdirectory(asg_data_bridge)` 纳入：
#   · 独立：`cmake -S asg_data_bridge -B build`（自带 `vcpkg.json` / `CMakePresets.json`），
#     库依赖经 **find_package(asg CONFIG)** 取得（先构建+安装库仓，或用 CMAKE_PREFIX_PATH 指过去）；
#   · 总集：`asg::scenegraph` 已由库仓的 `add_subdirectory` 定义 ⇒ 直接复用，**不做** find_package。
#   两种形态共用同一份定义；本文件路径一律锚 `CMAKE_CURRENT_SOURCE_DIR`（= 本目录）。
#
# assimp：vcpkg 提供 CONFIG 包，target 为 assimp::assimp（含其传递依赖）。
# stb：header-only（stb_image.h）。vcpkg 的 stb port **不提供** CMake config 包（无法
#   find_package），改由 vcpkg toolchain 自动把其 include 目录加入编译，代码里
#   `#include <stb_image.h>` 即可（`stb_image_impl.cpp` 定义实现）。
# ---------------------------------------------------------------------------
project(asg_data_bridge
        VERSION 0.1.0
        DESCRIPTION "asg 数据桥：外部模型 / 图片 → asg 纯数据（assimp + stb）"
        LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/utf-8) # 本仓与库头均含中文注释：缺它 MSVC 有"行连接"风险
endif()

# 运行期产物落 `bin/<配置>`（与库仓同一约定；本仓是静态库，受益的是链接它的 exe 与测试）
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")

# 库依赖：总集内 target 已存在 ⇒ 跳过；独立构建 ⇒ 从**安装产物**取（V5.2.3 的"发布态"）。
# （开发态的 FetchContent 变体见 roadmap_v5 V5.2.3 / MD2，需要时再加，不影响此处。）
if(NOT TARGET asg::scenegraph)
    find_package(asg CONFIG REQUIRED)
endif()

find_package(assimp CONFIG REQUIRED)

add_library(asg_data_bridge STATIC
    src/assimp_reader_writer.cpp
    src/stb_image_impl.cpp
    # F.1 对拍基建：图片写出（stb_image_write，PNG）。
    src/stb_image_write_impl.cpp
    src/write_image.cpp
    # v5 G3：HDR 环境图读入（stb_image 的 float 解码路径 → IBL 的环境来源）。
    src/read_image.cpp
)

# 公开头目录：BUILD_INTERFACE 供源树内使用，INSTALL_INTERFACE 供导出的包使用。
# 公开头只 include <asg/...>（不泄漏 assimp/stb），故消费方无需它们的头文件。
target_include_directories(asg_data_bridge
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(asg_data_bridge
    PRIVATE
        asg::scenegraph
        assimp::assimp
)

# 头文件按 pubic 依赖可用（assimp 头文件仅 cpp 内部使用，不泄漏到接口）。

# ---------------------------------------------------------------------------
# 安装与包导出（find_package(asg_data_bridge CONFIG) 支持）
#
# 静态库会把 PRIVATE 依赖以 $<LINK_ONLY:...> 形式写入接口（最终链接确实需要它们），
# 故消费方必须能解析出 asg 与 assimp → 配置文件里 find_dependency 两者
#（见 cmake/asg_data_bridge-config.cmake.in）。stb 无需处理：实现已编译进本静态库。
# ---------------------------------------------------------------------------
install(TARGETS asg_data_bridge
    EXPORT asg_data_bridgeTargets
    ARCHIVE DESTINATION lib/$<CONFIG>
    INCLUDES DESTINATION include
)

install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/include/
    DESTINATION include
    FILES_MATCHING PATTERN "*.h"
)

install(EXPORT asg_data_bridgeTargets
    NAMESPACE asg_data_bridge::
    DESTINATION lib/cmake/asg_data_bridge
)

include(CMakePackageConfigHelpers)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/asg_data_bridge-config.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/asg_data_bridge-config.cmake
    INSTALL_DESTINATION lib/cmake/asg_data_bridge
)

write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/asg_data_bridge-config-version.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/asg_data_bridge-config.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/asg_data_bridge-config-version.cmake
    DESTINATION lib/cmake/asg_data_bridge
)
