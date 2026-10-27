# ---------------------------------------------------------------------------
# check_doc_code_refs.cmake —— 文档里的 `文件:行号` 引用「零悬空」断言（v7 文档审计 P0）
# ---------------------------------------------------------------------------
# 判据：活文档里形如 `xxx.cpp:123` / `foo.h:9` / `bar.hlsl:42` 的代码引用，其
# 目标文件必须**存在**、行号必须在**当前文件行数之内**。
#
# 为什么需要它：`check_doc_links.cmake` 只查 markdown 链接，不查代码引用。而代码引用
# 会随两种事失效：① 行号漂移（改 shader/pipeline 天天发生）；② 文件拆分/改名
#（`gltf.cpp` 拆成 4 个文件后，所有 `gltf.cpp:575` 全部悬空）。这两类失效会让
# 「文档里说的代码位置」变成误导 —— 而此前没有任何机器拦得住。
#
# 扫描范围：`docs/**/*.md`，排除 `docs/planning/archive/**` 与 `docs/planning/roadmap_v4.md`
#（历史快照，链接/引用随搬迁失效是预期，不是错误 —— 与 check_doc_links 同口径）。
#
# 解析口径：引用里的**文件名**（忽略目录前缀）只要能匹配到仓库里的**唯一/任一**同名源文件
# 即按它核验行号。理由：文档里的路径前缀经常是"拆文件前"的旧前缀（如 `gltf.cpp` 已变
# `gltf_builder_*.cpp`），强制全路径匹配会把"只是改了名"的引用误报成"文件没了"。
#
# 用法：
#   cmake -DREPO_ROOT=<root> -P cmake/check_doc_code_refs.cmake            # 硬门（悬空即 FATAL）
#   cmake -DREPO_ROOT=<root> -DALLOW_FAIL=1 -P cmake/check_doc_code_refs.cmake  # 只报告，退出 0
#                                                                              # （整改期用它当"基线跟踪器"）
# ---------------------------------------------------------------------------

cmake_minimum_required(VERSION 3.16)
cmake_policy(SET CMP0007 NEW)

if(NOT DEFINED REPO_ROOT)
    message(FATAL_ERROR "check_doc_code_refs: 缺少 -DREPO_ROOT=<repo root>")
endif()
get_filename_component(REPO_ROOT "${REPO_ROOT}" ABSOLUTE)

# ---- 预建"源文件"全集（引擎代码；文档引用不会指向 .build/vcpkg/.git）----
set(_srcs "")
file(GLOB_RECURSE _srcs
    "${REPO_ROOT}/asg_scene_graph/src/*.cpp"
    "${REPO_ROOT}/asg_scene_graph/src/*.h"
    "${REPO_ROOT}/asg_scene_graph/src/*.hpp"
    "${REPO_ROOT}/asg_scene_graph/include/*.h"
    "${REPO_ROOT}/asg_scene_graph/include/*.hpp"
    "${REPO_ROOT}/asg_scene_graph/resources/*.hlsl"
    "${REPO_ROOT}/asg_scene_graph/resources/*.hlsli"
    "${REPO_ROOT}/asg_verification/*.cpp"
    "${REPO_ROOT}/asg_verification/*.h"
    "${REPO_ROOT}/asg_examples/*.cpp"
    "${REPO_ROOT}/asg_data_bridge/src/*.cpp"
    "${REPO_ROOT}/asg_data_bridge/include/*.h"
    "${REPO_ROOT}/cmake/*.cmake")
# 外部依赖树（可选，存在才纳入）：文档里有少量指向 DG / VSG 内部的引用（排障笔记），
# 它们不是"我们的漂移"，但若能解析到真实文件就一并核验行号；找不到树时按"外部未知"放行。
foreach(_ext IN ITEMS
        "F:/03_WORKSPACE/Clion/.github_codes/DiligentEngine/INSTALL/include"
        "F:/03_WORKSPACE/Clion/.github_codes/DiligentEngine/Source_latest"
        "F:/03_WORKSPACE/Clion/.github_codes/VulkanSceneGraph/include")
    if(EXISTS "${_ext}")
        file(GLOB_RECURSE _ext_srcs "${_ext}/*.h" "${_ext}/*.hpp" "${_ext}/*.cpp")
        list(APPEND _srcs ${_ext_srcs})
    endif()
endforeach()
list(LENGTH _srcs _nsrcs)
if(_nsrcs LESS 20)
    message(FATAL_ERROR "check_doc_code_refs: 源文件全集异常（${_nsrcs}）—— 范围坏了，勿放行")
endif()

