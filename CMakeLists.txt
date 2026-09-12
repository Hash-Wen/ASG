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
option(PLS_BUILD_TOOLS "Build verification/benchmark tools (scene_diff/mt_stress/...)" ON)
option(PLS_BUILD_TESTS "Build unit tests" ON)
option(PLS_BUILD_DATA_BRIDGE "Build pls_data_bridge (external data bridge, depends on assimp)" ON)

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
add_subdirectory(src)

# ---------------------------------------------------------------------------
# 数据桥（外部模型/图片 → pls 纯数据，依赖 assimp）。
# 在 examples 之前添加，使 examples 里依赖 pls_data_bridge 的示例可引用其 target。
# ---------------------------------------------------------------------------
if(PLS_BUILD_DATA_BRIDGE)
    add_subdirectory(pls_data_bridge)
endif()

# ---------------------------------------------------------------------------
# 共享 CMake 函数（examples/ 与 tools/ 共用）
# ---------------------------------------------------------------------------
# E.2 shader 外置：把 shader 契约资产拷到 target 运行目录 shaders/。运行期从
# **exe 同目录** shaders/ 读取（见 src/backend/scene_pipeline.cpp resolve_shader_file），
# 也可用环境变量 PLS_SHADER_PATH 覆盖：改 shader 文件无需重编 C++，重跑 exe 即生效。
# 源目录经 PLS_SHADER_SOURCE_DIR 暴露（可覆盖）：将来 examples/ 或 tools/ 迁出为独立
# 工程时，改由 pls 库分发（share/pls/shaders）并覆盖此变量即可，无需改下游 CMake。
if(NOT DEFINED PLS_SHADER_SOURCE_DIR)
    set(PLS_SHADER_SOURCE_DIR "${PROJECT_SOURCE_DIR}/resources/shaders"
        CACHE PATH "shader 契约资产源目录（部署到各 target 运行目录的 shaders/）")
endif()

function(pls_deploy_shaders target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${PLS_SHADER_SOURCE_DIR}
            $<TARGET_FILE_DIR:${target}>/shaders
    )
endfunction()

# shader 契约资产随库安装（share/pls/shaders），供外部工程经 find_package(pls) 的
# pls_SHADER_DIR 消费（见 cmake/pls-config.cmake.in）。这些文件是**库的契约产物**
# （ABI 头 + PLS 包装源 + 用户样板），不随 examples 走。
install(DIRECTORY ${PROJECT_SOURCE_DIR}/resources/shaders/
    DESTINATION share/pls/shaders
)

# ---------------------------------------------------------------------------
# 示例程序（面向使用方演示 API 用法）
# ---------------------------------------------------------------------------
if(PLS_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# ---------------------------------------------------------------------------
# 验证 / 基准 / 排障工具（项目自身的质量保障资产；归属边界见 tools/CMakeLists.txt）
# ---------------------------------------------------------------------------
if(PLS_BUILD_TOOLS)
    add_subdirectory(tools)
endif()

# ---------------------------------------------------------------------------
# 单元测试
# ---------------------------------------------------------------------------
if(PLS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
