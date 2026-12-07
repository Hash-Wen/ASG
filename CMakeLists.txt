cmake_minimum_required(VERSION 3.24)

project(asg_engine
        VERSION 0.1.0
        DESCRIPTION "ASG — Agnostic Scene Graph（asg_scene_graph）+ data bridge + samples，backed by Diligent Engine."
        # C：数据桥的 generic-osgb（OSGB 读取层）内部 `project()` 未声明 LANGUAGES（默认 C+CXX），
        # 子目录里的 `enable_language(C)` 不生效 ⇒ 必须在主 project() 启用 C。
        LANGUAGES C CXX)

# ---------------------------------------------------------------------------
# 全局设置
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 统一源文件为 UTF-8：MSVC 默认按本机代码页解读无 BOM 的源文件，中文会乱码；
# 加 /utf-8 让 MSVC 将源码视为 UTF-8（GCC/Clang 默认即 UTF-8，无需设置）。
if(MSVC)
    # `/utf-8`：源码视为 UTF-8（否则中文注释按本机代码页解读）。
    # `/external:W0`：**外部头（`/external:I`，即 SYSTEM include）的警告全静音** ——
    #   第三方库（Diligent / rapidjson / stb）在 MSVC 的 /W3 下会刷出成百条 C4100/C4244，
    #   把 asg 自身的警告淹没。第三方配 `target_include_directories(... SYSTEM ...)`。
    add_compile_options(/utf-8 /external:W0)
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
option(ASG_BUILD_VERIFICATION "Build asg_verification（第 5 仓：对拍 / 基准 / 排障 / 探针）" ON)
option(ASG_BUILD_TESTS "Build unit tests" ON)
# 只要库本体（省编译时间）＝ 命令行覆盖这两个开关，**不需要额外 preset**：
#     cmake --preset msvc -DASG_BUILD_EXAMPLES=OFF -DASG_BUILD_VERIFICATION=OFF
# 现存 preset 见 `CMakePresets.json`：`msvc`（日常）/ `msvc-full`（含验证仓）。
# 注：数据桥已回归（2026-10-20，负责 .obj via assimp），无条件 `add_subdirectory`（无开关）。

# ---------------------------------------------------------------------------
# Sanitizers（V7.6）：ASAN / UBSAN / TSAN
# ---------------------------------------------------------------------------
# 用法（**必须独立构建目录**：sanitizer 会改编译/链接选项，不能与普通构建混用）：
#   cmake --preset msvc -B .build-asan -DASG_SANITIZE=address \
#         -DASG_BUILD_EXAMPLES=OFF -DASG_BUILD_VERIFICATION=OFF
#   cmake --build .build-asan --config Debug --target asg_tests
#   # ⚠️ 运行前把 ASAN 运行时拷到输出目录（否则 0xC0000135）：
#   #   Copy-Item "$env:VCToolsInstallDir\bin\Hostx64\x64\clang_rt.asan_dynamic-x86_64.dll" .build-asan\bin\Debug\
#   .build-asan/bin/Debug/asg_tests.exe
# 可选值：`address`（ASAN）· `address,undefined`（ASAN+UBSAN）· `thread`（TSAN）。
# ⚠️ **MSVC 只支持 ASAN**（`/fsanitize=address`）；UBSAN / TSAN 需要 clang 工具链。
# ⚠️ Diligent 是**预编译**（未插桩）⇒ sanitizer 覆盖的是 **asg 自身代码**，不覆盖 DG 内部。
set(ASG_SANITIZE "" CACHE STRING "Sanitizers: empty | address | address,undefined | thread")
if(ASG_SANITIZE)
    if(MSVC)
        if(NOT ASG_SANITIZE STREQUAL "address")
            message(FATAL_ERROR "MSVC 仅支持 ASAN（-DASG_SANITIZE=address）；UBSAN/TSAN 请用 clang 工具链")
        endif()
        # ⚠️ 预编译的 DiligentCore.lib / SPIRV-Tools.lib 未插桩 ⇒ 它们的 `annotate_vector` /
        # `annotate_string` 是 0，而 ASAN 默认把 asg 侧设为 1 ⇒ LNK2038 批量不匹配（实测 928 处）。
        # 关掉 asg 侧的 vector/string 注解即可对齐（ASAN 主功能不受影响）。
        add_compile_options(/fsanitize=address /Zi /D_DISABLE_VECTOR_ANNOTATION /D_DISABLE_STRING_ANNOTATION)
        add_link_options(/fsanitize=address)
    else()
        add_compile_options(-fsanitize=${ASG_SANITIZE} -fno-omit-frame-pointer -g)
        add_link_options(-fsanitize=${ASG_SANITIZE})
    endif()
    message(STATUS "Sanitizers enabled: ${ASG_SANITIZE}")
