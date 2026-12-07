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
        # ⚠️ 必须带 `C`：`ASG_DILIGENT_MODE=source` 时，DG 的 `Diligent-BuildSettings` 等 target 会
        #    传播 **C 语言**的编译特性（`c_std_*`），而本工程没有 C 源文件。若不声明 C，generate 阶段
        #    会报 `No known features for C compiler "" version .`（2026-12-03 实测）。
        #    `install` 模式不受影响（不引入 DG 的 target）。
        LANGUAGES C CXX)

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
# Diligent Engine 来源（`ASG_DILIGENT_MODE`）
#
#   auto    （默认）—— 给了 `-DDILIGENT_INSTALL_DIR=<path>` 就用预编译 install 产物，
#                      否则 FetchContent 我们的 fork（`Hash-Wen/DiligentCore`）。
#                      本地有 install 树 ⇒ 快；陌生人 / CI 没给 ⇒ clone 即构建。
#   source          —— 强制源码构建（CI 用）。
#   install         —— 强制消费 install 产物（未给路径 ⇒ FATAL）。
#
# **不读环境变量**：机器相关路径只经 `-D` 或 `CMakeUserPresets.json`（已 gitignore）传入。
#
# ⚠️ **为什么必须用 fork**（v9 阶段 1，2026-12-03 定）：
#    DG 的 `ThirdParty/CMakeLists.txt` **无条件**执行 `add_subdirectory(abseil-cpp EXCLUDE_FROM_ALL)`，
#    而 abseil 的 `absl_cc_library` 走 vcpkg toolchain 重定义的 `add_library`（`vcpkg.cmake:684`）
#    ⇒ generate 阶段硬失败：`Target "absl_strings" links to itself`。
#    而且 abseil **只被 googletest 使用**（`Graphics/` 下 0 处 `absl::`）⇒ fork 把它包进
#    `if(DILIGENT_BUILD_TESTS)` 即可彻底解决。上游截至 2026-12-01（`46f44a3`）**仍未修**
#    （对照：同文件的 `dawn` 有 `if(WEBGPU_SUPPORTED)`，abseil 是漏了）。
#    详见 fork 仓库的 `ASG_FORK_NOTES.md`。
# ---------------------------------------------------------------------------
set(ASG_DILIGENT_MODE "auto" CACHE STRING
    "Diligent 来源：auto（有路径用 install，否则源码）| source | install")
set_property(CACHE ASG_DILIGENT_MODE PROPERTY STRINGS auto source install)
set(DILIGENT_INSTALL_DIR "" CACHE PATH
    "Diligent install 产物目录（含 include/DiligentCore / lib/DiligentCore / bin/DiligentCore）；留空 ⇒ 源码构建")
set(ASG_DILIGENT_GIT_TAG "asg-v1.0" CACHE STRING
    "FetchContent 用的 fork tag / commit（改动 fork 后须同步升这里）")

# `auto` 的解析结果放普通变量 `_asg_dg_mode`（子目录作用域可见），
# `ASG_DILIGENT_MODE` 本体保持用户选的值，避免下次 configure 被"固化"。
# 伞仓已经解析过一次并可能传入 `_asg_dg_mode` ⇒ 这里只在未定义时自己解析。
if(NOT DEFINED _asg_dg_mode)
    if(ASG_DILIGENT_MODE STREQUAL "auto")
        if(DILIGENT_INSTALL_DIR)
            set(_asg_dg_mode install)
        else()
            set(_asg_dg_mode source)
        endif()
    elseif(ASG_DILIGENT_MODE STREQUAL "source" OR ASG_DILIGENT_MODE STREQUAL "install")
        set(_asg_dg_mode "${ASG_DILIGENT_MODE}")
    else()
        message(FATAL_ERROR "ASG_DILIGENT_MODE 只能是 auto / source / install（当前：'${ASG_DILIGENT_MODE}'）")
    endif()
endif()

