# ---------------------------------------------------------------------------
# 外部 glTF 校验用例的实现脚本（由 tests/CMakeLists.txt 注册两条用例）。
#
# 目的：把 `docs/planning/gltf_export_modes.md` §8 验收项 2「**可被第三方读**（唯一真判据）」
# 从"人工把文件拖进校验器"变成 **CTest 门禁** —— 我们的产物必须通过**官方 Khronos
# glTF-Validator**（独立第三方实现；自测再严也只是自己给自己判卷）。
#
# 流程（每步失败即 FATAL_ERROR ⇒ ctest 红）：
#   ① 清空工作目录 —— **必须**：否则上一轮产物残留，写失败时会用旧文件"假绿"
#   ② 跑 `<TEST_EXE> "[io][gltf]"`，并把 `ASG_TEST_OUTPUT_DIR` 指到工作目录
#      ⇒ 测试**保留**产物（默认是"写后即删"，见 tests/io/gltf_test.cpp）
#   ③ 断言产物存在（防"测试改了输出路径 / 保留开关失效"让本用例退化成空转）
#   ③.5 可选 `-DMUTATE=BOGUS_POSITION`：**故意写坏**产物（见下「元用例」）
#   ④ 跑官方校验器，**显式解析报告断言 `numErrors == 0`**（不只信退出码：
#      "断言优先于叙述"，也防将来退出码语义变化）
#
# **元用例**（`gltf_external_validate_negative`，`-DMUTATE=BOGUS_POSITION`）：
#   把产物的 `POSITION` 属性索引改成越界值 ⇒ 规范**必须**报 `UNRESOLVED_REFERENCE`
#   （本轮已实测该行为：numErrors=1 / 退出码 1）。作用 = 反证"判据非空转"——若哪天校验器
#   没被真正调用、或报告解析退化成恒真，该用例会在"改坏了却仍 0 error"时**报红**。
#   对齐仓内 `gpu_t1_params_identity` 的思路（用"应当失败"的输入反证判据有效）。
#   ⚠️ 改坏动作本身也要 fail-closed：正则未匹配到 `"POSITION":<int>` ⇒ 直接 FATAL_ERROR，
#   否则"没改坏"会让该用例变成"对着好资产断言必须报错" ⇒ 恒红、被误判成环境问题。
#
# 传参：-DVALIDATOR=<exe> -DTEST_EXE=<asg_tests> -DASSET=<文件名> -DWORK_DIR=<目录>
#       [-DMUTATE=BOGUS_POSITION]
# ---------------------------------------------------------------------------

foreach(_required VALIDATOR TEST_EXE ASSET WORK_DIR)
    if(NOT DEFINED ${_required})
        message(FATAL_ERROR "validate_gltf.cmake: 缺少 -D${_required}=...")
    endif()
endforeach()

# ① 清空工作目录
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

# ② 产样本：测试自身必须先绿（否则在此先红，不把"测试失败"伪装成"校验失败"）
set(ENV{ASG_TEST_OUTPUT_DIR} "${WORK_DIR}")
execute_process(COMMAND "${TEST_EXE}" "[io][gltf]"
    RESULT_VARIABLE _test_rc
    OUTPUT_VARIABLE _test_out
    ERROR_VARIABLE _test_err)
if(NOT _test_rc EQUAL 0)
    message(FATAL_ERROR
        "样本导出失败：<TEST_EXE> \"[io][gltf]\" 返回 ${_test_rc}\n${_test_out}\n${_test_err}")
endif()

# ③ 断言产物存在
set(_asset_path "${WORK_DIR}/${ASSET}")
if(NOT EXISTS "${_asset_path}")
    message(FATAL_ERROR
        "未产出样本 ${_asset_path}（`ASG_TEST_OUTPUT_DIR` 保留机制失效？见 tests/io/gltf_test.cpp）")
endif()

# ③.5 元用例：故意写坏（只改 POSITION 索引，其余原样 ⇒ 单一变量）
set(_expect_positive TRUE)
if(DEFINED MUTATE AND MUTATE STREQUAL "BOGUS_POSITION")
    set(_expect_positive FALSE)
    file(READ "${_asset_path}" _asset_text)
    string(REGEX REPLACE "\"POSITION\"[ \t\r\n]*:[ \t\r\n]*[0-9]+"
                         "\"POSITION\":999999" _mutated "${_asset_text}")
    if(_mutated STREQUAL _asset_text)
        message(FATAL_ERROR
            "MUTATE=BOGUS_POSITION 未生效（产物里没有匹配到 `\"POSITION\":<int>`）"
            " ⇒ 元用例判据不可信，先修本脚本（勿放行）")
    endif()
    file(WRITE "${_asset_path}" "${_mutated}")
endif()

# ④ 官方校验器
execute_process(COMMAND "${VALIDATOR}" -a "${_asset_path}"
    RESULT_VARIABLE _val_rc
    OUTPUT_VARIABLE _val_out
    ERROR_VARIABLE _val_err)
set(_report "${_asset_path}.report.json")
if(NOT EXISTS "${_report}")
    message(FATAL_ERROR "校验器未产出报告 ${_report}（返回 ${_val_rc}）\n${_val_err}")
endif()
file(READ "${_report}" _report_text)

if(NOT _report_text MATCHES "\"numErrors\"[ \t\r\n]*:[ \t\r\n]*([0-9]+)")
    # fail-closed：解析不出就当失败（否则格式变化会让本用例静默变成永远绿）
    message(FATAL_ERROR "无法从报告解析 numErrors：\n${_report_text}")
endif()
set(_num_errors "${CMAKE_MATCH_1}")
string(REGEX MATCH "\"numWarnings\"[ \t\r\n]*:[ \t\r\n]*([0-9]+)" _w "${_report_text}")
set(_num_warnings "${CMAKE_MATCH_1}")
string(REGEX MATCH "\"numInfos\"[ \t\r\n]*:[ \t\r\n]*([0-9]+)" _i "${_report_text}")
set(_num_infos "${CMAKE_MATCH_1}")

if(_expect_positive)
    if(NOT _num_errors EQUAL 0)
        message(FATAL_ERROR
            "官方校验器报 ${_num_errors} 个 error（进程退出码 ${_val_rc}）\n${_val_err}\n完整报告：${_report}")
    endif()
    # 通过：打印判据（Warning / Info 一并可见，但**不作为门禁** —— 例如 `UNUSED_OBJECT`
    # 提示我们导出的 TEXCOORD_0 当前材质未使用，属设计选择而非规范错误）
    message(STATUS "glTF 外部校验通过：numErrors=0 numWarnings=${_num_warnings} numInfos=${_num_infos}")
else()
    if(_num_errors LESS 1)
        message(FATAL_ERROR
            "元用例失败：故意写坏（POSITION 越界）后校验器仍报 **0 error** ⇒ 判据可能已退化成空转"
            "（校验器没真在跑？报告解析恒真？）\n完整报告：${_report}")
    endif()
    message(STATUS "元用例通过：故意写坏 POSITION ⇒ 校验器报 numErrors=${_num_errors}（判据非空转）")
endif()
message(STATUS "样本与报告：${_asset_path}")
