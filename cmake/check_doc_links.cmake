# ---------------------------------------------------------------------------
# check_doc_links.cmake —— docs 链接「零悬空」断言（roadmap_v5 V5.4.2）
# ---------------------------------------------------------------------------
# 判据：活文档里的**相对 markdown 链接**必须指向真实存在的文件 / 目录。
#
# 扫描范围：`README.md` / `AGENTS.md` / `docs/**/*.md`
#   排除：`docs/planning/archive/**`（历史归档）、`docs/planning/roadmap_v4.md`（上一版计划）、
#         `CHANGELOG.md` —— 这三处记的是"当时的结构"，链接随搬迁自然失效，不是错误。
#
# 已知边界（刻意不判，避免误报淹没真问题）：
#   ① 只查**链接目标存在性**，不查锚点（`file.md#section` 的 section 是否存在）；
#   ② 只查 markdown 链接 `[t](p)`，**不查反引号里的路径** —— `` `src/foo.cpp` `` 之类在叙述里
#      常指历史位置，判它会把真问题埋在几百条误报里；
#   ③ 含空格的链接目标（多为示例 / 命令片段）跳过。
#
# ⚠️ 与 check_changelog.cmake 同一套实测教训（改本脚本务必保留）：
#   - **CMP0007 必须 NEW**：否则 list() 丢空元素 ⇒ 行号全错 ⇒ 断言假绿；
#   - 用 `file(READ)` 自己按 `\n` 切（**不要** `file(STRINGS)`：本仓含中文注释的 UTF-8 文件
#     会被按非行边界切分，实测 333 行读成 758 个元素）；
#   - 分号先转义 `\;`，否则含 `;` 的行会被 CMake 列表切碎。
#
# 用法：cmake -DREPO_ROOT=<repo root> -P cmake/check_doc_links.cmake
# 退出：有悬空 -> FATAL_ERROR（ctest 判失败）；识别到的链接数过少也 FATAL（防正则/范围坏掉后假绿）。
# ---------------------------------------------------------------------------

cmake_minimum_required(VERSION 3.16)
cmake_policy(SET CMP0007 NEW)

if(NOT DEFINED REPO_ROOT)
    message(FATAL_ERROR "check_doc_links: 缺少 -DREPO_ROOT=<repo root>")
endif()
get_filename_component(REPO_ROOT "${REPO_ROOT}" ABSOLUTE)

# ---- 收集待扫文件（活文档）----
set(_files "")
file(GLOB_RECURSE _docs RELATIVE "${REPO_ROOT}" "${REPO_ROOT}/docs/*.md")
foreach(_f IN LISTS _docs)
    if(_f MATCHES "^docs/planning/archive/")
        continue()
    elseif(_f STREQUAL "docs/planning/roadmap_v4.md")
        continue()
    elseif(_f MATCHES "^docs/audit/")
        # 一次性 VSG 迁移审计产物（已归档），同 check_doc_code_refs.cmake 口径。
        continue()
    elseif(_f MATCHES "^docs/reference/vsg_migration/")
        # 迁移期映射表（已归档）。
        continue()
    endif()
    list(APPEND _files "${_f}")
endforeach()
foreach(_r IN ITEMS "README.md" "AGENTS.md")
    if(EXISTS "${REPO_ROOT}/${_r}")
        list(APPEND _files "${_r}")
    endif()
endforeach()
list(LENGTH _files _nfiles)
if(_nfiles LESS 5)
    message(FATAL_ERROR "check_doc_links: 仅收集到 ${_nfiles} 个文档 —— 扫描范围异常（勿放行）")
endif()

# ---- 目标提取方式（手工扫描，不用正则反向引用）----
# 用 `](` → 下一个 `)` 的确定性扫描（见下方 while）。**不要**改回 `MATCHALL` + `\1`：
# 实测它在同一行有多个链接时会串位（把第二个链接的目标并进第一个 ⇒ 拿一个不存在的路径去判存在性 ✗）。
# 配套护栏 = 下方"识别到的链接数"下限 —— 扫描一坏数字立刻塌下来（本仓活文档实测约 20 条 markdown
# 链接；多数路径写在反引号里，不算链接，见头部边界 ②）。

