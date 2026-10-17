// ---------------------------------------------------------------------------
// 测 include/asg/io/io_options.h 与元数据的关系（D93，2026-09-18）。
//
// ⚠️ 本文件此前测的是 M2 的「`IoOptions` 预建元数据容器 + 解耦」—— **该行为已按 D93 撤销**：
//    元数据只挂在「会被写出到 glTF 的资产对象」（`Asset` 派生）上，而 `IoOptions` 是 io
//    运行时配置、明文"不进 glTF"（`target_format_mapping.md` §16.2）⇒ **不参与元数据**。
//    故本文件改为把该结论**钉住**（防回归）。
// ---------------------------------------------------------------------------

#include <asg/io/io_options.h>

#include <asg/core/copy_op.h>
#include <asg/core/metadata.h>
#include <asg/core/object.h>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("io/io_options.h 不参与元数据（D93：运行时配置不进 glTF）", "[io][io_options][metadata]")
{
    auto options = asg::IoOptions::create();

    // `Object` 的虚只读访问器恒为 nullptr —— `IoOptions` 不是 `Asset` ⇒ 无 extras 载体。
    REQUIRE(options->metadata() == nullptr);
    // 也没有写路径（`get_or_create_metadata()` 只存在于 `Asset` 派生类型上）——
    // 这一条是**编译期**保证，无法在运行期断言，故以注释记录。

    // 拷贝（含浅/深路径）同样不引入元数据。
    auto copy = options->clone(asg::CopyOp{}).cast<asg::IoOptions>();
    REQUIRE(copy != nullptr);
    REQUIRE(copy.get() != options.get());
    REQUIRE(copy->metadata() == nullptr);
}
