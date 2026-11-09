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
FetchContent_Declare(generic_osgb_v2
    GIT_REPOSITORY https://gitee.com/xarray/generic-osgb.git
    GIT_TAG        master
)
FetchContent_MakeAvailable(generic_osgb_v2)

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
