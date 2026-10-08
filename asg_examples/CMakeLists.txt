cmake_minimum_required(VERSION 3.24)

# ---------------------------------------------------------------------------
# asg_examples —— 面向使用方的**演示**仓（对齐 VSG 的 `vsgExamples`）
#
# 定位：**教学 / 演示**——每个示例展示 asg 的一类用法。项目自身的**质量保障资产**
# （对拍回归 / 基准 / 排障 / 探针）不在此列，见 `../asg_verification/`。
#
# ⚠️ 本文件**既是独立仓的顶层**，也可被总集以 `add_subdirectory(asg_examples)` 纳入：
#   · 独立：`cmake -S asg_examples -B build`（自带 `vcpkg.json` / `CMakePresets.json`）；
#     `asg` / `asg_data_bridge` 经 **find_package** 从**安装产物**取（先构建 + 安装那两个仓，
#     或用 `CMAKE_PREFIX_PATH` 指过去）；shader 与运行期 DLL 都要**部署到 exe 同目录**。
#   · 总集：`asg::scenegraph` / `asg_data_bridge` 已由各自 `add_subdirectory` 定义 ⇒ 直接复用，
#     **不做** find_package（所有产物同在 `bin/<配置>/`，无需拷 DLL）。
#   两条路径共用同一份定义；本文件路径一律锚 `CMAKE_CURRENT_SOURCE_DIR`（= 本目录）。
#
# 接入形态照 `cmake/consumer_template/`（V5.0.3 定案："模板内给等价 add_custom_command 片段"）
# 与 `asg_verification/`（V5.6 已落地的那套双形态）。
# ---------------------------------------------------------------------------
project(asg_examples
        VERSION 0.1.0
        DESCRIPTION "ASG 示例：面向使用方的演示（viewer / checker_texture / data_bridge_demo / model_viewer）"
        LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 坑 ①（consumer_template 同款）：**必须** /utf-8 —— 库公共头是 UTF-8 且含中文注释，MSVC 默认按
# 本机代码页解读无 BOM 源文件，CJK 字节对可能解出末尾反斜杠 ⇒ **行连接**（报错行号比实际少，极难查）。
if(MSVC)
    add_compile_options(/utf-8)
endif()

# 运行期产物落 `bin/<配置>`（与各仓同一约定）
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")

# ---------------------------------------------------------------------------
# 依赖解析（双形态）
# ---------------------------------------------------------------------------
if(NOT TARGET asg::scenegraph)
    find_package(asg CONFIG REQUIRED)
endif()
# 数据桥：总集内是**裸目标名**，包侧是**带命名空间**的目标（桥仓 install(EXPORT) 用 NAMESPACE asg_data_bridge::）
if(NOT TARGET asg_data_bridge AND NOT TARGET asg_data_bridge::asg_data_bridge)
    find_package(asg_data_bridge CONFIG REQUIRED)
endif()
if(TARGET asg_data_bridge)
    set(_asg_db_target asg_data_bridge)
else()
    set(_asg_db_target asg_data_bridge::asg_data_bridge)
endif()

# ---------------------------------------------------------------------------
# shader 契约资产部署：`asg_deploy_shaders()` 的**等价物**（伞仓那个函数本目录拿不到）。
# 目录来源优先级：源码树（总集 / 五仓并列检出）→ 包暴露（独立构建，V5.0.3 形态）。
# 运行期从 **exe 同目录** `shaders/` 读取（也可用环境变量 ASG_SHADER_PATH 覆盖）。
# ---------------------------------------------------------------------------
if(DEFINED ASG_SHADER_SOURCE_DIR AND EXISTS "${ASG_SHADER_SOURCE_DIR}")
    set(_asg_shader_dir "${ASG_SHADER_SOURCE_DIR}")
elseif(DEFINED asg_SHADER_DIR AND EXISTS "${asg_SHADER_DIR}")
    set(_asg_shader_dir "${asg_SHADER_DIR}")
else()
    message(FATAL_ERROR
        "shader 契约资产目录不可得：需要 ASG_SHADER_SOURCE_DIR（总集 / 源码树）"
        "或 asg_SHADER_DIR（asg 包暴露，见 asg_scene_graph/cmake/asg-config.cmake.in）。")
endif()

function(asg_examples_deploy_shaders target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${_asg_shader_dir}"
            "$<TARGET_FILE_DIR:${target}>/shaders"
    )
endfunction()

# ---------------------------------------------------------------------------
# 坑 ②（consumer_template 同款）：运行期 DLL —— **整目录**拷 `asg_RUNTIME_DIR`。
# 仅在**独立构建**（find_package 取包）时需要；总集内所有产物同在 `bin/<配置>/`，是 no-op。
# 为什么必须整目录：`$<TARGET_RUNTIME_DLLS:>` **不递归**，只给直接链接的 DLL；asg.dll 自身还依赖
# vcpkg 的 glfw3.dll 等 ⇒ 漏了会在**加载期**直接 `0xC0000135 STATUS_DLL_NOT_FOUND`，**无可读报错**。
# 注意：`asg_RUNTIME_DIR` 含 `$<CONFIG>`，只能用于 add_custom_command 这类生成器上下文。
# ---------------------------------------------------------------------------
if(DEFINED asg_RUNTIME_DIR)
    function(asg_examples_copy_runtime target)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${asg_RUNTIME_DIR}"
                "$<TARGET_FILE_DIR:${target}>"
        )
    endfunction()
