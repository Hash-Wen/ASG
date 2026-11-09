// ---------------------------------------------------------------------------
// core 体积账 + 挂载点不变量（D93，2026-09-18）。
//
// ① **编译期不变量**（比字节数更硬的判据）：元数据只挂在"会被写出到 glTF 的资产对象"上
//    ⇒ 用 `std::is_base_of_v<Asset, T>` 把清单**钉进类型系统**；
// ② **运行期台账**：`sizeof` 实测（`planning/auxiliary_split.md` §3.1 明文要求
//    "实现前用 sizeof 实测并把数字写进验收" —— 这里把数字每次打印出来当台账）。
// ---------------------------------------------------------------------------

#include <asg/core/array.h>
#include <asg/core/asset.h>
#include <asg/core/data.h>
#include <asg/core/metadata.h>
#include <asg/core/object.h>
#include <asg/core/objects.h>
#include <asg/core/value.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/nodes/node.h>
#include <asg/state/image.h>
#include <asg/state/light.h>
#include <asg/state/material.h>
#include <asg/state/sampler.h>

#include <catch2/catch_test_macros.hpp>

#include <map>
#include <mutex>
#include <string>
#include <type_traits>

// --- ① 挂载点清单（编译期）---------------------------------------------------
// 需要的：节点系（含 `Light`：D88 已改场景图节点）+ 材质 / 贴图 / 采样器。
static_assert(std::is_base_of_v<asg::Asset, asg::Node>, "Node 必须是 Asset");
static_assert(std::is_base_of_v<asg::Asset, asg::Group>, "Group 经 Node 是 Asset");
static_assert(std::is_base_of_v<asg::Asset, asg::Geometry>, "Geometry 经 Node 是 Asset");
static_assert(std::is_base_of_v<asg::Asset, asg::Light>, "Light 经 Node 是 Asset（D88）");
static_assert(std::is_base_of_v<asg::Asset, asg::Material>, "Material 必须带 extras");
static_assert(std::is_base_of_v<asg::Asset, asg::Image>, "Image 必须带 extras");
static_assert(std::is_base_of_v<asg::Asset, asg::Sampler>, "Sampler 必须带 extras");
// 不需要的：数据载体 / 容器 / 基类本身 —— 一个字节都不付。
static_assert(!std::is_base_of_v<asg::Asset, asg::Object>, "Object 不带 extras");
static_assert(!std::is_base_of_v<asg::Asset, asg::Data>, "Data 不带 extras");
static_assert(!std::is_base_of_v<asg::Asset, asg::Value<int>>, "Value 是 extras 的内容，不是载体");
static_assert(!std::is_base_of_v<asg::Asset, asg::Vec3Array>, "Array 是顶点数据载体");
static_assert(!std::is_base_of_v<asg::Asset, asg::Objects>, "Objects 是容器");

TEST_CASE("core 体积账：元数据只让资产对象付一个指针", "[core][footprint]")
{
    // 硬断言（有语义、可移植）：`Asset` 相对 `Object` 只多**两样**东西 ——
    //   ① `unique_ptr<Metadata>`（一个指针，D93：extras 载体）
    //   ② `block128 uuid_`（16 B，D95 §7.1：稳定身份 ⇒ 导出时可去重、跨会话稳定）
    // ⇒ **数据载体（`Value<T>` / `Array*` / `Data`）一个字节都不付**这条仍然成立。
    REQUIRE(sizeof(asg::Asset) == sizeof(asg::Object) + sizeof(void*) + sizeof(asg::block128));
    // `Node` 多**一个 `Mask`（8 B）**：v5 能力线「可见性剪枝」（2026-10-08，C37）的
    // 逐节点可见性位，对齐 `vsg::Node::mask`；判定/收窄在 `Inherit::accept` 的单点
    // 掩码门（`core/inherit.h`），节点只持数据。⇒ Node 自 2026-10-08 起**不再是零成员**，
    // 本行是那条增量的常驻台账（改大小必须改这里，且必须说清为什么）。
    REQUIRE(sizeof(asg::Node) == sizeof(asg::Asset) + sizeof(asg::Mask));

    // D93 第二例（2026-10-29）：观察者钩子从 `Object` 下移 `ObservableObject` ⇒
    // `Object` 只剩 vptr + ref_count_（2 个指针），不再为"每个对象"多付 hook 指针。
    REQUIRE(sizeof(asg::Object) == 2 * sizeof(void*));

    // 台账（每次运行都打印；数字即验收记录）。
    WARN("体积账（x64 Debug）：Object="
         << sizeof(asg::Object) << "B | Asset=" << sizeof(asg::Asset) << "B | Node=" << sizeof(asg::Node)
         << "B | Group=" << sizeof(asg::Group) << "B | Material=" << sizeof(asg::Material)
         << "B | Value<int>=" << sizeof(asg::Value<int>) << "B | Vec3Array=" << sizeof(asg::Vec3Array)
         << "B | Metadata=" << sizeof(asg::Metadata)
         << "B(其中 map=" << sizeof(std::map<std::string, asg::ref_ptr<asg::Data>>)
         << "B, mutex=" << sizeof(std::mutex) << "B)");
}
