# ===========================================================================
# 资产入库审计（2026-10-08）/ Build-read source-tree files must be tracked
#
# 用法：cmake -DREPO_ROOT=<仓根> -P cmake/check_assets_tracked.cmake
#
# 为什么要有它：`asg_examples/data_bridge_demo/box.obj` 曾被 `.gitignore` 的 `*.obj` 吞掉、
# **从未入库** —— 而本机一切正常（文件就在磁盘上），直到**干净 clone** 才在 POST_BUILD 拷贝时炸。
# 这种"本机看不出、clone 才炸"的失败模式与 `repo_coupling_audit` 同源，故同样**断言化**：
# 文字会烂，断言不会。
#
# 判据：把各仓 CMake 里"锚在**自身源码树**"的引用当候选 ——
#   `${CMAKE_CURRENT_SOURCE_DIR}/…`、`${PROJECT_SOURCE_DIR}/…`、`${CMAKE_SOURCE_DIR}/…`
# 逐个核对：
#   · 路径**不存在** ⇒ 跳过（可能是构建期生成物）；
#   · 存在 ⇒ 它本身（文件）或它下面**所有**文件，都必须出现在 `git ls-files` 里。
# ===========================================================================
cmake_minimum_required(VERSION 3.24)

if(NOT DEFINED REPO_ROOT)
    message(FATAL_ERROR "用法：cmake -DREPO_ROOT=<仓根> -P cmake/check_assets_tracked.cmake")
endif()

# 没有 .git（源码包分发等）⇒ 本审计无法判定 ⇒ **明确跳过**而不是假绿
if(NOT EXISTS "${REPO_ROOT}/.git")
    message(STATUS "资产入库审计：非 git 工作副本（无 .git）⇒ 跳过")
    return()
endif()

# 先拿全量已跟踪清单（一次 git 调用；`;` 是 CMake 列表分隔符，先占位再换行切分）
execute_process(COMMAND git -C "${REPO_ROOT}" ls-files
                OUTPUT_VARIABLE _tracked_raw
                RESULT_VARIABLE _git_rc)
if(NOT _git_rc EQUAL 0)
    message(FATAL_ERROR "资产入库审计：`git ls-files` 失败（rc=${_git_rc}）⇒ 审计无法判定，按失败处理（不静默通过）")
endif()
string(REPLACE ";" "@@SEMI@@" _tracked_raw "${_tracked_raw}")
string(REPLACE "\n" ";" _tracked "${_tracked_raw}")
list(REMOVE_ITEM _tracked "") # 末行空项

# 扫描面：总集 + 五个仓的 CMakeLists（排除构建树，理由同 check_coupling.cmake）
file(GLOB_RECURSE _candidates "${REPO_ROOT}/CMakeLists.txt" "${REPO_ROOT}/asg_*/CMakeLists.txt"
     "${REPO_ROOT}/asg_*/**/CMakeLists.txt")
set(_cmake_files "")
foreach(_f IN LISTS _candidates)
    string(REPLACE "\\" "/" _norm "${_f}")
    # ⚠️ `(^|/)`：排除项也可能出现在**字符串开头**（如 `.install/…`）—— 首版只写 `/…/`，
    # 漏掉了仓根的 `.install/`、`.build/` ⇒ 误报（本审计自己踩的第二个坑）。
    if(_norm MATCHES "(^|/)(\\.build|build|vcpkg_installed|\\.ai_scratch|\\.install|_deps)/")
        continue()
    endif()
    list(APPEND _cmake_files "${_f}")
endforeach()

set(_checked 0)
set(_skipped 0)
set(_violations "")