endif()

# ---------------------------------------------------------------------------
# 外部 glTF 校验器与 shader 资产目录：**已随库**（见 asg_scene_graph/CMakeLists.txt）
# ---------------------------------------------------------------------------
# 这两块从伞仓顶层移入库仓：校验用例属于**库自己的判据**（tests 随库），shader 契约资产是
# **库的产物**（随库安装到 share/asg/shaders）。伞仓只负责"把库拉进来"。
# 传参沿用同名 CACHE 变量（`-DASG_GLTF_VALIDATOR=...` / `-DASG_SHADER_SOURCE_DIR=...` 照旧可用）。
# 校验器：库仓只在自己的目录里找 ⇒ 伞仓先在自己的工具位找一次，找到就以 CACHE 变量传下去
#（V5.1.1 审计要求：库侧不得用 ${CMAKE_SOURCE_DIR} 去够伞仓，工具位归属必须各归各）。
if(NOT ASG_GLTF_VALIDATOR)
    find_program(_asg_gltf_validator_local
        NAMES gltf_validator gltf_validator.exe
        HINTS
            "${CMAKE_SOURCE_DIR}/.tools/gltf_validator"
            "${CMAKE_SOURCE_DIR}/.ai_scratch/gltfval"
        NO_CACHE)
    if(_asg_gltf_validator_local)
        set(ASG_GLTF_VALIDATOR "${_asg_gltf_validator_local}" CACHE FILEPATH
            "官方 glTF-Validator 可执行文件（伞仓工具位发现）" FORCE)
    endif()
endif()

# ---------------------------------------------------------------------------
# CTest 开关（必须在**源码根**启用）
# ---------------------------------------------------------------------------
# include(CTest) 定义 BUILD_TESTING 选项，并在其为 ON 时于**本目录**调用 enable_testing()。
# CMake 官方要求 enable_testing() 位于源码根（ctest 期望在构建根找到测试文件）；此前只有
# tests/CMakeLists.txt 调用它，因该目录恰好是最后一个子目录才碰巧可用——而 asg_verification/ 也要注册
# 集成用例（scene_diff），故上提到此处。
#
# ⚠️ **本行之后才允许 add_test**：`BUILD_TESTING` 由 include(CTest) 定义 ⇒ 写在它之前的
# `if(BUILD_TESTING)` 在**首次/干净配置**（缓存里还没有该变量）时判假，用例会**静默不注册**
# 且不报警（V5.1.1 的 `repo_coupling_audit` 就曾如此：冷配置 13 条、再配置 14 条）。
include(CTest)

# ---------------------------------------------------------------------------
# 文档断言：CHANGELOG 篇幅上限（AGENTS.md §9 / decisions.md D84：每步 <= 30 行）
# ---------------------------------------------------------------------------
# 纯文本检查（不依赖任何构建产物）→ 注册在此处，而不是 tests/（Catch2 单测）或 asg_verification/（GPU 集成）。
# 对应 D84 第 3 条「断言优先于叙述」：篇幅上限不再只是文档约定，超标会让 ctest 失败。
if(BUILD_TESTING)
    add_test(NAME doc_changelog_length
             COMMAND ${CMAKE_COMMAND}
                     -DCHANGELOG=${CMAKE_CURRENT_SOURCE_DIR}/CHANGELOG.md
                     -DMAX_STEP_LINES=30
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_changelog.cmake)
    set_tests_properties(doc_changelog_length PROPERTIES LABELS doc TIMEOUT 60)

    # docs 链接「零悬空」（roadmap_v5 V5.4.2）：活文档里的相对 markdown 链接必须指向真实存在的
    # 文件/目录。历史面（archive/、roadmap_v4、CHANGELOG）排除在外 —— 它们记的是当时的结构。
    add_test(NAME doc_links
             COMMAND ${CMAKE_COMMAND}
                     -DREPO_ROOT=${CMAKE_CURRENT_SOURCE_DIR}
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_doc_links.cmake)
    set_tests_properties(doc_links PROPERTIES LABELS doc TIMEOUT 60)

    # docs 代码引用「零悬空」（v7 文档审计）：活文档里的 `file:line` 引用必须指向真实存在、
    # 行号在范围内的文件。已从 293 处整改到 **0**（Tier A 修引用 + Tier B 剥行号 + 归档豁免），
    # 现在是**硬门**：任何新的悬空引用都会让 `-L doc` 红。
    add_test(NAME doc_code_refs
             COMMAND ${CMAKE_COMMAND}
                     -DREPO_ROOT=${CMAKE_CURRENT_SOURCE_DIR}
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_doc_code_refs.cmake)
    set_tests_properties(doc_code_refs PROPERTIES LABELS doc TIMEOUT 120)
