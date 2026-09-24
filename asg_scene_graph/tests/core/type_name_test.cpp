// ---------------------------------------------------------------------------
// 测 include/asg/core/type_name.h（族 6 工具族补测，2026-09-04）。
//
// 当前覆盖：
//   1. 内置类型：无空格原生名原样保留，含空格展开名统一到 cstdint 别名
//      （MSVC 展开 unsigned char/short/int → uint8_t/uint16_t/uint32_t）；
//   2. asg 类型：去 "asg::" 前缀（含模板参数内的）；
//   3. 嵌套模板："> >" 归一为 ">>"，结果无空格、可作序列化 class_name。
// 注意断言值按 MSVC typeid 实测（GCC/Clang 侧同走 strip 后应一致）。
// ---------------------------------------------------------------------------

#include <asg/core/type_name.h>
#include <asg/core/value.h>

#include <catch2/catch_test_macros.hpp>

#include <string>

TEST_CASE("core/type_name.h 内置类型名", "[core][type_name]")
{
    // 无空格原生名不做替换。
    REQUIRE(asg::type_name<int>() == "int");
    REQUIRE(asg::type_name<float>() == "float");
    REQUIRE(asg::type_name<double>() == "double");
    REQUIRE(asg::type_name<bool>() == "bool");
    REQUIRE(asg::type_name<char>() == "char");

    // MSVC 下 typeid 把 cstdint 别名展开为含空格名，统一回 cstdint 别名。
    REQUIRE(asg::type_name<std::uint8_t>() == "uint8_t");   // unsigned char
    REQUIRE(asg::type_name<std::uint16_t>() == "uint16_t"); // unsigned short
    REQUIRE(asg::type_name<std::uint32_t>() == "uint32_t"); // unsigned int
}

TEST_CASE("core/type_name.h asg 类型与嵌套模板", "[core][type_name]")
{
    // 去命名空间限定。
    REQUIRE(asg::type_name<asg::Object>() == "Object");

    // 模板实例：参数内的 asg:: 一并去除。
    REQUIRE(asg::type_name<asg::Value<int>>() == "Value<int>");

    // 嵌套模板：MSVC typeid 的 "> >" 归一为 ">>"，保证结果无空格
    // （可被 ascii 序列化按 istream >> 分词整体读回）。
    REQUIRE(asg::type_name<asg::ref_ptr<asg::Value<float>>>() == "ref_ptr<Value<float>>");

    // 结果不应残留命名空间限定或编译器关键字前缀。
    const std::string name = asg::type_name<asg::ref_ptr<asg::Value<float>>>();
    REQUIRE(name.find("asg::") == std::string::npos);
    REQUIRE(name.find("class ") == std::string::npos);
}
