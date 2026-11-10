# copy_runtime_deps.cmake —— 递归解析一个产物（exe / dll）的 DLL 依赖，并把
# **位于 SEARCH_DIRS 内**的那些拷到 OUT 目录。
#
# 为什么不用 `$<TARGET_RUNTIME_DLLS:target>` 就够了：
#   它只收集 **IMPORTED target** 及其 INTERFACE 传递闭包。而 vcpkg 的 assimp 只把
#   `assimp-vc143-mtx.dll` 本体暴露成 IMPORTED target，它真正的运行期依赖
#   （kubazip / poly2tri / pugixml / minizip / zd）**不是 CMake target** ⇒ 收集不到，
#   于是 asg_data_bridge.dll 一加载就 0xC0000135（无任何可读报错）。
#   `file(GET_RUNTIME_DEPENDENCIES)` 直接读 PE 导入表并递归，能抓到这些"隐式"依赖。
#
# 参数（-D 传入）：
#   DLL         待解析的产物绝对路径（POST_BUILD 时必然已存在）
#   OUT         拷贝目标目录（通常是 $<TARGET_FILE_DIR:...>）
#   SEARCH_DIRS 分号分隔的搜索目录（vcpkg 的 bin）；只拷这些目录里的 DLL，跳过 system32
cmake_minimum_required(VERSION 3.21)

if(NOT DEFINED DLL OR NOT EXISTS "${DLL}")
    message(FATAL_ERROR "copy_runtime_deps: DLL 不存在：'${DLL}'")
endif()
if(NOT DEFINED OUT)
    message(FATAL_ERROR "copy_runtime_deps: 缺少 OUT")
endif()

file(GET_RUNTIME_DEPENDENCIES
    LIBRARIES                  "${DLL}"
    RESOLVED_DEPENDENCIES_VAR  _resolved
    UNRESOLVED_DEPENDENCIES_VAR _unresolved
    DIRECTORIES                ${SEARCH_DIRS}
)

set(_copied 0)
foreach(_dep IN LISTS _resolved)
    get_filename_component(_dep_dir "${_dep}" DIRECTORY)
    set(_in_search FALSE)
    foreach(_sd IN LISTS SEARCH_DIRS)
        file(TO_CMAKE_PATH "${_sd}" _sd_norm)
        string(FIND "${_dep_dir}" "${_sd_norm}" _pos)
        if(_pos EQUAL 0)
            set(_in_search TRUE)
            break()
        endif()
    endforeach()

    if(_in_search)
        file(COPY "${_dep}" DESTINATION "${OUT}")
        math(EXPR _copied "${_copied} + 1")
    endif()
endforeach()

# 输出用英文：build 阶段的 message 经 MSBuild 管道会按本机代码页显示，
# UTF-8 中文会乱码（configure 阶段则正常）。项目其它 CMake 中文均在 configure 段。
message(STATUS "copy_runtime_deps: copied ${_copied} DLL(s) -> ${OUT}")

# 未解析项绝大多数是 Windows 的 API-set / 系统转发 DLL（api-ms-win-* / ext-ms-* /
# AzureAttest* 之类）—— 属于系统侧，不影响运行。这里过滤掉，只报真正可疑的，
# 否则一次构建会刷出上千个名字，把有用的告警淹没。
set(_suspicious "")
foreach(_u IN LISTS _unresolved)
    if(NOT _u MATCHES "^(api-ms-win|ext-ms-|AzureAttest|HvsiFileTrust|PdmUtilities|wpaxholder)")
        list(APPEND _suspicious "${_u}")
    endif()
endforeach()
if(_suspicious)
    message(WARNING "copy_runtime_deps: unresolved dependencies (please check): ${_suspicious}")
endif()