else()
    function(asg_examples_copy_runtime target)
        # 总集内：no-op（同目录，DLL 已在运行目录）
    endfunction()
endif()

# ---------------------------------------------------------------------------
# 示例
# ---------------------------------------------------------------------------

# M5 最小可用 Viewer：三行核心逻辑出窗渲染多 Geometry 场景树。
add_executable(viewer
    viewer/main.cpp
)
target_link_libraries(viewer PRIVATE asg::scenegraph)
asg_examples_deploy_shaders(viewer)
asg_examples_copy_runtime(viewer)

# C5 棋盘格贴图：程序化生成 Array2D<ubvec4> 棋盘格 → Image → create_box 贴图 → 渲染。
# 验证「顶点 → 纹理 → 采样」端到端链路与 UV 方向。渲染后端由 -m 指定（默认 OpenGL）。
add_executable(checker_texture
    checker_texture/main.cpp
)
target_link_libraries(checker_texture PRIVATE asg::scenegraph)
asg_examples_deploy_shaders(checker_texture)
asg_examples_copy_runtime(checker_texture)

# D2 数据桥验证：Options 挂 AssimpReaderWriter 读 .obj，验证「工程 → assimp 链接 →
# 扩展名分派 → 导入」链路。依赖 asg_data_bridge（独立工程，链接 assimp）。
add_executable(data_bridge_demo
    data_bridge_demo/main.cpp
)
target_link_libraries(data_bridge_demo PRIVATE asg::scenegraph ${_asg_db_target})
asg_examples_deploy_shaders(data_bridge_demo)
asg_examples_copy_runtime(data_bridge_demo)
# 拷贝**本仓自带**的测试模型到运行目录，使示例默认 box.obj 可被找到。
add_custom_command(TARGET data_bridge_demo POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/data_bridge_demo/box.obj
        $<TARGET_FILE_DIR:data_bridge_demo>/box.obj
)

# D5 模型查看器：加载真实 obj（带 UV + 贴图），Trackball 控制查看。
# 依赖 asg_data_bridge（assimp 导入 + stb 贴图解码）。
add_executable(model_viewer
    model_viewer/main.cpp
)
target_link_libraries(model_viewer PRIVATE asg::scenegraph ${_asg_db_target})
asg_examples_deploy_shaders(model_viewer)
asg_examples_copy_runtime(model_viewer)
# 拷贝示例模型到运行目录的**子目录**，示例用相对路径读取。
# **V5.2.4 定案（2026-10-08）**：示例侧**弃用 female02**、不再按相对路径向桥仓取资产
# （旧写法 `../asg_data_bridge/resource/model/obj/female02` ⇒ 拆仓即断，也是耦合审计里唯一的豁免项）。
# 默认模型改用**同仓自带**的 `data_bridge_demo/box.obj` ⇒ 示例仓**零跨仓资产依赖**；
# 想看复杂模型：`model_viewer <你的.obj>`（路径由命令行给，见 main.cpp 用法）。
add_custom_command(TARGET model_viewer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
        $<TARGET_FILE_DIR:model_viewer>/model_viewer_demo
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/data_bridge_demo/box.obj
        $<TARGET_FILE_DIR:model_viewer>/model_viewer_demo/box.obj
)
