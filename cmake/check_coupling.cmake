# ===========================================================================
# 跨仓耦合审计（V5.1.1）/ Cross-repository coupling audit
#
# 用法：cmake -DREPO_ROOT=<仓根> -P cmake/check_coupling.cmake
#
# 为什么要有它：待拆仓（`asg_scene_graph` / `asg_data_bridge` / `asg_examples` / **`asg_verification`**）
# 独立后，任何"锚在伞仓根"或"向上跳出自身仓"的路径都会当场失效 —— 而**在同一构建树里完全看不出来**
# （与 C3 三个导出缺陷同源的失败模式：构建树把问题掩盖了）。故把它断言化：判据是脚本，
# 不是"人眼过一遍"。
#
# 规则（只扫 `asg_*` 各仓；**跳过注释行** —— 解释规则的注释本身就会含这些字形）：
#   R1 越权用 ${CMAKE_SOURCE_DIR}（= 构建根；独立仓里 = 库自己）⇒ 应锚定
#      ${PROJECT_SOURCE_DIR} / ${CMAKE_CURRENT_SOURCE_DIR}（跟随自身仓）。
#   R2 向上跳出自身仓的相对路径（${PROJECT_SOURCE_DIR}/.. 或 ${CMAKE_CURRENT_SOURCE_DIR}/..）
#      ⇒ 典型为跨仓拷资产 `../asg_data_bridge/resource/...`。
#
# 允许清单（baseline）：已归因、待后续步骤收口的历史耦合。**新增即失败**（棘轮）；
# 清单里已消失的项只提示、不失败（避免误报）。
# ===========================================================================
cmake_minimum_required(VERSION 3.24)

if(NOT DEFINED REPO_ROOT)
    message(FATAL_ERROR "用法：cmake -DREPO_ROOT=<仓根> -P cmake/check_coupling.cmake")
endif()

# <相对路径>|<规则>|<理由>（每条对应**一处**命中）
set(_baseline
    "asg_examples/CMakeLists.txt|R2|V5.2.4 资产归属定案前，示例仍按相对路径取桥仓的 female02"
    # 2026-09-29（D96）：`tools/` → `asg_verification/` 后**自动进入扫描面**（glob = `asg_*/`）。
    # 现只剩**一处**：资产根的默认值（`ASG_VERIFICATION_ASSET_DIR`）仍指桥仓源码树 —— 因为 V5.6
    # 已把 ToyCar / female02 的两处拷贝改为经该变量（V5.6.3 收口 = V5.2.4 资产归属定案后改由消费侧提供）。
    "asg_verification/CMakeLists.txt|R2|V5.6.3 前：验证资产根默认指桥仓源码树（ASG_VERIFICATION_ASSET_DIR）"
)

# 比对键 = 前两段（`file|tag`）；第三段是给人看的理由，**不参与**比对
#（踩过：直接用整条当键 ⇒ 永远匹配不上 ⇒ 审计恒失败、看着像"真耦合"）。
set(_allowed "")
foreach(_entry IN LISTS _baseline)
    string(REGEX REPLACE "^([^|]+\\|[^|]+)\\|.*$" "\\1" _key "${_entry}")
    list(APPEND _allowed "${_key}")
endforeach()
unset(_entry)

file(GLOB_RECURSE _files
     "${REPO_ROOT}/asg_*/CMakeLists.txt"
     "${REPO_ROOT}/asg_*/cmake/*.cmake")

# ⚠️ 排除**构建树**（`.build` / `build` / `vcpkg_installed`）必须在**斜杠归一化之后**：
# GLOB 给出的是 Windows 反斜杠绝对路径，而这里的正则是 `/` ⇒ 直接 FILTER 会全部放行
#（实测症状：生成的 `CMakeFiles/*.cmake` 里满是 `${CMAKE_SOURCE_DIR}` ⇒ 审计假红 ✗）。
set(_kept "")
foreach(_candidate IN LISTS _files)
    string(REPLACE "\\" "/" _normalized "${_candidate}")
    if(_normalized MATCHES "/(\\.build|build|vcpkg_installed)/")
        continue()
    endif()
    list(APPEND _kept "${_candidate}")
endforeach()
set(_files "${_kept}")
unset(_kept)
unset(_normalized)
unset(_candidate)

set(_hits 0)
set(_violations "")
set(_scanned 0)

foreach(_file IN LISTS _files)
    file(RELATIVE_PATH _rel "${REPO_ROOT}" "${_file}")
    string(REPLACE "\\" "/" _rel "${_rel}")
    # ⚠️ **不要用 file(STRINGS)**：本仓 CMake 注释大量含中文（UTF-8），实测它在含 CJK 的行上
    #   **按非行边界切分** —— 333 行的文件被读成 758 个元素（一条注释被拆成 4 段）⇒ 行号与
    #   内容全错、审计凭空报命中 ✗。改为：整读 → 归一化换行 → `;` 换占位符（免得被当列表
    #   分隔符）→ 自己按 `\n` 切。
    file(READ "${_file}" _content)
    string(REPLACE "\r\n" "\n" _content "${_content}")
    string(REPLACE ";" "@@SEMI@@" _content "${_content}")
    string(REPLACE "\n" ";" _lines "${_content}")
    math(EXPR _scanned "${_scanned} + 1")
    set(_line_no 0)
    foreach(_line IN LISTS _lines)
        math(EXPR _line_no "${_line_no} + 1")
        string(STRIP "${_line}" _trimmed)
        if(_trimmed MATCHES "^#")
            continue() # 注释行：跳过（否则"解释规则的注释"会被自己抓到）
        endif()

        set(_tag "")
        if(_line MATCHES "\\$\\{CMAKE_SOURCE_DIR\\}")
            set(_tag "R1")
        elseif(_line MATCHES "\\$\\{(PROJECT|CMAKE_CURRENT)_SOURCE_DIR\\}/\\.\\.")
            set(_tag "R2")
        endif()
        if(_tag STREQUAL "")
            continue()
        endif()

        math(EXPR _hits "${_hits} + 1")
        set(_entry "${_rel}|${_tag}")
        list(FIND _allowed "${_entry}" _idx)
        if(_idx GREATER -1)
            list(REMOVE_AT _allowed ${_idx}) # 允许清单按"出现次数"核销
        else()
            string(APPEND _violations "\n  [${_tag}] ${_rel}:${_line_no}  ${_line}")
        endif()
    endforeach()
endforeach()

if(NOT _violations STREQUAL "")
    message(FATAL_ERROR
        "跨仓耦合审计未通过（新耦合必须修掉，而不是加进允许清单）：${_violations}\n"
        "  · R1 ⇒ 改用「PROJECT_SOURCE_DIR / CMAKE_CURRENT_SOURCE_DIR」这类跟随自身仓的锚点\n"
        "  · R2 ⇒ 改为「资产由伞仓 / 消费侧提供」，或等资产归属定案（V5.2.4）\n"
        "  允许清单见 cmake/check_coupling.cmake（每条须带理由与收口步骤）。")
endif()

if(_allowed)
    message(STATUS "提示：允许清单中这些项已消失，可删除：${_allowed}")
endif()
message(STATUS
    "跨仓耦合审计通过：扫描 ${_scanned} 个 CMake 文件，命中 ${_hits} 处（全部在允许清单内）")