# ---- 逐文件扫相对链接 ----
set(_links 0)
set(_bad "")
foreach(_rel IN LISTS _files)
    set(_abs "${REPO_ROOT}/${_rel}")
    get_filename_component(_dir "${_abs}" DIRECTORY)

    file(READ "${_abs}" _c)
    string(REPLACE "\r\n" "\n" _c "${_c}")
    string(REPLACE "\r" "\n" _c "${_c}")
    string(REPLACE ";" "\\;" _c "${_c}")
    string(REPLACE "\n" ";" _lines "${_c}")

    set(_lineno 0)
    foreach(_line IN LISTS _lines)
        math(EXPR _lineno "${_lineno} + 1")
        # 手工扫描 "](" … ")" —— **不要**用 `MATCHALL` + 反向引用：实测它在同一行有多个链接时会串位
        # （把第二个链接的目标并进第一个目标，于是拿一个根本不存在的路径去判存在性 ✗）。手工扫描是确定性的。
        set(_hits "")
        set(_rest "${_line}")
        while(TRUE)
            string(FIND "${_rest}" "](" _p)
            if(_p EQUAL -1)
                break()
            endif()
            math(EXPR _s "${_p} + 2")
            string(SUBSTRING "${_rest}" ${_s} -1 _tail)
            string(FIND "${_tail}" ")" _q)
            if(_q EQUAL -1)
                break()
            endif()
            string(SUBSTRING "${_tail}" 0 ${_q} _raw)
            list(APPEND _hits "${_raw}")
            math(EXPR _consume "${_s} + ${_q} + 1")
            string(SUBSTRING "${_rest}" ${_consume} -1 _rest)
        endwhile()

        foreach(_hit IN LISTS _hits)
            set(_t "${_hit}")
            string(STRIP "${_t}" _t)
            string(REGEX REPLACE " \".*\"$" "" _t "${_t}")   # 去掉 markdown title
            string(REGEX REPLACE "^<|>$" "" _t "${_t}")      # 去掉尖括号形式
            string(STRIP "${_t}" _t)

            if(_t STREQUAL "")
                continue()
            endif()
            if(_t MATCHES "^#" OR _t MATCHES "^[a-zA-Z][a-zA-Z0-9+.-]*://" OR _t MATCHES "^mailto:")
                continue()
            endif()
            if(_t MATCHES " ")
                continue()
            endif()

            string(REGEX REPLACE "#.*$" "" _path "${_t}")
            if(_path STREQUAL "")
                continue()
            endif()

            math(EXPR _links "${_links} + 1")
            if(NOT EXISTS "${_dir}/${_path}" AND NOT EXISTS "${REPO_ROOT}/${_path}")
                list(APPEND _bad "  ${_rel}:${_lineno}  ->  ${_t}   [tried ${_dir}/${_path}]")
            endif()
        endforeach()
    endforeach()
endforeach()

list(LENGTH _bad _nbad)
message(STATUS "check_doc_links: 扫描 ${_nfiles} 个活文档 / ${_links} 条相对链接 / 悬空 ${_nbad}")

# 自检 2：扫描范围 / 提取逻辑坏掉会让链接数塌下来（本仓活文档实测约 20 条 ⇒ 低于 10 必是脚本问题）
if(_links LESS 10)
    message(FATAL_ERROR "check_doc_links: 只识别到 ${_links} 条相对链接（语料实测约 20 条）—— "
                        "扫描范围或提取逻辑坏了，判据不可信（勿放行）")
endif()

if(_nbad GREATER 0)
    string(REPLACE ";" "\n" _report "${_bad}")
    message(FATAL_ERROR
        "文档链接悬空（roadmap_v5 V5.4.2「零悬空」）：\n${_report}\n"
        "处置：① 改文档里的链接；② 或改目标文件；③ 若该处确为历史叙述、链接本就该失效，"
        "则把**那个文档**加入本脚本的排除清单并写明理由（不要删除断言）。")
endif()

message(STATUS "check_doc_links: OK")
