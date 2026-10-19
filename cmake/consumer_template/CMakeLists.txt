# ===========================================================================
# asg 消费方工程模板 / asg consumer project template
#
# 用法：把本目录整个拷进你的工程（或按需摘取本文件），把工程名 `my_app` 与源文件
#       换成你自己的。依赖：**只用 asg 的 install 产物**，不需要 asg 源码树。
#
#   cmake -S . -B build -DCMAKE_PREFIX_PATH="<asg install 前缀>"
#   cmake --build build --config Debug
#   ./build/bin/Debug/my_app
#
# ⚠️ 本模板把**三条已实测踩过的坑**固化在下面（每条都写了原因）——别删那些块。
#     三条坑的完整记录：docs/decisions/backlog.md 2026-09-11 条；
#     CHANGELOG「asg 包导出」「asg_data_bridge 包导出」两节。
# ===========================================================================
cmake_minimum_required(VERSION 3.24)
project(my_app LANGUAGES CXX)            # ← 改成本工程名

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# 坑 ①：消费方**必须**带 /utf-8（MSVC）
#
# asg 公共头文件是 UTF-8 且含中文注释。MSVC 默认按**本机代码页**解读无 BOM 源文件，
# CJK 字节对可能被解出末尾反斜杠 → **行连接**，把下一行吞掉（表现为报错行号比实际
# 少几行，极难排查）。GCC/Clang 默认即 UTF-8，无需设置。
# ---------------------------------------------------------------------------
if(MSVC)
    add_compile_options(/utf-8)
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ---------------------------------------------------------------------------
# 依赖：asg（+ 可选 asg_data_bridge）
# ---------------------------------------------------------------------------
find_package(asg CONFIG REQUIRED)
# 需要读 obj/gltf/图片时再打开（它自身会 find_dependency(asg, assimp)）：
# find_package(asg_data_bridge CONFIG REQUIRED)

# 变量齐备性断言（照 C3「干净消费方探针」的做法）：包配置一旦漏暴露这两个变量，
# 这里立刻报错，而不是让下面的 copy_directory 拿空路径去报一个难定位的错。
foreach(_asg_var asg_SHADER_DIR asg_RUNTIME_DIR)
    if(NOT DEFINED ${_asg_var})
        message(FATAL_ERROR "asg-config.cmake 未暴露 ${_asg_var}（见 asg_scene_graph/cmake/asg-config.cmake.in）")
    endif()
endforeach()

add_executable(my_app main.cpp)          # ← 改成本工程的源文件
target_link_libraries(my_app PRIVATE asg::scenegraph)
# target_link_libraries(my_app PRIVATE asg_data_bridge::asg_data_bridge)

# ---------------------------------------------------------------------------
# shader 契约资产：运行期按 **exe 同目录** 的 shaders/ 解析
#   - 路径来源：asg-config.cmake 暴露的 asg_SHADER_DIR（= <prefix>/share/asg/shaders）
#   - 不部署 ⇒ 运行期找不到 shader（外部 shader 接入轨会直接失败）
#   - 也可用显式 API 覆盖：asg::set_shader_root()（见 docs/reference/env_variables.md；
#     ⚠️ 原 `ASG_SHADER_PATH` 环境变量已删除）
# ---------------------------------------------------------------------------
add_custom_command(TARGET my_app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${asg_SHADER_DIR}"
        "$<TARGET_FILE_DIR:my_app>/shaders"
)

# ---------------------------------------------------------------------------
# 坑 ②：运行期 DLL —— **整目录拷贝** asg_RUNTIME_DIR
#
# 不能用 $<TARGET_RUNTIME_DLLS:> 替代：它**不递归**，只给**直接链接**的 DLL；
# 而 asg.dll 自身还依赖 vcpkg 的 glfw3.dll 等。漏了会在**加载期**直接失败：
#   Windows 0xC0000135 STATUS_DLL_NOT_FOUND —— **没有任何可读报错**，极难排查。
# （若你的工程也用 vcpkg，VCPKG_APPLOCAL_DEPS 会处理一部分；本步是幂等兜底。）
# 注意：asg_RUNTIME_DIR 含 $<CONFIG>，只能用于 add_custom_command 一类生成器上下文。
# ---------------------------------------------------------------------------
add_custom_command(TARGET my_app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${asg_RUNTIME_DIR}"
        "$<TARGET_FILE_DIR:my_app>"
)

# ---------------------------------------------------------------------------
# 坑 ③：多配置生成器的「未安装配置」—— 模板无需修，但**别去覆盖它**
#
# 安装布局按配置分目录（bin/<配置>/、lib/<配置>/），install(EXPORT) **只为实际安装过的
# 配置**写 IMPORTED_LOCATION / IMPORTED_IMPLIB。而 VS 生成器默认含 MinSizeRel /
# RelWithDebInfo → 以这些配置配置时生成期直接失败：
#   IMPORTED_IMPLIB not set for imported target "asg::scenegraph" configuration "MinSizeRel"
# 触发需两条件同时满足：① 走 find_package（而非 add_subdirectory）；② 用 vcpkg toolchain。
#
# asg 的包配置已自动兜底：给导入目标挂 **MAP_IMPORTED_CONFIG_<配置> 目标属性**
# （⚠️ CMAKE_MAP_IMPORTED_CONFIG_<配置> **变量**方式实测无效——目标早已创建，set 太晚）。
# 所以：**不要**在消费方再手动设置同名变量/属性去「修」它，会覆盖掉正确的回退映射。
# ---------------------------------------------------------------------------