# ---- 待扫文档（与 check_doc_links 同口径）----
set(_files "")
file(GLOB_RECURSE _docs RELATIVE "${REPO_ROOT}" "${REPO_ROOT}/docs/*.md")
foreach(_f IN LISTS _docs)
    if(_f MATCHES "^docs/planning/archive/")
        continue()
    elseif(_f STREQUAL "docs/planning/roadmap_v4.md")
        continue()
    elseif(_f MATCHES "^docs/audit/")
        # 一次性 VSG 迁移审计产物（2026-09-25 达成目的后归档），历史快照，引用随拆分/改名失效属预期。
        continue()
    elseif(_f MATCHES "^docs/reference/vsg_migration/")
        # 迁移期映射表，迁移已完成后归档，同上一并豁免。
        continue()
    endif()
    list(APPEND _files "${_f}")
endforeach()
list(LENGTH _files _nfiles)
if(_nfiles LESS 5)
    message(FATAL_ERROR "check_doc_code_refs: 文档范围异常（${_nfiles}）—— 勿放行")
endif()

# ---- 逐文档逐行扫 `file:NNN` ----
set(_refs 0)
set(_bad "")
foreach(_rel IN LISTS _files)
    set(_abs "${REPO_ROOT}/${_rel}")
    file(READ "${_abs}" _c)
    string(REPLACE "\r\n" "\n" _c "${_c}")
    string(REPLACE "\r" "\n" _c "${_c}")
    string(REPLACE ";" "\\;" _c "${_c}")
    string(REPLACE "\n" ";" _lines "${_c}")

    set(_lineno 0)
    foreach(_line IN LISTS _lines)
        math(EXPR _lineno "${_lineno} + 1")
        # 反引号内的引用（`foo.cpp:12`）与裸引用（foo.cpp:12）都算 —— 前者才是本仓的主流形态。
        string(REGEX MATCHALL "[A-Za-z0-9_./-]+\\.(cpp|h|hpp|hlsl|hlsli|cmake|ps1):[0-9]+" _hits "${_line}")
        foreach(_hit IN LISTS _hits)
            math(EXPR _refs "${_refs} + 1")
            string(REGEX REPLACE ":[0-9]+$" "" _pathpart "${_hit}")
            string(REGEX REPLACE "^.*:" "" _lntext "${_hit}")
            if(_lntext STREQUAL "" OR NOT _lntext MATCHES "^[0-9]+$")
                continue()
            endif()

            get_filename_component(_name "${_pathpart}" NAME)
            set(_target "")

            # ① 先按"相对 REPO_ROOT 的完整路径"找（路径没变时的快速通道）
            if(EXISTS "${REPO_ROOT}/${_pathpart}")
                set(_target "${REPO_ROOT}/${_pathpart}")
            endif()

            # ② 否则按文件名在源文件全集里找（文件改名/拆分的容错通道）
            if(_target STREQUAL "")
                foreach(_s IN LISTS _srcs)
                    get_filename_component(_sn "${_s}" NAME)
                    if(_sn STREQUAL "${_name}")
                        set(_target "${_s}")
                        break()
                    endif()
                endforeach()
            endif()

            if(_target STREQUAL "")
                list(APPEND _bad "  ${_rel}:${_lineno}  ->  ${_hit}   [文件不存在]")
                continue()
            endif()

            file(READ "${_target}" _tc)
            string(REPLACE "\r\n" "\n" _tc "${_tc}")
            string(REPLACE "\n" ";" _tlines "${_tc}")
            list(LENGTH _tlines _tn)
            if(_lntext GREATER _tn)
                list(APPEND _bad "  ${_rel}:${_lineno}  ->  ${_hit}   [行号越界，现 ${_tn} 行]")
            endif()
        endforeach()
    endforeach()
endforeach()

list(LENGTH _bad _nbad)
message(STATUS "check_doc_code_refs: 扫 ${_nfiles} 文档 / ${_refs} 条代码引用 / 悬空 ${_nbad}")

# 自检：识别到的引用过少 ⇒ 正则/范围坏了（本仓语料实测 ~几百条，下限设 50 保守）
if(_refs LESS 50)
    message(FATAL_ERROR "check_doc_code_refs: 只识别到 ${_refs} 条引用 —— 提取逻辑坏了，判据不可信（勿放行）")
endif()

if(_nbad GREATER 0)
    string(REPLACE ";" "\n" _report "${_bad}")
    if(ALLOW_FAIL)
        message(WARNING
            "文档代码引用悬空（整改期放行，见 ALLOW_FAIL）：${_nbad} 处\n${_report}")
    else()
        message(FATAL_ERROR
            "文档代码引用悬空（v7 文档审计「零悬空」）：${_nbad} 处\n${_report}\n"
            "处置：① 更新文档里的引用（优先改成 `文件:符号名` 而非行号）；② 若该文档已被归档，"
            "把它移进 docs/archive/（归档目录豁免）。")
    endif()
endif()

if(NOT ALLOW_FAIL)
    message(STATUS "check_doc_code_refs: OK")
endif()