endif()

# ---------------------------------------------------------------------------
# V5.1.1 跨仓耦合审计（只读断言）：三个待拆仓的 CMake 文件里不得出现"锚伞仓根"或
# "向上跳出自身仓"的路径 —— 这类耦合在**同一构建树内完全看不出**，只有拆仓/独立构建才炸。
# 注册位置必须在 `include(CTest)` **之后**（理由见上「CTest 开关」的 ⚠️）。
# ---------------------------------------------------------------------------
if(BUILD_TESTING)
    add_test(NAME repo_coupling_audit
             COMMAND ${CMAKE_COMMAND}
                     -DREPO_ROOT=${CMAKE_CURRENT_SOURCE_DIR}
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_coupling.cmake)
    set_tests_properties(repo_coupling_audit PROPERTIES LABELS audit TIMEOUT 60)
endif()

# ---------------------------------------------------------------------------
# 资产入库审计（2026-10-08）：**构建要读的源码树文件必须在 git 里**
# 踩过：`asg_examples/data_bridge_demo/box.obj` 被 `.gitignore` 的 `*.obj` 吞掉、**从未入库** ——
# 本机一切正常（文件就在磁盘上），**干净 clone** 才在 POST_BUILD 拷贝时炸（直接威胁 V5.5.3 陌生人判据）。
# 注册位置同样必须在 `include(CTest)` 之后（理由见上「CTest 开关」的 ⚠️）。
# ---------------------------------------------------------------------------
if(BUILD_TESTING)
    add_test(NAME asset_tracking_audit
             COMMAND ${CMAKE_COMMAND}
                     -DREPO_ROOT=${CMAKE_CURRENT_SOURCE_DIR}
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_assets_tracked.cmake)
    set_tests_properties(asset_tracking_audit PROPERTIES LABELS audit TIMEOUT 60)
endif()

# ---------------------------------------------------------------------------
# Diligent Engine 来源（与库仓同名选项；伞仓需先声明才能给默认值）
#
#   auto    （默认）—— 给了 `-DDILIGENT_INSTALL_DIR=<path>` 就用预编译 install 产物；
#                      没给就 FetchContent 拉 `Hash-Wen/DiligentCore`（我们的 fork）源码构建。
#   source          —— 强制源码构建（CI 用：不受宿主机器上残留 `-D` 的影响）。
#   install         —— 强制消费 install 产物（未给路径 ⇒ 明确 FATAL）。
#
# **不读环境变量**（2026-12-07 决定）：机器相关路径写进 `CMakeUserPresets.json`
# （已 gitignore）或用 `-D` 传。也不内置"仓根相邻布局"默认值 —— 那是个人机器专属路径，
# 会让别人的机器也去猜一个不存在的目录。
#
# ⚠️ 2026-11-09 曾尝试源码化并**回退**：DG 的 `ThirdParty/CMakeLists.txt` **无条件**
#    `add_subdirectory(abseil-cpp)`，与 vcpkg 重定义的 `add_library` 冲突
#    （`Target "absl_strings" links to itself`）。
#    **2026-12-03 已解决**：fork 了 DiligentCore，把那行包进 `if(DILIGENT_BUILD_TESTS)`
#    （abseil 只被 googletest 使用，`Graphics/` 下 0 处引用）。详见 fork 的 `ASG_FORK_NOTES.md`
#    与 `docs/decisions/backlog.md` 2026-12-03 条。
# ---------------------------------------------------------------------------
set(ASG_DILIGENT_MODE "auto" CACHE STRING
    "Diligent 来源：auto（有路径用 install，否则源码）| source | install")
set_property(CACHE ASG_DILIGENT_MODE PROPERTY STRINGS auto source install)
set(DILIGENT_INSTALL_DIR "" CACHE PATH
    "Diligent install 产物目录（含 include/DiligentCore 与 lib/DiligentCore 与 bin/DiligentCore）；留空 ⇒ 源码构建")

