# ---------------------------------------------------------------------------
# PLS 核心库（单库）
#
# 功能域划分：core（基础设施）/ maths（数学）/ nodes（场景图）/ io（日志）/
# backend（渲染后端，Diligent）。命名空间统一为 pls::。
#
# 依赖关系：
#   - 前四个功能域零外部依赖
#   - backend 依赖 Diligent（PRIVATE，不泄漏给使用方）
# ---------------------------------------------------------------------------

# ---------------------------------------------------------------------------
# Diligent Engine 产物（backend 需要）
#
# Diligent 已迁出独立构建（见 F:\03_WORKSPACE\Clion\.github_codes\DiligentCore\build_diligent.bat），
# 此处只引用 install 产物（头文件 + 静态库），不再下载/编译源码。
# 产物目录结构：
#   <DILIGENT_INSTALL_DIR>/include         头文件（路径与源码一致，如 Graphics/GraphicsEngine/interface/）
#   <DILIGENT_INSTALL_DIR>/lib/<配置>/     DiligentCore.lib（合并库）+ 第三方静态库
# 若迁移 Diligent 路径，修改下面的缓存变量即可，无需改代码。
# ---------------------------------------------------------------------------
set(DILIGENT_INSTALL_DIR
    "${CMAKE_CURRENT_LIST_DIR}/../../.github_codes/DiligentCore/.install"
    CACHE PATH "Diligent install 产物目录（含 include 与 lib/<config>）")

# ---------------------------------------------------------------------------
# pls 库
# ---------------------------------------------------------------------------
add_library(pls SHARED
    core/allocator.cpp
    core/auxiliary.cpp
    core/intrusive_allocator.cpp
    core/object.cpp
    maths/common.cpp
    maths/transform.cpp
    nodes/node.cpp
    nodes/group.cpp
    nodes/geometry.cpp
    app/camera.cpp
    app/view.cpp
    app/window.cpp
    app/viewer.cpp
    backend/render_engine.cpp
)

add_library(pls::pls ALIAS pls)

# 公共头文件目录（使用方通过 #include <pls/...> 访问）。
target_include_directories(pls
    PUBLIC
        ${CMAKE_SOURCE_DIR}/include
)

# Diligent 头文件（PRIVATE，不泄漏给使用方）。
target_include_directories(pls
    PRIVATE
        ${DILIGENT_INSTALL_DIR}/include
)

# ---------------------------------------------------------------------------
# GLFW（app 域窗口，PRIVATE）
#
# GLFW 上移到 pls 库：仅 app/window.cpp 使用，不泄漏给使用方。vcpkg manifest
# 已声明 glfw3 依赖，此处 find_package 后链接其导出目标 glfw。
# ---------------------------------------------------------------------------
find_package(glfw3 CONFIG REQUIRED)
target_link_libraries(pls PRIVATE glfw)

# Diligent 静态库链接（PRIVATE）。
# 说明：
#   - DiligentCore.lib 是官方合并静态库（含 GraphicsEngine + D3D11/D3D12/OpenGL/Vulkan 后端）；
#   - 第三方库（glslang/SPIRV-Tools/volk/glew 等）不合并，需逐个链接；
#   - Debug 目标名带 "d" 后缀、Release 不带，用生成器表达式按配置拼接；
#   - 使用方无需定义 DILIGENT_*_SHARED 宏（未定义即静态链接路径）。
set(DILIGENT_LIB_DIR "${DILIGENT_INSTALL_DIR}/lib/$<CONFIG>")

