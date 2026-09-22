# ---------------------------------------------------------------------------
# 单元测试
#
# 使用 Catch2 v3（vcpkg manifest），Catch2WithMain 自带 main 入口。
# 组织与 tag/命名规范详见本目录 README.md（新增测试文件前先读）。
#
# 源文件按 tests/<域>/*.cpp 收集（一级子目录 = 被测域）：
#   - 目录 = 被测域（core/maths/nodes/state/io/ui/app）；backend 域依赖 DG
#     设备/窗口环境，不设单测（走 examples/manual 验证）。
#   - 文件 = 被测头文件面，命名 <被测文件>_test.cpp。
#   - 起步阶段每个文件先实现一个代表性用例（TEST_CASE），随深化按需增补。
#   - 如日后新增 helpers/ 公共测试工具目录（非纯测试 TU），请改为显式源列表
#     或把工具实现放进 helper 头文件，避免被 GLOB 误收进测试二进制。
# ---------------------------------------------------------------------------

find_package(Catch2 CONFIG REQUIRED)

file(GLOB test_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*/*.cpp")

add_executable(pls_tests ${test_sources})

target_link_libraries(pls_tests PRIVATE
    pls::pls
    Catch2::Catch2WithMain
)

# 多核编译（说明见 src/CMakeLists.txt）：25+ 个测试 TU 并行编译 + /FS 同步写 PDB。
if(MSVC)
    target_compile_options(pls_tests PRIVATE /MP /FS)
endif()

# 集成 CTest：同一 exe 以不同 Catch2 过滤参数注册分组（TestSpec 按 tag）：
#   pls_all  全量
#   pls_core 仅 [core]（后续模块按 [io] / [nodes] 等类推增补对应组）
# 用 ctest -R <组名> / ctest -N 挑选运行；也可直接运行
# pls_tests.exe "[core]" 等（TestSpec 语法见 README.md）。
#
# 注意：add_test 的 COMMAND 必须用生成器表达式 $<TARGET_FILE:...>，裸名在
# 多配置生成器（Visual Studio）下无法定位实际产物（产物在 bin/<配置>/）。
include(CTest)
if(BUILD_TESTING)
    add_test(NAME pls_all COMMAND $<TARGET_FILE:pls_tests>)
    add_test(NAME pls_core COMMAND $<TARGET_FILE:pls_tests> "[core]")
    add_test(NAME pls_io COMMAND $<TARGET_FILE:pls_tests> "[io]") # 首个 io 域测试（object_factory）
    add_test(NAME pls_nodes COMMAND $<TARGET_FILE:pls_tests> "[nodes]") # 首个 nodes 域测试（compute_bounds）
    set_tests_properties(pls_all pls_core pls_io pls_nodes PROPERTIES TIMEOUT 30)
endif()