# ⚠️ 迁移期最常见的困惑（2026-12-07 实测踩到）：老 `.build/CMakeCache.txt` 里留着
#    `ASG_DILIGENT_MODE=source`（改默认值之前的旧值），而 cache 变量**不会**被新默认值覆盖
#    ⇒ 即便你给了 `DILIGENT_INSTALL_DIR`，也会被无视、继续拉 10+ GB 源码。这里明说。
if(ASG_DILIGENT_MODE STREQUAL "source" AND DILIGENT_INSTALL_DIR)
    message(WARNING
        "ASG_DILIGENT_MODE=source 是**显式强制**源码构建 ⇒ 忽略 DILIGENT_INSTALL_DIR（${DILIGENT_INSTALL_DIR}）。\n"
        "  想用这份 install 产物：把 cache 里的 ASG_DILIGENT_MODE 改回 auto（或删掉该缓存项后重新 configure）：\n"
        "    cmake --preset <你的 preset> --fresh")
endif()
# WebGPU 会拉 Dawn，而 Dawn 的 third_party submodule 有 10+ GB（angle / catapult / android_sdk /
# libdrm / libunwind / litert-lm …，全是 Android / Chrome 用）。
#
# **默认 ON**：四端（D3D12 / VK / GL / WebGPU）是本项目的核心承诺，默认就该是完整的。
# 代价是首次 configure 要拉 10+ GB / 约 15~25 分钟（之后有缓存）。
# 只关心三端、想省时间/流量时显式关掉：`-DASG_DILIGENT_WEBGPU=OFF`（此时 `-m webgpu` 会明确报错）。
option(ASG_DILIGENT_WEBGPU "FetchContent 模式下启用 WebGPU 后端（会拉 10+ GB 的 Dawn submodules）" ON)

if(_asg_dg_mode STREQUAL "source")
    # 实测要点（2026-12-03 最小验证，见 `.ai_scratch/cmake_probe/`）：
    #   · DILIGENT_NO_SUPER_RESOLUTION 必须 ON —— 否则 MSVC 19.43 上 `ATL::CComPtr` 模板推导报错；
    #   · WebGPU 的真开关是 `DILIGENT_NO_WEBGPU`（默认 **ON**）；`WEBGPU_SUPPORTED` 是
    #     `CACHE INTERNAL`，外部设了会被 DG 覆盖（踩过）。
    set(DILIGENT_BUILD_TESTS   OFF CACHE BOOL "" FORCE)
    set(DILIGENT_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
    set(DILIGENT_NO_SUPER_RESOLUTION ON CACHE BOOL "" FORCE)
    set(DILIGENT_NO_ARCHIVER   ON  CACHE BOOL "" FORCE)
    set(DILIGENT_NO_METAL      ON  CACHE BOOL "" FORCE)
    if(ASG_DILIGENT_WEBGPU)
        set(DILIGENT_NO_WEBGPU OFF CACHE BOOL "" FORCE)
    else()
        set(DILIGENT_NO_WEBGPU ON  CACHE BOOL "" FORCE)
    endif()

    include(FetchContent)
    FetchContent_Declare(DiligentCore
        GIT_REPOSITORY https://github.com/Hash-Wen/DiligentCore.git
        GIT_TAG        ${ASG_DILIGENT_GIT_TAG}
        GIT_SHALLOW    TRUE
        GIT_SUBMODULES_RECURSE TRUE)   # DG 的 ThirdParty 全是 submodule
    FetchContent_MakeAvailable(DiligentCore)
    message(STATUS "Diligent: source 模式（fork ${ASG_DILIGENT_GIT_TAG}，WebGPU=${ASG_DILIGENT_WEBGPU}）")
    # 上抛给伞仓：验证仓里那些**直链 DG**的探针需要 DG 头文件的根目录（DG 的 target 只传播子路径）。
    # 用 PARENT_SCOPE 而不是 cache，避免把源码树绝对路径写进 CMakeCache。
    set(ASG_DILIGENT_SOURCE_DIR "${diligentcore_SOURCE_DIR}" PARENT_SCOPE)
elseif(_asg_dg_mode STREQUAL "install")
    if(NOT EXISTS "${DILIGENT_INSTALL_DIR}")
        message(FATAL_ERROR
            "来源解析为 install，但 DILIGENT_INSTALL_DIR 无效：'${DILIGENT_INSTALL_DIR}'\n"
            "  · 给出真实路径：-DDILIGENT_INSTALL_DIR=<...>/DiligentEngine/INSTALL\n"
            "  · 或者用 auto（不传该变量）：CMake 会自己拉 fork 源码构建")
    endif()
    message(STATUS "Diligent: install 模式（${DILIGENT_INSTALL_DIR}）")
    set(ASG_DILIGENT_SOURCE_DIR "" PARENT_SCOPE)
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
