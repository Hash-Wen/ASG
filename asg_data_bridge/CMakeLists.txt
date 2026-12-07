# ---------------------------------------------------------------------------
# 数据桥（`asg_data_bridge`）—— **独立动态库**，对齐 VSG 的 `vsgXchange`。
#
# 定位（2026-10-20 用户口径）：
#   - ASG 主线**不依赖**本仓；只有需要"ASG 不支持的格式"的消费方（示例 / 工具）才链接；
#   - **格式分派**：`.gltf/.glb` → ASG 原生（`read_gltf`）；`.obj` → 本桥（`asg::db::read_model`）；
#   - **格式解析用 assimp**（历史就有、vcpkg 缓存仍在）⇒ 桥里不手写 OBJ 解析；
#   - **图像解码不在这里**：材质贴图走 ASG 的 `asg::read_image_file`（避免第二套 stb）。
#
# 历史：原桥用 assimp 支持 obj/gltf/glb/fbx/dae/3ds/ply/stl，2026-10-12「桥出局」整体摘除；
#   2026-10-20 重新起用，仍用 assimp，先验证 OBJ（见 README）。
# ---------------------------------------------------------------------------

find_package(assimp CONFIG REQUIRED)

# ---------------------------------------------------------------------------
# generic-osgb（王锐，OSGB 格式创始人）—— 零 OSG 依赖的 .osgb 读取层（MIT）。
# FetchContent 把源码拉到 `.build/_deps/`（**不进本仓 git**），增量构建不会每次重编。
# ⚠️ 静态库里的 wrapper 注册器（`RegisterWrapperProxy` 静态对象）必须 whole-archive
#    强链，否则链接器按"未引用"丢弃 ⇒ `loadRewrappers()` 空 ⇒ 读文件静默失败。
# ---------------------------------------------------------------------------
include(FetchContent)
# generic-osgb 的 `project(osgVerseGenericWrappers)` **未声明 LANGUAGES**（默认 C + CXX），
# 主项目 `project(asg LANGUAGES CXX)` 只启用 CXX ⇒ CMake 生成阶段报
# "No known features for C compiler"。这里显式启用 C（MSVC 自带 cl.exe，零成本）。
enable_language(C)

# 目录名用 `generic_osgb_v2`：之前失败的 `generic_osgb-src` 删不掉（Windows 占用），
# 换名避免与残留目录冲突（target 名仍是 generic-osgb 自己的 `osgVerseGenericReserializer`）。
# ⚠️ **必须钉 commit，不用 `master`**（2026-12-07）：跟随分支意味着"别人 clone 时拿到的代码"
#    与"你本机缓存的代码"可以不同 ⇒ 构建不可复现、CI 与本地会静默分叉。
#    `570c1e3`（2026-11-13，上游）是当前兼容的版本；升版本时同时看下面的 `core/` include 补丁。
FetchContent_Declare(generic_osgb_v2
    GIT_REPOSITORY https://gitee.com/xarray/generic-osgb.git
    GIT_TAG        570c1e3
)
FetchContent_MakeAvailable(generic_osgb_v2)

# ⚠️ **2026-11-24 补**：上游 master（commit `570c1e3`，2026-11-13）里
# `core/GenericReserializer.h` 用 `#include "GenericInputStream.h"`，而该头**就在 core/ 同目录**。
# 但本工程的增量构建会报 `C1083: 无法打开包括文件 "GenericInputStream.h"`（Debug 早先能编、
# Release 首次编失败）—— 属于上游 CMake 的 include 路径与源码结构不同步。
# 这里显式把 `core/` 加进该 target 的搜索路径，与源码结构对齐（不改上游文件）。
if(TARGET osgVerseGenericReserializer AND DEFINED generic_osgb_v2_SOURCE_DIR)
    target_include_directories(osgVerseGenericReserializer PRIVATE
        "${generic_osgb_v2_SOURCE_DIR}/core")
endif()

