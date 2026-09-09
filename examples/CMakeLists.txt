# ---------------------------------------------------------------------------
# 示例程序
# ---------------------------------------------------------------------------

# E.2 shader 外置：把 resources/shaders 拷到 target 运行目录 shaders/。scene_pipeline
# 运行期从 exe 同目录 shaders/ 读取（见 src/backend/scene_pipeline.cpp resolve_shader_file），
# 也可用环境变量 PLS_SHADER_PATH 覆盖。改 shader 文件无需重编 C++，重跑 exe 即生效。
function(pls_deploy_shaders target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/resources/shaders
            $<TARGET_FILE_DIR:${target}>/shaders
    )
endfunction()

# M5 最小可用 Viewer：三行核心逻辑出窗渲染多 Geometry 场景树。
add_executable(viewer
    viewer/main.cpp
)
target_link_libraries(viewer PRIVATE pls::pls)
pls_deploy_shaders(viewer)

# C5 棋盘格贴图：程序化生成 Array2D<ubvec4> 棋盘格 → Image → create_box 贴图 → 渲染。
# 验证「顶点 → 纹理 → 采样」端到端链路与 UV 方向。渲染后端由 -m 指定（默认 OpenGL）。
add_executable(checker_texture
    checker_texture/main.cpp
)
target_link_libraries(checker_texture PRIVATE pls::pls)
pls_deploy_shaders(checker_texture)

# D2 数据桥验证：Options 挂 AssimpReaderWriter 读 .obj，验证「工程 → assimp 链接 →
# 扩展名分派 → 导入」链路。依赖 pls_data_bridge（独立工程，链接 assimp）。
add_executable(data_bridge_demo
    data_bridge_demo/main.cpp
)
target_link_libraries(data_bridge_demo PRIVATE pls::pls pls_data_bridge)
pls_deploy_shaders(data_bridge_demo)
# 拷贝测试模型到运行目录，使示例默认 box.obj 可被找到。
add_custom_command(TARGET data_bridge_demo POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/data_bridge_demo/box.obj
        $<TARGET_FILE_DIR:data_bridge_demo>/box.obj
)

# E.1 压测：程序化大场景（--count 个独立立方体 draw），验证 deferred 并行录制
# （--threads 0/1/4）的 cpu_submit 加速比。统计需 PLS_BENCH=1。
add_executable(mt_stress
    mt_stress/main.cpp
)
target_link_libraries(mt_stress PRIVATE pls::pls)
pls_deploy_shaders(mt_stress)

# E3-v 材质参数区分：同一几何 × 4 个不同 base_color_factor（attribute 路线，四端一致）。
add_executable(material_diff
    material_diff/main.cpp
)
target_link_libraries(material_diff PRIVATE pls::pls)
pls_deploy_shaders(material_diff)

# D5 模型查看器：加载真实 obj（带 UV + 贴图），Trackball 控制查看。
# 依赖 pls_data_bridge（assimp 导入 + stb 贴图解码）。
add_executable(model_viewer
    model_viewer/main.cpp
)
target_link_libraries(model_viewer PRIVATE pls::pls pls_data_bridge)
pls_deploy_shaders(model_viewer)
# 拷贝 female02 模型资源（obj + mtl + 贴图）到运行目录，示例用相对路径读取。
add_custom_command(TARGET model_viewer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/../pls_data_bridge/resource/model/obj/female02
        $<TARGET_FILE_DIR:model_viewer>/female02
)

# 多后端最小验证：对照 DG 官方 Tutorial01，独立于 PLS backend 验证 Diligent 在
# D3D11/D3D12/OpenGL/Vulkan 四后端下的程序化三角形绘制链路（用于排查各后端不显示问题）。
# 直接链接 DG 四后端库 + glfw，不走 pls 的 DgContext 封装。
# 用法：gl_minimal [-m d3d11|d3d12|gl|vk]，默认 OpenGL。
add_executable(gl_minimal
    gl_minimal/main.cpp
)
find_package(glfw3 CONFIG REQUIRED)
target_link_libraries(gl_minimal PRIVATE glfw)
set(DILIGENT_LIB_DIR "${DILIGENT_INSTALL_DIR}/lib/DiligentCore/$<CONFIG>")
target_include_directories(gl_minimal PRIVATE ${DILIGENT_INSTALL_DIR}/include/DiligentCore)
target_link_libraries(gl_minimal
    PRIVATE
        # 核心引擎（两配置同名）
        "${DILIGENT_LIB_DIR}/DiligentCore.lib"

        # 图形后端：v2.5.6 起不再合并进 DiligentCore.lib，四后端独立产出，须逐个链接。
        # gl_minimal 支持运行时切换后端（-m d3d11/d3d12/gl/vk），故四个全部链接。
        "${DILIGENT_LIB_DIR}/GraphicsEngineD3D11_64$<$<CONFIG:Debug>:d>$<$<CONFIG:Release>:r>.lib"
        "${DILIGENT_LIB_DIR}/GraphicsEngineD3D12_64$<$<CONFIG:Debug>:d>$<$<CONFIG:Release>:r>.lib"
        "${DILIGENT_LIB_DIR}/GraphicsEngineOpenGL_64$<$<CONFIG:Debug>:d>$<$<CONFIG:Release>:r>.lib"
        "${DILIGENT_LIB_DIR}/GraphicsEngineVk_64$<$<CONFIG:Debug>:d>$<$<CONFIG:Release>:r>.lib"

        # glslang 系列（shader 编译）：Debug 带 d 后缀
        "${DILIGENT_LIB_DIR}/glslang$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/GenericCodeGen$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/MachineIndependent$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/OSDependent$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/SPIRV$<$<CONFIG:Debug>:d>.lib"

        # SPIRV-Cross（HLSL2GLSL 等）：Debug 带 d 后缀
        "${DILIGENT_LIB_DIR}/spirv-cross-core$<$<CONFIG:Debug>:d>.lib"
        "${DILIGENT_LIB_DIR}/spirv-cross-glsl$<$<CONFIG:Debug>:d>.lib"

        # 其余第三方库：Debug/Release 同名
        "${DILIGENT_LIB_DIR}/SPIRV-Tools.lib"
        "${DILIGENT_LIB_DIR}/SPIRV-Tools-opt.lib"
        "${DILIGENT_LIB_DIR}/glew-static.lib"

        # master 分支需额外链接：volk/xxhash（Vulkan 后端引用）、nvapi64（D3D 后端引用
        # NvAPI，构建时由 FetchContent 拉取，已手动复制进 install lib/DiligentCore）。
        "${DILIGENT_LIB_DIR}/volk.lib"
        "${DILIGENT_LIB_DIR}/xxhash.lib"
        "${DILIGENT_LIB_DIR}/nvapi64.lib"
)
if(WIN32)
    target_compile_definitions(gl_minimal PRIVATE PLATFORM_WIN32=1)
    # Windows 系统库：Diligent 各后端引用的系统符号（d3d11/dxgi/d3d12/d3dcompiler 等）
    # 由最终链接目标提供（Diligent 静态库自身不携带系统库依赖），与 pls 库一致。
    target_link_libraries(gl_minimal PRIVATE opengl32 gdi32 user32 d3d11 dxgi d3d12 dxguid d3dcompiler)
endif()
