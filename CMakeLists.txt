cmake_minimum_required(VERSION 3.24)

project(asg_engine
        VERSION 0.1.0
        DESCRIPTION "asg — Agnostic Scene Graph（asg_scene_graph）+ data bridge + samples，backed by Diligent Engine."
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
# 若不统一，asg.dll 在 src/Debug/、示例 exe 在 examples/Debug/，运行时互相找不到。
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
option(ASG_BUILD_EXAMPLES "Build example applications" ON)
option(ASG_BUILD_TOOLS "Build verification/benchmark tools (scene_diff/mt_stress/...)" ON)
option(ASG_BUILD_TESTS "Build unit tests" ON)
option(ASG_BUILD_DATA_BRIDGE "Build asg_data_bridge (external data bridge, depends on assimp)" ON)

# ---------------------------------------------------------------------------
# 外部 glTF 规范校验器（官方 Khronos glTF-Validator；**可选**门禁）
# ---------------------------------------------------------------------------
# 为何要它：`docs/planning/gltf_export_modes.md` §8 验收项 2「**可被第三方读**」是唯一真判据；
# 官方校验器是**独立第三方实现**（Dart AOT 编译的单文件 exe，**零运行时依赖**，Apache-2.0），
# 对 `{Compat,*}`（`asset.version="2.0"` 输出）是权威判据（2.1 档它不认，另议）。
#
# 指定方式（优先级从高到低）：
#   1) `-DASG_GLTF_VALIDATOR=<gltf_validator.exe 路径>`（CI 显式指定，最稳）
#   2) 自动搜索：PATH + 下方 HINTS
#   3) 找不到 ⇒ **不注册**外部校验用例（本地没这工具也能全量跑绿）
# `-DASG_REQUIRE_GLTF_VALIDATOR=ON` ⇒ 找不到时 **configure 直接失败**（CI 用：防静默漏跑）。
#
# 下载（官方 Releases；实测 2.0.0-dev.3.10，win64.zip 内即 gltf_validator.exe）：
#   https://github.com/KhronosGroup/glTF-Validator/releases/download/2.0.0-dev.3.10/gltf_validator-2.0.0-dev.3.10-win64.zip
set(ASG_GLTF_VALIDATOR "" CACHE FILEPATH
    "官方 glTF-Validator 可执行文件（空 = 自动搜索；只影响外部校验用例是否注册）")
option(ASG_REQUIRE_GLTF_VALIDATOR "找不到 glTF-Validator 时 configure 报错（CI 用）" OFF)

# 缓存值失效（文件被删/移动）⇒ 当作未指定并重新搜索，而不是让整个构建卡住
if(ASG_GLTF_VALIDATOR AND NOT EXISTS "${ASG_GLTF_VALIDATOR}")
    message(STATUS "ASG_GLTF_VALIDATOR 指向的文件不存在，改为自动搜索：${ASG_GLTF_VALIDATOR}")
    set(ASG_GLTF_VALIDATOR "" CACHE FILEPATH
        "官方 glTF-Validator 可执行文件（空 = 自动搜索）" FORCE)
endif()
if(NOT ASG_GLTF_VALIDATOR)
    # NO_CACHE：每次 configure 重新搜索（否则删除工具后仍命中旧缓存结果）
    find_program(_asg_gltf_validator
        NAMES gltf_validator gltf_validator.exe
        HINTS
            "${PROJECT_SOURCE_DIR}/.tools/gltf_validator"   # 约定的稳定工具位（随仓库忽略）
            "${PROJECT_SOURCE_DIR}/.ai_scratch/gltfval"     # 临时下载位（见 .gitignore）
        NO_CACHE
        DOC "官方 glTF-Validator 可执行文件")
    if(_asg_gltf_validator)
        set(ASG_GLTF_VALIDATOR "${_asg_gltf_validator}" CACHE FILEPATH
            "官方 glTF-Validator 可执行文件（空 = 自动搜索）" FORCE)
    endif()
endif()

if(ASG_GLTF_VALIDATOR)
    message(STATUS "glTF-Validator: ${ASG_GLTF_VALIDATOR} ⇒ 注册外部校验用例 gltf_external_validate")
elseif(ASG_REQUIRE_GLTF_VALIDATOR)
    message(FATAL_ERROR
        "ASG_REQUIRE_GLTF_VALIDATOR=ON 但未找到 gltf_validator；"
        "请用 -DASG_GLTF_VALIDATOR=<路径> 指定（下载见 cmake/validate_gltf.cmake 注释）")
else()
    message(STATUS "glTF-Validator: 未找到 ⇒ 跳过外部校验用例（-DASG_GLTF_VALIDATOR=<路径> 可指定）")
endif()

# ---------------------------------------------------------------------------
# CTest 开关（必须在**源码根**启用）
# ---------------------------------------------------------------------------
# include(CTest) 定义 BUILD_TESTING 选项，并在其为 ON 时于**本目录**调用 enable_testing()。
# CMake 官方要求 enable_testing() 位于源码根（ctest 期望在构建根找到测试文件）；此前只有
# tests/CMakeLists.txt 调用它，因该目录恰好是最后一个子目录才碰巧可用——而 tools/ 也要注册
# 集成用例（scene_diff），故上提到此处。
include(CTest)

# ---------------------------------------------------------------------------
# 文档断言：CHANGELOG 篇幅上限（AGENTS.md §9 / decisions.md D84：每步 <= 30 行）
# ---------------------------------------------------------------------------
# 纯文本检查（不依赖任何构建产物）→ 注册在此处，而不是 tests/（Catch2 单测）或 tools/（GPU 集成）。
# 对应 D84 第 3 条「断言优先于叙述」：篇幅上限不再只是文档约定，超标会让 ctest 失败。
if(BUILD_TESTING)
    add_test(NAME doc_changelog_length
             COMMAND ${CMAKE_COMMAND}
                     -DCHANGELOG=${CMAKE_CURRENT_SOURCE_DIR}/CHANGELOG.md
                     -DMAX_STEP_LINES=30
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_changelog.cmake)
    set_tests_properties(doc_changelog_length PROPERTIES LABELS doc TIMEOUT 60)
endif()

# ---------------------------------------------------------------------------
# 核心库（单库 + 功能域划分：core / maths / nodes / io / backend）
# ---------------------------------------------------------------------------
add_subdirectory(asg_scene_graph/src)

# ---------------------------------------------------------------------------
# 数据桥（外部模型/图片 → asg 纯数据，依赖 assimp）。
# 在 examples 之前添加，使 examples 里依赖 asg_data_bridge 的示例可引用其 target。
# ---------------------------------------------------------------------------
if(ASG_BUILD_DATA_BRIDGE)
    add_subdirectory(asg_data_bridge)
endif()

# ---------------------------------------------------------------------------
# 共享 CMake 函数（examples/ 与 tools/ 共用）
# ---------------------------------------------------------------------------
# E.2 shader 外置：把 shader 契约资产拷到 target 运行目录 shaders/。运行期从
# **exe 同目录** shaders/ 读取（见 src/backend/scene_pipeline.cpp resolve_shader_file），
# 也可用环境变量 ASG_SHADER_PATH 覆盖：改 shader 文件无需重编 C++，重跑 exe 即生效。
# 源目录经 ASG_SHADER_SOURCE_DIR 暴露（可覆盖）：将来 examples/ 或 tools/ 迁出为独立
# 工程时，改由 asg 库分发（share/asg/shaders）并覆盖此变量即可，无需改下游 CMake。
if(NOT DEFINED ASG_SHADER_SOURCE_DIR)
    set(ASG_SHADER_SOURCE_DIR "${PROJECT_SOURCE_DIR}/asg_scene_graph/resources/shaders"
        CACHE PATH "shader 契约资产源目录（部署到各 target 运行目录的 shaders/）")
endif()

function(pls_deploy_shaders target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${ASG_SHADER_SOURCE_DIR}
            $<TARGET_FILE_DIR:${target}>/shaders
    )
endfunction()

# shader 契约资产随库安装（share/asg/shaders），供外部工程经 find_package(asg) 的
# asg_SHADER_DIR 消费（见 cmake/asg-config.cmake.in）。这些文件是**库的契约产物**
# （ABI 头 + PLS 包装源 + 用户样板），不随 examples 走。
install(DIRECTORY ${PROJECT_SOURCE_DIR}/asg_scene_graph/resources/shaders/
    DESTINATION share/asg/shaders
)

# ---------------------------------------------------------------------------
# 示例程序（面向使用方演示 API 用法）
# ---------------------------------------------------------------------------
if(ASG_BUILD_EXAMPLES)
    add_subdirectory(asg_examples)
endif()

# ---------------------------------------------------------------------------
# 验证 / 基准 / 排障工具（项目自身的质量保障资产；归属边界见 tools/CMakeLists.txt）
# ---------------------------------------------------------------------------
if(ASG_BUILD_TOOLS)
    add_subdirectory(tools)
endif()

# ---------------------------------------------------------------------------
# 单元测试
# ---------------------------------------------------------------------------
if(ASG_BUILD_TESTS)
    enable_testing()
    add_subdirectory(asg_scene_graph/tests)
endif()