# `auto` 的解析结果放普通变量 `_asg_dg_mode`：库仓与验证仓都读它（目录作用域会传下去），
# 而 `ASG_DILIGENT_MODE` 本体保持用户选的值（避免下次 configure 被"固化"成某一种）。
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

if(_asg_dg_mode STREQUAL "install" AND NOT EXISTS "${DILIGENT_INSTALL_DIR}")
    message(FATAL_ERROR
        "DILIGENT_INSTALL_DIR 无效：'${DILIGENT_INSTALL_DIR}'\n"
        "  · 给出真实路径：-DDILIGENT_INSTALL_DIR=<...>/DiligentEngine/INSTALL\n"
        "  · 或者不传它（auto 模式会自动走 FetchContent 源码构建）")
endif()
message(STATUS "================ Diligent 来源：${_asg_dg_mode} ================")

# ---------------------------------------------------------------------------
# 场景图库（库仓自带顶层 CMakeLists：独立可 configure/build/install，见 asg_scene_graph/）
# 它自带：Diligent 必填校验 / glTF 校验器发现 / shader 资产安装 / 单元测试与外部门禁注册。
# ---------------------------------------------------------------------------
add_subdirectory(asg_scene_graph)

# ---------------------------------------------------------------------------
# 数据桥**占位仓**（v6「桥出局」，2026-10-12）。
#
# 原数据桥 = assimp 模型导入（obj/gltf/glb/fbx…）+ stb 图片读写；曾支撑 scene_diff /
# model_viewer / data_bridge_demo。现**整体摘除**，本目录只留占位（**不产出任何 target**）：
#   · 模型加载 → 库内原生 `GltfReaderWriter`（glTF 强绑定）；
#   · HDR 读入 / PNG 落盘 → 库内 `asg::read_hdr` / `asg::write_png`（`io/image_file.h`，C64 迁入）；
#   · 依赖它的目标：`data_bridge_demo` 已删；`scene_diff` / `model_viewer` 已改为只吃 glTF。
# 保留本目录 = 保留仓的位置与将来重构的落点（何时重启见 `docs/decisions/backlog.md`）。
# ---------------------------------------------------------------------------
add_subdirectory(asg_data_bridge)

# ---------------------------------------------------------------------------
# 共享 CMake 函数：**已于 V5.3 撤销**（伞仓级胶水不再需要）
# ---------------------------------------------------------------------------
# 原 `asg_deploy_shaders()` 已删除：`asg_examples/` 与 `asg_verification/` **各自自带**等价函数
# （`asg_examples_deploy_shaders()` / `asg_verification_deploy_shaders()`），按 **V5.0.3** 定案形态
# （"模板内给等价 add_custom_command 片段"，样板见 `cmake/consumer_template/`）实现 ⇒ 拆仓后不依赖伞仓。
# shader 源目录仍由**库仓**设定（`ASG_SHADER_SOURCE_DIR`，见 asg_scene_graph/CMakeLists.txt）；
# 各仓优先用它（总集 / 源码树），其次用包暴露的 `asg_SHADER_DIR`（独立构建）。

# ---------------------------------------------------------------------------
# 示例程序（面向使用方演示 API 用法）
# ---------------------------------------------------------------------------
if(ASG_BUILD_EXAMPLES)
    add_subdirectory(asg_examples)
endif()

# ---------------------------------------------------------------------------
# 质量保障资产（**第 5 仓 `asg_verification`**，D96：对拍 / 基准 / 排障 / 探针 + gpu 门禁注册；
# 归属与跑法见 asg_verification/README.md）。该仓自带顶层 project + presets + vcpkg.json，
# 亦可独立构建（见 roadmap_v5 §4.3 V5.6）。
# ---------------------------------------------------------------------------
if(ASG_BUILD_VERIFICATION)
    add_subdirectory(asg_verification)
endif()

# ---------------------------------------------------------------------------
# 单元测试 / 外部校验门禁：**库仓自注册**（见 asg_scene_graph/CMakeLists.txt）
# ---------------------------------------------------------------------------
# 为什么上移：测试与门禁是**库自己的判据**，随库走（拆仓后仍需在库仓内可跑）。
# 伞仓的 `ctest` 依旧能跑到它们（同一个构建根下的 CTest 注册表）。