target_link_libraries(pls
    PRIVATE
        # 合并静态库：核心引擎 + 四个后端
        "${DILIGENT_LIB_DIR}/DiligentCore.lib"

        # glslang 系列（shader 编译）：Debug 带 d 后缀
        "${DILIGENT_LIB_DIR}/glslang$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/GenericCodeGen$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/MachineIndependent$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/OSDependent$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/SPIRV$<$<CONFIG:Debug>:d>.lib"

        # SPIRV-Cross（HLSL2GLSL 等）：Debug 带 d 后缀
        "${DILIGENT_LIB_DIR}/spirv-cross-core$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/spirv-cross-glsl$<$<CONFIG:Debug>:d>.lib"

        # NVAPI（D3D11/D3D12 的 NVIDIA 扩展，Diligent 在 Windows x64 强制启用）：
        # 导入库不区分 Debug/Release，已由 build_diligent.bat 复制进 install 的 lib 目录。
        # 注意：链接后 pls.dll 强依赖 nvapi64.dll（NVIDIA 驱动自带）。
        "${DILIGENT_LIB_DIR}/nvapi64.lib"

        # 其余第三方库：Debug/Release 同名
        "${DILIGENT_LIB_DIR}/SPIRV-Tools.lib"
        "${DILIGENT_LIB_DIR}/SPIRV-Tools-opt.lib"
        "${DILIGENT_LIB_DIR}/volk.lib"
        "${DILIGENT_LIB_DIR}/glew-static.lib"
        "${DILIGENT_LIB_DIR}/xxhash.lib"
)

# Diligent 平台宏：之前由 Diligent-PublicBuildSettings 传播，install 后需自补
# （PlatformDefinitions.h 要求定义 PLATFORM_WIN32 / PLATFORM_LINUX 等）。
if(WIN32)
    target_compile_definitions(pls PRIVATE PLATFORM_WIN32=1)
else()
    target_compile_definitions(pls PRIVATE PLATFORM_LINUX=1)
endif()

# Windows 系统库：Diligent 各后端引用的系统符号（d3d11/dxgi/d3dcompiler/opengl32/gdi32 等）
# 由最终链接目标提供（Diligent 静态库自身不携带系统库依赖）。
if(WIN32)
    target_link_libraries(pls
        PRIVATE
            d3d11
            dxgi
            d3d12
            dxguid
            d3dcompiler
            opengl32
            gdi32
            user32
    )
endif()

# 动态库导出宏：构建时定义 PLS_BUILD_DLL；使用方定义 PLS_USE_DLL。
target_compile_definitions(pls PRIVATE PLS_BUILD_DLL)
target_compile_definitions(pls INTERFACE PLS_USE_DLL)

# Debug 产物带 d 后缀（pls_d.dll / pls_d.lib），与 Diligent 静态库的 d 后缀惯例一致。
set_target_properties(pls PROPERTIES DEBUG_POSTFIX "d")

# Release 也要生成 PDB：MSVC 的 Release 配置默认不带 /Zi、也不产生 PDB，
# 这里显式补上，使 Release 版 pls.dll 也带调试符号（对应 Diligent 的 RelWithDebInfo 诉求）。
if(MSVC)
    target_compile_options(pls PRIVATE $<$<CONFIG:Release>:/Zi>)
    target_link_options(pls PRIVATE $<$<CONFIG:Release>:/DEBUG>)
endif()

# ---------------------------------------------------------------------------
# 安装规则（默认前缀为工程根 .install，见顶层 CMakeLists.txt）
#   头文件      -> include/
#   导入库/静态 -> lib/<配置>/
#   DLL + PDB   -> bin/<配置>/
# ---------------------------------------------------------------------------
# 注意：Windows DLL 目标下不要写 LIBRARY DESTINATION——CMake 3.31 会把它误用于
# 导入库（.lib 被吸到 bin/）。只写 RUNTIME + ARCHIVE，PDB 用 TARGET_PDB_FILE 单独装。
install(TARGETS pls
    RUNTIME DESTINATION bin/$<CONFIG>
    ARCHIVE DESTINATION lib/$<CONFIG>
)

install(FILES $<TARGET_PDB_FILE:pls>
    DESTINATION bin/$<CONFIG>
    OPTIONAL
)

install(DIRECTORY ${CMAKE_SOURCE_DIR}/include/
    DESTINATION include
    FILES_MATCHING PATTERN "*.h"
)

# C++20 已在顶层设置。
