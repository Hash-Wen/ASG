// ---------------------------------------------------------------------------
// core 体积账 + 挂载点不变量（D93，2026-09-18）。
//
// ① **编译期不变量**（比字节数更硬的判据）：元数据只挂在"会被写出到 glTF 的资产对象"上
//    ⇒ 用 `std::is_base_of_v<Asset, T>` 把清单**钉进类型系统**；
// ② **运行期台账**：`sizeof` 实测（`planning/auxiliary_split.md` §3.1 明文要求
//    "实现前用 sizeof 实测并把数字写进验收" —— 这里把数字每次打印出来当台账）。
// ---------------------------------------------------------------------------

#include <pls/core/array.h>
#include <pls/core/asset.h>
#include <pls/core/data.h>
#include <pls/core/metadata.h>
#include <pls/core/object.h>
#include <pls/core/objects.h>
#include <pls/core/value.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>
#include <pls/nodes/node.h>
#include <pls/state/image.h>
#include <pls/state/light.h>
#include <pls/state/material.h>
#include <pls/state/sampler.h>

#include <catch2/catch_test_macros.hpp>

#include <map>
#include <mutex>
#include <string>
#include <type_traits>

// --- ① 挂载点清单（编译期）---------------------------------------------------
// 需要的：节点系（含 `Light`：D88 已改场景图节点）+ 材质 / 贴图 / 采样器。
static_assert(std::is_base_of_v<pls::Asset, pls::Node>, "Node 必须是 Asset");
static_assert(std::is_base_of_v<pls::Asset, pls::Group>, "Group 经 Node 是 Asset");
static_assert(std::is_base_of_v<pls::Asset, pls::Geometry>, "Geometry 经 Node 是 Asset");
static_assert(std::is_base_of_v<pls::Asset, pls::Light>, "Light 经 Node 是 Asset（D88）");
static_assert(std::is_base_of_v<pls::Asset, pls::Material>, "Material 必须带 extras");
static_assert(std::is_base_of_v<pls::Asset, pls::Image>, "Image 必须带 extras");
static_assert(std::is_base_of_v<pls::Asset, pls::Sampler>, "Sampler 必须带 extras");
// 不需要的：数据载体 / 容器 / 基类本身 —— 一个字节都不付。
static_assert(!std::is_base_of_v<pls::Asset, pls::Object>, "Object 不带 extras");
static_assert(!std::is_base_of_v<pls::Asset, pls::Data>, "Data 不带 extras");
static_assert(!std::is_base_of_v<pls::Asset, pls::Value<int>>, "Value 是 extras 的内容，不是载体");
static_assert(!std::is_base_of_v<pls::Asset, pls::Vec3Array>, "Array 是顶点数据载体");
static_assert(!std::is_base_of_v<pls::Asset, pls::Objects>, "Objects 是容器");

TEST_CASE("core 体积账：元数据只让资产对象付一个指针", "[core][footprint]")
{
    // 硬断言（有语义、可移植）：`Asset` 相对 `Object` 只多**两样**东西 ——
    //   ① `unique_ptr<Metadata>`（一个指针，D93：extras 载体）
    //   ② `block128 uuid_`（16 B，D95 §7.1：稳定身份 ⇒ 导出时可去重、跨会话稳定）
    // ⇒ **数据载体（`Value<T>` / `Array*` / `Data`）一个字节都不付**这条仍然成立。
    REQUIRE(sizeof(pls::Asset) == sizeof(pls::Object) + sizeof(void*) + sizeof(pls::block128));
    // `Node` 不加数据成员（原样一个指针）。
    REQUIRE(sizeof(pls::Node) == sizeof(pls::Asset));

    // 台账（每次运行都打印；数字即验收记录）。
    WARN("体积账（x64 Debug）：Object="
         << sizeof(pls::Object) << "B | Asset=" << sizeof(pls::Asset) << "B | Node=" << sizeof(pls::Node)
         << "B | Group=" << sizeof(pls::Group) << "B | Material=" << sizeof(pls::Material)
         << "B | Value<int>=" << sizeof(pls::Value<int>) << "B | Vec3Array=" << sizeof(pls::Vec3Array)
         << "B | Metadata=" << sizeof(pls::Metadata)
         << "B(其中 map=" << sizeof(std::map<std::string, pls::ref_ptr<pls::Data>>)
         << "B, mutex=" << sizeof(std::mutex) << "B)");
}
