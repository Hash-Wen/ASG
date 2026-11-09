cmake_minimum_required(VERSION 3.24)

# ---------------------------------------------------------------------------
# asg_examples —— 面向使用方的**演示**仓（对齐 VSG 的 `vsgExamples`）
#
# 定位：**教学 / 演示**——每个示例展示 asg 的一类用法。项目自身的**质量保障资产**
# （对拍回归 / 基准 / 排障 / 探针）不在此列，见 `../asg_verification/`。
#
# ⚠️ 本文件**既是独立仓的顶层**，也可被总集以 `add_subdirectory(asg_examples)` 纳入：
#   · 独立：`cmake -S asg_examples -B build`（自带 `vcpkg.json` / `CMakePresets.json`）；
#     `asg` 经 **find_package** 从**安装产物**取（先构建 + 安装库仓，或用 `CMAKE_PREFIX_PATH` 指过去）；
#     shader 与运行期 DLL 都要**部署到 exe 同目录**。
#   · 总集：`asg::scenegraph` 已由库仓 `add_subdirectory` 定义 ⇒ 直接复用，
#     **不做** find_package（所有产物同在 `bin/<配置>/`，无需拷 DLL）。
#   两条路径共用同一份定义；本文件路径一律锚 `CMAKE_CURRENT_SOURCE_DIR`（= 本目录）。
#
# 接入形态照 `cmake/consumer_template/`（V5.0.3 定案："模板内给等价 add_custom_command 片段"）
# 与 `asg_verification/`（V5.6 已落地的那套双形态）。
# ---------------------------------------------------------------------------
project(asg_examples
        VERSION 0.1.0
        DESCRIPTION "ASG 示例：面向使用方的演示（viewer / checker_texture / model_viewer）"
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
# 数据桥已整体摘除（v6「桥出局」，2026-10-12）：`asg_data_bridge/` 只剩占位仓、不再产出任何 target。
# `model_viewer` 支持 `.gltf/.glb`（库内原生读器）+ `.obj`（桥，assimp）。

# ---------------------------------------------------------------------------
# shader 契约资产部署：`asg_deploy_shaders()` 的**等价物**（伞仓那个函数本目录拿不到）。
# 目录来源优先级：源码树（总集 / 五仓并列检出）→ 包暴露（独立构建，V5.0.3 形态）。
# 运行期从 **exe 同目录** `shaders/` 读取（也可用 `asg::set_shader_root()` 显式覆盖；
# 原 `ASG_SHADER_PATH` 环境变量已于 v7 `C21` 删除）。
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

# v8 B.3：LOD 演示（近高细分 / 远低细分，滚轮缩放观察切换）。
add_executable(lod_viewer
    lod_viewer/main.cpp
)
target_link_libraries(lod_viewer PRIVATE asg::scenegraph)
asg_examples_deploy_shaders(lod_viewer)
asg_examples_copy_runtime(lod_viewer)

# v8 B.3：OSGB 探针（读 .osgb 打印类名统计，验证 generic-osgb 能读）。
add_executable(osgb_probe
    osgb_probe/main.cpp
    osgb_probe/crash_dump.cpp
)
target_link_libraries(osgb_probe PRIVATE asg::scenegraph asg_data_bridge)
if(WIN32)
    # 崩溃转储（MiniDumpWriteDump）。
    target_link_libraries(osgb_probe PRIVATE dbghelp)
endif()
asg_examples_deploy_shaders(osgb_probe)
asg_examples_copy_runtime(osgb_probe)

# C5 棋盘格贴图：程序化生成 Array2D<ubvec4> 棋盘格 → Image → create_box 贴图 → 渲染。
# 验证「顶点 → 纹理 → 采样」端到端链路与 UV 方向。渲染后端由 -m 指定（默认 OpenGL）。
add_executable(checker_texture
    checker_texture/main.cpp
)
target_link_libraries(checker_texture PRIVATE asg::scenegraph)
asg_examples_deploy_shaders(checker_texture)
asg_examples_copy_runtime(checker_texture)

# v6 `V6.5` 之后：百万~千万级实例化演示（`asg::InstancingNode` 一次提交画 N 实例）。
# 程序化立方体场：逐实例 大小/位置/颜色 各异（颜色 = 现代三端；GL 因 16 属性顶格降级为单色）。
# 标题栏实时 FPS（Viewer 内建）；支持 -m / --instances / --threads / --env / --msaa。
add_executable(instancing
    instancing/main.cpp
)
target_link_libraries(instancing PRIVATE asg::scenegraph)
asg_examples_deploy_shaders(instancing)
asg_examples_copy_runtime(instancing)

# D5 模型查看器：加载 glTF 模型（带 UV + 贴图 + 法线），Trackball 控制查看。
# **只吃 glTF**（库内原生 `GltfReaderWriter`）—— 桥出局后不再有 assimp 多格式路径。
add_executable(model_viewer
    model_viewer/main.cpp
)
# v7 `C25`：非 glTF 格式（`.obj`）走**数据桥**（assimp，独立动态库）⇒ 示例显式链接它。
target_link_libraries(model_viewer PRIVATE asg::scenegraph asg_data_bridge)
asg_examples_deploy_shaders(model_viewer)
asg_examples_copy_runtime(model_viewer)
# 拷贝示例模型到运行目录的**子目录**，示例用相对路径读取。
# **V5.2.4 定案（2026-10-08）**：示例仓零跨仓资产依赖 ⇒ 默认模型用**同仓自带**的
# `model_viewer/assets/box.gltf`（由 `.ai_scratch/gen_box_gltf.ps1` 程序化生成：24 顶点立方体
# + 面法线 + 内嵌棋盘格贴图；官方 glTF 校验器 0 error）。要改它请改脚本重新生成。
# 想看别的模型：`model_viewer <你的.gltf>`（路径由命令行给，见 main.cpp 用法）。
add_custom_command(TARGET model_viewer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
        $<TARGET_FILE_DIR:model_viewer>/model_viewer_demo
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/model_viewer/assets/box.gltf
        $<TARGET_FILE_DIR:model_viewer>/model_viewer_demo/box.gltf
)
