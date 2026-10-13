cmake_minimum_required(VERSION 3.24)

# ---------------------------------------------------------------------------
# asg_data_bridge —— **占位仓**（v6「桥出局」，2026-10-12）
#
# 本目录**故意不产出任何 target、不编译任何源文件、不做 install / export**。
# 它只保留"数据桥"这个仓的位置、以及将来重构的落点。
#
# 原实现（已摘除）：
#   include/asg/db/{assimp_reader_writer,read_image,write_image}.h
#   src/{assimp_reader_writer,read_image,write_image,stb_image_impl,stb_image_write_impl}.cpp
#   cmake/asg_data_bridge-config.cmake.in  + 本仓自带的 vcpkg.json / CMakePresets.json
#   （= assimp 模型导入（obj/gltf/glb/fbx/dae/…）+ stb 图片读写，静态库、命名空间 asg::db）
#
# 摘除后各项能力的**现落点**：
#   · 模型加载       → 库内原生 `GltfReaderWriter`（glTF 强绑定；obj/fbx 等非 glTF 暂无入口）
#   · HDR 环境图读入 → 库内 `asg::read_hdr`（asg_scene_graph/include/asg/io/image_file.h）
#   · RGBA8 PNG 落盘 → 库内 `asg::write_png`（同上）
#   · 贴图解码       → 库内 src/io/image_codec.cpp（stb 在库内的唯一实例化点）
#
# 为什么保留目录而不是删掉：
#   ① 总集顶层仍 `add_subdirectory(asg_data_bridge)` ⇒ 本文件必须存在（否则 configure 直接失败）；
#   ② "第 5 仓 = 数据桥"的仓位置与重启落点保留，重启时在此恢复 CMake 定义即可。
#
# ⚠️ 请**不要**在这里加 target 或 install 规则：一旦本仓产出 `asg_data_bridge` target，
#    下游 examples / verification 就会出现"链接了一个空库"的伪依赖。要用某项能力，
#    直接按上面的"现落点"链 `asg::scenegraph` 或用库内公共 API。
#
# 重启条件与取舍见 docs/decisions/backlog.md「数据桥」条；摘除记档见 CHANGELOG.md。
# ---------------------------------------------------------------------------
project(asg_data_bridge
        VERSION 0.1.0
        DESCRIPTION "ASG 数据桥（占位仓 —— 实现已摘除，见本文件头注释）"
        LANGUAGES NONE)

message(STATUS "asg_data_bridge：占位仓（v6「桥出局」，2026-10-12）—— 不产出 target；能力落点见本文件头注释")
