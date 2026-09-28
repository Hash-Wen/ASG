# ---------------------------------------------------------------------------
# check_changelog.cmake —— CHANGELOG 篇幅断言（AGENTS.md §9 / decisions.md D84）
# ---------------------------------------------------------------------------
# 判据：把 CHANGELOG 按「步」切开 —— 每个 `## ` / `### ` 标题各算**一步**（`###` 子节是独立步骤，
#       不并入其父 `##` 的篇幅）—— 每步行数（剔除尾部空行与 `---` 分隔线）必须 <= 上限（默认 30）。
#
# 为什么做成断言：D84 第 3 条 ——「能用"将来会主动报警的断言"表达的结论，不要只写成文字：
#   文字会烂，断言不会」。CHANGELOG 的篇幅上限因此不再只是约定（对应 CTest 用例
#   `doc_changelog_length`）。超标时提示"细节该搬去哪"，而不是只报数字。
#
# 用法：cmake -DCHANGELOG=<path/to/CHANGELOG.md> [-DMAX_STEP_LINES=30] -P cmake/check_changelog.cmake
# 退出：超标 -> FATAL_ERROR（ctest 判失败）；正常时打印步数 / 最大步 / 文件大小供人工核对。
#
# ⚠️ 实现要点（改本脚本务必保留）—— 2026-09-28 全部由实测得出，不是理论顾虑：
#   1. **不要建"行列表"**（`list(APPEND)` 或 `string(REPLACE "\n" ";")` + `list()` 都不行）：
#      同一份 CHANGELOG（真实 1533 行）实测切出 **1530 / 1537 两种数字** —— `;` 会把含分号的行
#      切成两半（+7），而 `list()` 又会让部分项凭空消失（-3）⇒ 行号与行长全错 ⇒ 断言要么假绿
#      要么假红。改法：**单遍扫描内容**，只维护"当前行号 / 最后一个有效行号 / 标题队列"。
#   2. **不要用 `file(STRINGS)`**：本仓含中文注释的 UTF-8 文件会被按非行边界切分
#      （实测 333 行的文件读成 758 个元素）。
#   3. **不要用 `REGEX MATCHALL "\n"` 数换行**（实测在同一文件上少算 4 个）；用 FIND 循环计数。
#   4. `list()` 只用于**标题队列**与**超限步骤清单**（项数少、内容可控），不用于正文行。
# ---------------------------------------------------------------------------

cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CHANGELOG)
    message(FATAL_ERROR "check_changelog: 缺少 -DCHANGELOG=<file>")
endif()
if(NOT EXISTS "${CHANGELOG}")
    message(FATAL_ERROR "check_changelog: 文件不存在：${CHANGELOG}")
endif()
if(NOT DEFINED MAX_STEP_LINES)
    set(MAX_STEP_LINES 30)
endif()

file(READ "${CHANGELOG}" _content)
file(SIZE "${CHANGELOG}" _size)
math(EXPR _size_tenths "${_size} * 10 / 1024")
math(EXPR _kb "${_size_tenths} / 10")
math(EXPR _kb_dec "${_size_tenths} % 10")

# 换行归一化（CRLF / CR -> LF）。注意：这里**不做**分号占位符替换 —— 本脚本不建正文行列表，
# 分号只在"标题文本"里出现时才有影响，而标题几乎不含分号（真要含，打印时也只是显示占位符）。
string(REPLACE "\r\n" "\n" _content "${_content}")
string(REPLACE "\r" "\n" _content "${_content}")

# ---------------------------------------------------------------------------
# 单遍扫描：按 `\n` 走一遍，维护
#   _lineno          当前行号（1 起）
#   _last_content    到目前为止**最后一个有效行**的行号（非空、且不是 `---` 分隔线）
#   _step_start      当前步的起始行号；_step_title 当前步标题
# 每遇到一个新标题：先把上一步收尾（算长度、判超限），再开新步。
# ---------------------------------------------------------------------------
set(_fails "")
set(_steps 0)
set(_max_seen 0)
set(_lineno 0)
set(_last_content 0)
set(_step_start 0)
set(_step_title "")

# 收尾一个步：步长 = 最后一个有效行 - 步起始 + 1
macro(_close_step)
    if(_step_title STREQUAL "")
        # 第一个标题之前的内容（文件头说明）不算步
    else()
        math(EXPR _steps "${_steps} + 1")
        math(EXPR _count "${_last_content} - ${_step_start} + 1")
        if(_count LESS 0)
            set(_count 0)
        endif()
        if(_count GREATER _max_seen)
            set(_max_seen ${_count})
        endif()
        if(_count GREATER ${MAX_STEP_LINES})
            math(EXPR _over "${_count} - ${MAX_STEP_LINES}")
            list(APPEND _fails "  [超 ${_over} 行] ${_count} 行：${_step_title}")
        endif()
    endif()
endmacro()

set(_rest "${_content}")
while(TRUE)
    string(FIND "${_rest}" "\n" _nl)
    if(_nl EQUAL -1)
        set(_line "${_rest}")
        set(_more FALSE)
    else()
        string(SUBSTRING "${_rest}" 0 ${_nl} _line)
        math(EXPR _nl1 "${_nl} + 1")
        string(SUBSTRING "${_rest}" ${_nl1} -1 _rest)
        set(_more TRUE)
    endif()

    math(EXPR _lineno "${_lineno} + 1")

    if(_line MATCHES "^##+ ")
        _close_step()
        set(_step_start ${_lineno})
        set(_step_title "${_line}")
    elseif(NOT _line STREQUAL "" AND NOT _line MATCHES "^-+$")
        set(_last_content ${_lineno})
    endif()

    if(NOT _more)
        break()
    endif()
endwhile()
_close_step()

if(_steps EQUAL 0)
    message(FATAL_ERROR "check_changelog: 未找到任何 `## ` 标题 —— 文件结构异常")
endif()

message(STATUS "check_changelog: ${_steps} 步 / 共 ${_lineno} 行 | 最大 ${_max_seen} 行 / 上限 ${MAX_STEP_LINES} 行 | "
               "${_kb}.${_kb_dec} KB | ${CHANGELOG}")

if(_fails)
    string(REPLACE ";" "\n" _report "${_fails}")
    message(FATAL_ERROR
        "CHANGELOG 篇幅超限（AGENTS.md §9 D84：每步 <= ${MAX_STEP_LINES} 行）：\n"
        "${_report}\n"
        "处置：细节搬进权威文档 —— 数据表/判据边界 -> docs/verification/，踩坑 -> docs/troubleshooting/gl_backend.md，\n"
        "决策 -> docs/decisions/decisions.md，里程碑状态 -> docs/planning/roadmap_v4.md；\n"
        "本步只留「变更要点 + 验收一行结论 + 指向」。")
endif()

message(STATUS "check_changelog: OK")
