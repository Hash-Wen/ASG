# ---------------------------------------------------------------------------
# 示例程序
# ---------------------------------------------------------------------------

# M5 最小可用 Viewer：三行核心逻辑出窗渲染多 Geometry 场景树。
add_executable(viewer
    viewer/main.cpp
)
target_link_libraries(viewer PRIVATE pls::pls)

# 四后端对比：同一场景开四个窗口（D3D11/D3D12/OpenGL/Vulkan）并排渲染。
add_executable(multi_backend
    multi_backend/main.cpp
)
target_link_libraries(multi_backend PRIVATE pls::pls)

# GL 最小验证：对照 DG 官方 Tutorial01，独立于 PLS backend 验证 Diligent OpenGL
# 后端的程序化三角形绘制链路（用于排查 GL 不显示问题）。
# 直接链接 DG OpenGL 后端库 + glfw，不走 pls 的 DgContext 封装。
add_executable(gl_minimal
    gl_minimal/main.cpp
)
find_package(glfw3 CONFIG REQUIRED)
target_link_libraries(gl_minimal PRIVATE glfw)
set(DILIGENT_LIB_DIR "${DILIGENT_INSTALL_DIR}/lib/DiligentCore/$<CONFIG>")
target_include_directories(gl_minimal PRIVATE ${DILIGENT_INSTALL_DIR}/include/DiligentCore)
target_link_libraries(gl_minimal
    PRIVATE
        "${DILIGENT_LIB_DIR}/DiligentCore.lib"
        "${DILIGENT_LIB_DIR}/GraphicsEngineOpenGL_64$<$<CONFIG:Debug>:d>$<$<CONFIG:Release>:r>.lib"
        "${DILIGENT_LIB_DIR}/glslang$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/GenericCodeGen$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/MachineIndependent$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/OSDependent$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/SPIRV$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/spirv-cross-core$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/spirv-cross-glsl$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/SPIRV-Tools.lib"
        "${DILIGENT_LIB_DIR}/SPIRV-Tools-opt.lib"
        "${DILIGENT_LIB_DIR}/glew-static.lib"
)
if(WIN32)
    target_compile_definitions(gl_minimal PRIVATE PLATFORM_WIN32=1)
    target_link_libraries(gl_minimal PRIVATE opengl32 gdi32 user32)
endif()
