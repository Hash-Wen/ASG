# ---------------------------------------------------------------------------
# 示例程序
# ---------------------------------------------------------------------------

# M5 最小可用 Viewer：三行核心逻辑出窗渲染多 Geometry 场景树。
add_executable(viewer
    viewer/main.cpp
)
target_link_libraries(viewer PRIVATE pls::pls)

# 四后端对比：同一场景开四个窗口（D3D11/D3D12/OpenGL/Vulkan）并排渲染。
add_executable(multi_backend
    multi_backend/main.cpp
)
target_link_libraries(multi_backend PRIVATE pls::pls)
