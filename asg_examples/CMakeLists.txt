# ---------------------------------------------------------------------------
# 示例程序（面向使用方演示 API 用法）
#
# 定位：**教学 / 演示**——每个示例展示 asg 的一类用法，将来会独立成工程（对齐 VSG
# 把示例放在独立仓 vsgExamples）。项目自身的**质量保障资产**（对拍回归 / 基准 /
# 排障工具）不在此列，见 ../asg_verification/（其 CMakeLists.txt 说明了两者的归属边界）。
#
# shader 部署：asg_deploy_shaders() 定义在顶层 CMakeLists.txt（与 asg_verification/ 共用），
# shader 源目录由 ASG_SHADER_SOURCE_DIR 指定（默认 resources/shaders）。
# ---------------------------------------------------------------------------

# M5 最小可用 Viewer：三行核心逻辑出窗渲染多 Geometry 场景树。
add_executable(viewer
    viewer/main.cpp
)
target_link_libraries(viewer PRIVATE asg::scenegraph)
asg_deploy_shaders(viewer)

# C5 棋盘格贴图：程序化生成 Array2D<ubvec4> 棋盘格 → Image → create_box 贴图 → 渲染。
# 验证「顶点 → 纹理 → 采样」端到端链路与 UV 方向。渲染后端由 -m 指定（默认 OpenGL）。
add_executable(checker_texture
    checker_texture/main.cpp
)
target_link_libraries(checker_texture PRIVATE asg::scenegraph)
asg_deploy_shaders(checker_texture)

# D2 数据桥验证：Options 挂 AssimpReaderWriter 读 .obj，验证「工程 → assimp 链接 →
# 扩展名分派 → 导入」链路。依赖 asg_data_bridge（独立工程，链接 assimp）。
add_executable(data_bridge_demo
    data_bridge_demo/main.cpp
)
target_link_libraries(data_bridge_demo PRIVATE asg::scenegraph asg_data_bridge)
asg_deploy_shaders(data_bridge_demo)
# 拷贝测试模型到运行目录，使示例默认 box.obj 可被找到。
add_custom_command(TARGET data_bridge_demo POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/data_bridge_demo/box.obj
        $<TARGET_FILE_DIR:data_bridge_demo>/box.obj
)

# D5 模型查看器：加载真实 obj（带 UV + 贴图），Trackball 控制查看。
# 依赖 asg_data_bridge（assimp 导入 + stb 贴图解码）。
add_executable(model_viewer
    model_viewer/main.cpp
)
target_link_libraries(model_viewer PRIVATE asg::scenegraph asg_data_bridge)
asg_deploy_shaders(model_viewer)
# 拷贝示例模型到运行目录的**子目录**，示例用相对路径读取。
# **V5.2.4 定案（2026-10-08）**：示例侧**弃用 female02**、不再按相对路径向桥仓取资产
# （旧写法 `../asg_data_bridge/resource/model/obj/female02` ⇒ 拆仓即断，也是耦合审计里唯一的豁免项）。
# 默认模型改用**同仓自带**的 `data_bridge_demo/box.obj` ⇒ 示例仓**零跨仓资产依赖**；
# 想看复杂模型：`model_viewer <你的.obj>`（路径由命令行给，见 main.cpp 用法）。
add_custom_command(TARGET model_viewer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
        $<TARGET_FILE_DIR:model_viewer>/model_viewer_demo
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/data_bridge_demo/box.obj
        $<TARGET_FILE_DIR:model_viewer>/model_viewer_demo/box.obj
)
