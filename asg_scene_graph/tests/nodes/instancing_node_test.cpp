// ---------------------------------------------------------------------------
// InstancingNode（v6 `V6.5` 步 2 = 路线 A：逐实例属性）—— 数据面单测。
//
// 覆盖范围（渲染面见 `asg_verification/scene_diff` 的等价性判据 + `gpu_instancing_*`）：
//   ① 实例数口径：三数组取**最小**（规范要求相等）、单数组、**全空 = 0**（不画）；
//   ② 原生 io（ascii）round-trip：三个逐实例数组 + 子节点完整恢复，`compare` 双向为 0；
//   ③ `clone`：子节点深拷贝、数组按引用共享。
// ---------------------------------------------------------------------------

#include <asg/core/array.h>
#include <asg/io/ascii_input.h>
#include <asg/io/ascii_output.h>
#include <asg/io/object_factory.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/instancing_node.h>
#include <asg/nodes/matrix_transform.h>

#include <catch2/catch_test_macros.hpp>

#include <sstream>

TEST_CASE("nodes 实例化节点：实例数口径（三数组取最小 / 单数组 / 全空）", "[nodes][instancing]")
{
    auto node = asg::InstancingNode::create();
    REQUIRE(node->instance_count() == 0u); // 全空：没有逐实例数据 ⇒ 不知道画几份 ⇒ 不画

    node->translations = asg::Vec3Array::create(4u, asg::vec3(1.0f, 2.0f, 3.0f));
    REQUIRE(node->instance_count() == 4u); // 只有一个数组也够（其余分量取单位值）

    node->rotations = asg::Vec4Array::create(3u, asg::vec4(0.0f, 0.0f, 0.0f, 1.0f));
    REQUIRE(node->instance_count() == 3u); // 不一致 ⇒ 取最小（绝不越界）

    node->scales = asg::Vec3Array::create(2u, asg::vec3(1.0f, 1.0f, 1.0f));
    REQUIRE(node->instance_count() == 2u);
    REQUIRE(std::string(node->class_name()) == "asg::InstancingNode");
}

TEST_CASE("nodes 实例化节点：ascii round-trip（三数组 + 子节点）与 clone",
          "[nodes][instancing][serialize][round_trip]")
{
    auto node = asg::InstancingNode::create();
    node->translations = asg::Vec3Array::create(2u, asg::vec3(1.0f, 0.0f, 0.0f));
    (*node->translations)[1u] = asg::vec3(0.0f, 2.0f, 0.0f);
    node->rotations = asg::Vec4Array::create(2u, asg::vec4(0.0f, 0.0f, 0.0f, 1.0f));
    (*node->rotations)[1u] = asg::vec4(0.0f, 0.0f, 0.7071068f, 0.7071068f); // 绕 Z 90°
    node->scales = asg::Vec3Array::create(2u, asg::vec3(1.0f, 1.0f, 1.0f));
    (*node->scales)[1u] = asg::vec3(2.0f, 2.0f, 2.0f);

    auto child = asg::MatrixTransform::create();
    child->add_child(asg::Geometry::create());
    node->add_child(child);

    // 写端：类名 + 内容（三个数组按**对象引用**写，与 `Geometry` 的四数组同款）。
    std::ostringstream oss;
    asg::AsciiOutput out(oss);
    out.write(node.get());

    // 读端：按类名经 ObjectFactory 创建（v6 `V6.5` 步 2 已注册本类型）。
    std::istringstream iss(oss.str());
    asg::AsciiInput in(iss, asg::ObjectFactory::instance());
    auto restored = in.read();
    REQUIRE(restored != nullptr);
    const auto dst = restored.cast<asg::InstancingNode>();
    REQUIRE(dst != nullptr);

    // ① 三数组 + 逐元素内容
    REQUIRE(dst->instance_count() == 2u);
    REQUIRE(dst->translations != nullptr);
    REQUIRE(dst->rotations != nullptr);
    REQUIRE(dst->scales != nullptr);
    REQUIRE((*dst->translations)[0u].x == 1.0f);
    REQUIRE((*dst->translations)[1u].y == 2.0f);
    REQUIRE((*dst->rotations)[1u].w == 0.7071068f);
    REQUIRE((*dst->scales)[1u].z == 2.0f);

    // ② 子节点（变换 → 几何）完整恢复
    REQUIRE(dst->children().size() == 1u);
    const auto child_restored = dst->children()[0]->cast<asg::MatrixTransform>();
    REQUIRE(child_restored != nullptr);
    REQUIRE(child_restored->children().size() == 1u);
    REQUIRE(child_restored->children()[0]->cast<asg::Geometry>() != nullptr);

    // ③ 双向 compare = 0（内容相等；`Data::compare` 走逐元素比较）
    REQUIRE(dst->compare(*node) == 0);
    REQUIRE(node->compare(*dst) == 0);

    // ④ clone 两档（asg 的 `CopyOp` 默认 = **浅拷贝** ⇒ 子对象原样返回；建表 + **预登记**才深拷贝）：
    //    浅档：子节点与数组**都是同一对象**（结构共享）；深档：子节点换成新对象、内容仍相等。
    const auto shallow = node->clone().cast<asg::InstancingNode>();
    REQUIRE(shallow != nullptr);
    REQUIRE(shallow->children().size() == 1u);
    REQUIRE(shallow->children()[0].get() == node->children()[0].get());
    REQUIRE(shallow->translations.get() == node->translations.get());
    REQUIRE(shallow->compare(*node) == 0);

    asg::CopyOp copyop;
    copyop.duplicate_ = asg::ref_ptr<asg::Duplicate>(new asg::Duplicate); // Duplicate 非 Inherit ⇒ 无 create
    copyop.duplicate_->insert(node->children()[0].get());                // 预登记空条目 ⇒ 命中时触发 clone
    const auto deep = node->clone(copyop).cast<asg::InstancingNode>();
    REQUIRE(deep != nullptr);
    REQUIRE(deep->children()[0].get() != node->children()[0].get());
    REQUIRE(deep->compare(*node) == 0);
}