foreach(_file IN LISTS _cmake_files)
    file(RELATIVE_PATH _rel_cmake "${REPO_ROOT}" "${_file}")
    string(REPLACE "\\" "/" _rel_cmake "${_rel_cmake}")
    # 与耦合审计同一教训：**不能用 file(STRINGS)**（含 CJK 会按非行边界切分）⇒ 整读 + 自己切
    file(READ "${_file}" _content)
    string(REPLACE "\r\n" "\n" _content "${_content}")

    # 三种锚点的**解析基准**（首版全按仓根解析 ⇒ 26 个引用被当"不存在"跳过、断言**空转**，
    # 是"反证"抓出来的 —— 见 .gitignore 豁免段的同名教训）：
    #   CMAKE_CURRENT_SOURCE_DIR = 本 CMakeLists 所在目录（精确）
    #   PROJECT_SOURCE_DIR       = 最近一次 project() 的目录 ⇒ 近似为「所属仓根」
    #   CMAKE_SOURCE_DIR         = 顶层源码根 = 总集根
    get_filename_component(_file_dir "${_file}" DIRECTORY)
    file(RELATIVE_PATH _rel_cmake_dir "${REPO_ROOT}" "${_file_dir}")
    string(REPLACE "\\" "/" _rel_cmake_dir "${_rel_cmake_dir}")
    set(_project_root "${REPO_ROOT}")
    if(_rel_cmake_dir MATCHES "^([^/]+)/")
        set(_maybe_repo "${CMAKE_MATCH_1}")
        if(_maybe_repo MATCHES "^asg_")
            set(_project_root "${REPO_ROOT}/${_maybe_repo}")
        endif()
    endif()

    foreach(_anchor "CMAKE_CURRENT_SOURCE_DIR" "PROJECT_SOURCE_DIR" "CMAKE_SOURCE_DIR")
        if(_anchor STREQUAL "CMAKE_CURRENT_SOURCE_DIR")
            set(_base "${_file_dir}")
        elseif(_anchor STREQUAL "PROJECT_SOURCE_DIR")
            set(_base "${_project_root}")
        else()
            set(_base "${REPO_ROOT}")
        endif()
        string(REGEX MATCHALL "\\$\\{${_anchor}\\}/[^\"\\);\n]+" _matches "${_content}")
        foreach(_m IN LISTS _matches)
            string(REGEX REPLACE "^\\$\\{${_anchor}\\}/" "" _rel "${_m}")
            string(STRIP "${_rel}" _rel)
            if(_rel STREQUAL "")
                continue()
            endif()
            # 绝对路径 ⇒ 本审计管不着，跳过
            if(_rel MATCHES "^[A-Za-z]:")
                math(EXPR _skipped "${_skipped} + 1")
                continue()
            endif()
            set(_abs "${_base}/${_rel}")
            # **跳出仓外**的引用（`../…`）⇒ 不是本仓资产 ⇒ 跳过。典型：伞仓给 `DILIGENT_INSTALL_DIR`
            # 的默认值 `${CMAKE_SOURCE_DIR}/../.github_codes/…`（首版没排除 ⇒ 误报一次）。
            file(RELATIVE_PATH _rel_from_root "${REPO_ROOT}" "${_abs}")
            string(REPLACE "\\" "/" _rel_from_root "${_rel_from_root}")
            if(_rel_from_root MATCHES "^\\.\\.")
                math(EXPR _skipped "${_skipped} + 1")
                continue()
            endif()
            set(_rel "${_rel_from_root}")
            if(NOT EXISTS "${_abs}")
                math(EXPR _skipped "${_skipped} + 1")
                continue()
            endif()
            if(IS_DIRECTORY "${_abs}")
                file(GLOB_RECURSE _members RELATIVE "${REPO_ROOT}" "${_abs}/*")
            else()
                set(_members "${_rel}")
            endif()
            foreach(_member IN LISTS _members)
                string(REPLACE "\\" "/" _member "${_member}")
                if(_member MATCHES "(^|/)(\\.build|build|vcpkg_installed|\\.ai_scratch|\\.install|_deps)/")
                    continue()
                endif()
                math(EXPR _checked "${_checked} + 1")
                if(NOT _member IN_LIST _tracked)
                    string(APPEND _violations "\n  [未入库] ${_member}\n             ← 被 ${_rel_cmake} 引用")
                endif()
            endforeach()
        endforeach()
    endforeach()
endforeach()

# 自检（与语料无关）：扫描面为空 ⇒ 断言已失效，必须报错而不是静默通过
if(_cmake_files STREQUAL "")
    message(FATAL_ERROR "资产入库审计：未扫到任何 CMakeLists ⇒ 扫描逻辑已坏（拒绝静默通过）")
endif()

if(NOT _violations STREQUAL "")
    message(FATAL_ERROR
        "资产入库审计未通过：**构建要读的源码树文件必须入库**（本机看不出、干净 clone 才炸）：${_violations}\n"
        "  · 若该文件是**资产**（模型/贴图/样例），检查 `.gitignore` 是否把它吞掉了"
        "（本仓踩过：`*.obj` 吞掉 `box.obj` ⇒ 见 .gitignore 的豁免段）；\n"
        "  · 若该文件是**构建期生成物**，说明它不该用源码树锚点引用 ⇒ 改锚构建目录（`CMAKE_BINARY_DIR`）。")
endif()

message(STATUS
    "资产入库审计通过：核对 ${_checked} 个源码树引用（跳过不存在的 ${_skipped} 个），全部在 git 跟踪内")