add_library(asg_data_bridge SHARED
    src/model.cpp
    src/osgb.cpp
    src/osgb_reader_writer.cpp
)

# 桥自己的导出宏（见 include/asg/db/export.h）：
#   PRIVATE  = 构建桥自身 → dllexport
#   INTERFACE = 消费方 → dllimport
target_compile_definitions(asg_data_bridge PRIVATE ASG_DB_BUILD_DLL)
target_compile_definitions(asg_data_bridge INTERFACE ASG_DB_USE_DLL)

target_include_directories(asg_data_bridge
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(asg_data_bridge
    PUBLIC asg::scenegraph
    PRIVATE assimp::assimp
    PRIVATE osgVerseGenericReserializer
)

# whole-archive：保住 generic-osgb 的静态注册器（见上方注释）。
if(MSVC)
    target_link_options(asg_data_bridge PRIVATE /WHOLEARCHIVE:osgVerseGenericReserializer)
else()
    target_link_options(asg_data_bridge PRIVATE
        -Wl,--whole-archive "$<TARGET_FILE:osgVerseGenericReserializer>" -Wl,--no-whole-archive)
endif()

# ---------------------------------------------------------------------------
# 运行期 DLL 部署（Windows，2026-11-09 补）
#
# `assimp::assimp` 是 **PRIVATE** 依赖 ⇒ 它不传播到消费方（`model_viewer` / `osgb_probe` /
# 任何外部使用者）的链接闭包，`$<TARGET_RUNTIME_DLLS:消费方>` **收集不到** assimp 及其
# 传递依赖（实测漏：assimp-vc143-mtd + kubazip / poly2tri / pugixml / minizip / zd）。
# 后果：运行时 `asg_data_bridge.dll` 一加载就 **0xC0000135（STATUS_DLL_NOT_FOUND）**，
# 且**没有任何可读报错** —— 进程秒退、日志空、退出码看似正常，极难排查。
#
# ⇒ 由桥自己把运行期 DLL 拷到输出目录（`bin/<配置>/`），一次解决所有消费方。
# 注意 `$<TARGET_RUNTIME_DLLS:...>` 只收 **IMPORTED SHARED target**（含其 INTERFACE 传递
# 闭包）；`osgVerseGenericReserializer` 是静态库，不会出现在这里。
# ---------------------------------------------------------------------------
if(WIN32)
    # ① 直接依赖（assimp 本体等 IMPORTED target）—— 快，但抓不到 assimp 的隐式依赖
    add_custom_command(TARGET asg_data_bridge POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_RUNTIME_DLLS:asg_data_bridge>
                $<TARGET_FILE_DIR:asg_data_bridge>
        COMMAND_EXPAND_LISTS
    )

    # ② 递归解析 PE 导入表，补齐 assimp 的传递依赖（kubazip / poly2tri / pugixml /
    #    minizip / zd）—— 它们不是 CMake target，① 抓不到。脚本见
    #    `cmake/copy_runtime_deps.cmake`（含完整背景说明）。
    #
    # ⚠️ **路径约定（vcpkg 的布局，别照直觉写）**：
    #   Debug   → `<triplet>/debug/bin`
    #   Release → `<triplet>/bin`        ← **没有 `release/` 子目录**！
    #   早前用 `$<IF:$<CONFIG:Debug>,debug,release>/bin`，Release 展开成不存在的
    #   `<triplet>/release/bin` ⇒ 一个 DLL 都拷不到 ⇒ Release 运行时 0xC0000135。
    if(DEFINED VCPKG_INSTALLED_DIR AND DEFINED VCPKG_TARGET_TRIPLET)
        add_custom_command(TARGET asg_data_bridge POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                    -D "DLL=$<TARGET_FILE:asg_data_bridge>"
                    -D "OUT=$<TARGET_FILE_DIR:asg_data_bridge>"
                    -D "SEARCH_DIRS=${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/$<$<CONFIG:Debug>:debug/>bin"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_runtime_deps.cmake"
            VERBATIM
        )
    endif()
endif()
