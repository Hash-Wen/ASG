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

add_library(asg_data_bridge SHARED
    src/model.cpp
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
)
