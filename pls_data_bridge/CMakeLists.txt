# ---------------------------------------------------------------------------
# pls_data_bridge：数据桥工程（对齐 vsgXchange），外部数据（模型/图片）→ pls 纯数据。
#
# 命名空间 pls_data_bridge::，不并入 pls::；依赖 pls 库 + assimp（vcpkg manifest）。
# 当前为静态库（最简：避免 DLL 导出宏额外工作，示例直接链接；后续如需 DLL 再转）。
#
# assimp：vcpkg 提供 CONFIG 包，target 为 assimp::assimp（含其传递依赖）。
# ---------------------------------------------------------------------------

find_package(assimp CONFIG REQUIRED)
# stb：header-only 图片解码（stb_image.h）。vcpkg 的 stb port 不提供 CMake config 包
# （无 stbConfig.cmake，无法 find_package），改由 vcpkg toolchain 自动把其 include
# 目录加入编译，代码里 #include <stb_image.h> 即可（stb_image_impl.cpp 定义实现）。

add_library(pls_data_bridge STATIC
    src/assimp_reader_writer.cpp
    src/stb_image_impl.cpp
)

target_include_directories(pls_data_bridge
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(pls_data_bridge
    PRIVATE
        pls::pls
        assimp::assimp
)

# 头文件按 pubic 依赖可用（assimp 头文件仅 cpp 内部使用，不泄漏到接口）。
