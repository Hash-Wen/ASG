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
# ⚠️ 实现要点（改本脚本务必保留）：**必须把 CMP0007 设为 NEW** —— 否则 `list()` 会**丢弃空元素**，
#    于是"按换行切出的行列表"里所有空行消失 → 行号与行长全错（实测行数 292 vs 实际 700+）→
#    断言会漏报超长的节（假绿）。这一条是实测踩出来的，不是理论顾虑。
# ---------------------------------------------------------------------------

cmake_minimum_required(VERSION 3.16)
cmake_policy(SET CMP0007 NEW)   # list() 保留空元素（见上方实现要点）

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

# 换行归一化（CRLF / CR -> LF）；分号转义，避免含 `;` 的行被 CMake 列表错误切分
string(REPLACE "\r\n" "\n" _content "${_content}")
string(REPLACE "\r" "\n" _content "${_content}")
string(REPLACE ";" "\\;" _content "${_content}")
string(REPLACE "\n" ";" _lines "${_content}")
list(LENGTH _lines _total)

# 自检：切分出的行数应与换行数一致；不一致说明切分假设被破坏（判据不可信 → 必须报出来，不能给假绿）
string(REGEX MATCHALL "\n" _newlines "${_content}")
list(LENGTH _newlines _newline_count)
math(EXPR _expect_total "${_newline_count} + 1")
if(NOT _total EQUAL _expect_total)
    message(FATAL_ERROR "check_changelog: 行数自检不一致（切分 ${_total} vs 换行 ${_expect_total}）"
                        " —— 判据不可信，请先修本脚本（勿放行）")
endif()

# 收集标题行（`## ` / `### ` …）的行号（1 起）与文本
set(_idx 0)
set(_starts "")
set(_titles "")
foreach(_line IN LISTS _lines)
    math(EXPR _idx "${_idx} + 1")
    if(_line MATCHES "^##+ ")
        list(APPEND _starts "${_idx}")
        list(APPEND _titles "${_line}")
    endif()
endforeach()
list(LENGTH _starts _n)
if(_n EQUAL 0)
    message(FATAL_ERROR "check_changelog: 未找到任何 `## ` 标题 —— 文件结构异常")
endif()

# 逐步计长
set(_fails "")
set(_max_seen 0)
set(_i 0)
while(_i LESS _n)
    list(GET _starts ${_i} _start)
    list(GET _titles ${_i} _title)
    math(EXPR _j "${_i} + 1")
    if(_j LESS _n)
        list(GET _starts ${_j} _next)
        math(EXPR _end "${_next} - 1")
    else()
        set(_end ${_total})
    endif()

    # 尾部裁剪：跳过空行与 `---` 分隔线（它们不属于本步内容）
    set(_last ${_end})
    while(_last GREATER_EQUAL _start)
        math(EXPR _li "${_last} - 1")
        if(_li LESS 0)
            break()
        endif()
        list(GET _lines ${_li} _l)
        if(_l STREQUAL "" OR _l MATCHES "^-+$")
            math(EXPR _last "${_last} - 1")
        else()
            break()
        endif()
    endwhile()

    math(EXPR _count "${_last} - ${_start} + 1")
    if(_count GREATER _max_seen)
        set(_max_seen ${_count})
    endif()
    if(_count GREATER MAX_STEP_LINES)
        math(EXPR _over "${_count} - ${MAX_STEP_LINES}")
        list(APPEND _fails "  [超 ${_over} 行] ${_count} 行：${_title}")
    endif()
    math(EXPR _i "${_i} + 1")
endwhile()

message(STATUS "check_changelog: ${_n} 步 / 共 ${_total} 行 | 最大 ${_max_seen} 行 / 上限 ${MAX_STEP_LINES} 行 | "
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
