cmake_minimum_required(VERSION 3.24)

# ---------------------------------------------------------------------------
# asg_scene_graph —— 场景图库（core / maths / nodes / state / io / backend / app / ui）
#
# 本文件**既是独立仓的顶层**，也可被伞仓（asg_engine）以 `add_subdirectory(asg_scene_graph)`
# 纳入 —— 两条路径共用同一份构建定义：
#   · 独立：`cmake -S asg_scene_graph -B build -DDILIGENT_INSTALL_DIR=<...>`
#   · 伞仓：`add_subdirectory(asg_scene_graph)`（伞仓先设好 DILIGENT_INSTALL_DIR）
# ⚠️ 本目录内的 `project()` 会把 `PROJECT_SOURCE_DIR` 指到**本目录**（有意为之）：库内一切路径
#    只依赖自身 ⇒ 将来 `git subtree split` 出去不需要改路径。
# ---------------------------------------------------------------------------
project(asg_scene_graph
        VERSION 0.1.0
        DESCRIPTION "ASG — Agnostic Scene Graph：多后端场景图库（Diligent 后端）"
        LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/utf-8 /W4 /permissive-)
endif()

# 所有运行期产物落同一个 bin/<配置>（asg.dll 与消费它的 exe 同目录 ⇒ Windows 加载期才找得到）。
# ⚠️ 实测教训（V5.1.6）：独立构建时若不设此变量，VS 生成器会把 exe 放到各 target 自己的
#    子目录（tests/Debug/）、把 asg.dll 放到 src/Debug/ ⇒ **两者不同目录** ⇒ 测试一跑就
#    STATUS_DLL_NOT_FOUND（10/10 全失败，且报错里看不出是 DLL 问题）。伞仓原先把这行写在
#    仓根，拆分后必须由库仓自己保证（${CMAKE_BINARY_DIR} 在两种用法下都是**构建根**，
#    故与伞仓取值一致、行为不变）。
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")

# ---------------------------------------------------------------------------
# Diligent Engine install 目录：**显式必填**
#
# 不再提供"相对本仓"的默认值 —— 库仓搬走后没有"相邻目录"可言（roadmap_v5 §4.2 ② 的断裂点）。
# 伞仓以同名 CACHE 变量传入；CI / 使用方须显式 `-DDILIGENT_INSTALL_DIR=<...>`。
#
# ⚠️ 2026-11-09：曾改为 FetchContent 源码化，因 DG 内置 abseil 与 vcpkg 的 `add_library`
# wrapper 冲突（`absl_strings links to itself`）而**回退**，详见根 `CMakeLists.txt` 同处注释。
# ---------------------------------------------------------------------------
if(NOT DILIGENT_INSTALL_DIR)
    message(FATAL_ERROR
        "DILIGENT_INSTALL_DIR 未指定：本库需要 Diligent Engine 的 install 产物（include/ 与 lib/）。\n"
        "  例：cmake -S asg_scene_graph -B build -DDILIGENT_INSTALL_DIR=<...>/DiligentEngine/INSTALL")
endif()
if(NOT EXISTS "${DILIGENT_INSTALL_DIR}")
    message(FATAL_ERROR "DILIGENT_INSTALL_DIR 不存在：${DILIGENT_INSTALL_DIR}")
endif()

# ---------------------------------------------------------------------------
# 选项（与伞仓同名 ⇒ CMake CACHE 变量全局生效；伞仓已声明过的话这里是 no-op）
# ---------------------------------------------------------------------------
option(ASG_BUILD_TESTS "Build unit tests" ON)

# ---------------------------------------------------------------------------
# 外部 glTF 规范校验器（官方 Khronos glTF-Validator；**可选**门禁）
# ---------------------------------------------------------------------------
# 为何要它：`docs/planning/gltf_export_modes.md` §8 验收项 2「**可被第三方读**」是唯一真判据；
# 官方校验器是**独立第三方实现**（Dart AOT 编译的单文件 exe，**零运行时依赖**，Apache-2.0），
# 对 `{Compat,*}`（`asset.version="2.0"` 输出）是权威判据（2.1 档它不认，另议）。
#
# 指定方式（优先级从高到低）：
#   1) `-DASG_GLTF_VALIDATOR=<gltf_validator.exe 路径>`（CI 显式指定，最稳）
#   2) 自动搜索：PATH + 下方 HINTS（同时覆盖"库仓独立"与"被伞仓纳入"两种布局）
#   3) 找不到 ⇒ **不注册**外部校验用例（本地没这工具也能全量跑绿）
# `-DASG_REQUIRE_GLTF_VALIDATOR=ON` ⇒ 找不到时 **configure 直接失败**（CI 用：防静默漏跑）。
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
        # ⚠️ 只看**本仓自己**的工具位（`PROJECT_SOURCE_DIR`）：用 `${CMAKE_SOURCE_DIR}` 去够
        # 伞仓根属**跨仓耦合**（独立仓里它就是库自己 ⇒ 指向错目录），已由 V5.1.1 审计拦下。
        # 伞仓侧的工具位由伞仓自己找一次，并以 `ASG_GLTF_VALIDATOR` CACHE 变量传进来。
        HINTS
            "${PROJECT_SOURCE_DIR}/.tools/gltf_validator"   # 库仓稳定工具位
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
# shader 契约资产（`resources/shaders/`，随库安装到 `share/asg/shaders`）
# ---------------------------------------------------------------------------
# 运行期从 **exe 同目录** shaders/ 读取（见 src/backend/shader_loader.cpp
# resolve_shader_file），也可用 `asg::set_shader_root()` 显式覆盖：改 shader 无需重编 C++
# （原 `ASG_SHADER_PATH` 环境变量已于 v7 `C21` 删除 —— 见 docs/reference/env_variables.md）。
# 源目录经 ASG_SHADER_SOURCE_DIR 暴露（可覆盖）：examples/ 或 asg_verification/ 这类下游只读该变量，
# 拆仓后改由**包**分发（`asg_SHADER_DIR`，见 cmake/asg-config.cmake.in）并覆盖之即可。
if(NOT DEFINED ASG_SHADER_SOURCE_DIR)
    set(ASG_SHADER_SOURCE_DIR "${PROJECT_SOURCE_DIR}/resources/shaders"
        CACHE PATH "shader 契约资产源目录（部署到各 target 运行目录的 shaders/）")
endif()

# 这些文件是**库的契约产物**（ABI 头 + 包装源 + 用户样板），不随 examples 走。
install(DIRECTORY ${PROJECT_SOURCE_DIR}/resources/shaders/
    DESTINATION share/asg/shaders
)

# ---------------------------------------------------------------------------
# 库本体 与 单元测试 / 外部校验门禁
# ---------------------------------------------------------------------------
add_subdirectory(src)

if(ASG_BUILD_TESTS)
    include(CTest) # 定义 BUILD_TESTING（独立构建时需要；伞仓已 include 过则此处为 no-op）
    enable_testing()
    add_subdirectory(tests)
endif()
