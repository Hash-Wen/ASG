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
include(CTest)
if(BUILD_TESTING)
    add_test(NAME pls_tests COMMAND pls_tests)
    set_tests_properties(pls_tests PROPERTIES TIMEOUT 30)
endif()
