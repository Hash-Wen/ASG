# ---------------------------------------------------------------------------
# 单元测试
#
# 使用 Catch2 v3 测试框架（vcpkg 依赖），Catch2WithMain 自带 main 入口。
# ---------------------------------------------------------------------------

find_package(Catch2 CONFIG REQUIRED)

add_executable(pls_tests
    test_main.cpp
)

target_link_libraries(pls_tests PRIVATE
    pls::pls
    Catch2::Catch2WithMain
)

# 集成 CTest：注册 Catch2 测试，按标签过滤并支持并行运行。
#
# 注意：add_test 的 COMMAND 必须用生成器表达式 $<TARGET_FILE:...> 而非目标的裸名。
# 裸名在单配置生成器（Ninja/Make）下可被解析，但在多配置生成器（Visual Studio）下
# 无法定位到实际产物（产物位于 bin/<配置>/），ctest 会解析成 NOT_AVAILABLE 并报
# "Not Run"。用 $<TARGET_FILE:> 可让 CMake 直接填入该目标在当前配置下的完整路径。
include(CTest)
if(BUILD_TESTING)
    add_test(NAME pls_tests COMMAND $<TARGET_FILE:pls_tests>)
    set_tests_properties(pls_tests PROPERTIES TIMEOUT 30)
endif()
