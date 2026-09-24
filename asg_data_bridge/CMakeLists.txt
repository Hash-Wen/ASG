# ---------------------------------------------------------------------------
# asg_data_bridge：数据桥工程（对齐 vsgXchange），外部数据（模型/图片）→ asg 纯数据。
#
# 命名空间 asg_data_bridge::，不并入 asg::；依赖 asg 库 + assimp（vcpkg manifest）。
# 当前为静态库（最简：避免 DLL 导出宏额外工作，示例直接链接；后续如需 DLL 再转）。
#
# assimp：vcpkg 提供 CONFIG 包，target 为 assimp::assimp（含其传递依赖）。
# stb：header-only 图片解码（stb_image.h）。vcpkg 的 stb port 不提供 CMake config 包
# （无 stbConfig.cmake，无法 find_package），改由 vcpkg toolchain 自动把其 include
# 目录加入编译，代码里 #include <stb_image.h> 即可（stb_image_impl.cpp 定义实现）。
# ---------------------------------------------------------------------------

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
