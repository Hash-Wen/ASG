// ---------------------------------------------------------------------------
// 测 include/asg/core/metadata.h + asset.h（D93，2026-09-18）。
//
// D93 四件事（本文件即其验收）：
//   ① `Metadata` **不再是 `Object`** —— 宿主独占的基础部件（`unique_ptr`）：不是场景图
//      对象、不进工厂、不被遍历、不带"自己的元数据"；遮蔽陷阱与 A8 两难一并消失；
//   ②③ 元数据只挂在 **`Asset` 派生**（= 会被写出到 glTF 的资产对象）上 —— 见「挂载点清单」；
//   ④ 公开面收口：元数据操作**必须显式**经容器（`asset->get_or_create_metadata()->...`）；
//      `Object` 上不再有 set_object / object / ref_object / remove_object / set_value / get_value。
//
// 覆盖面：
//   1. 挂载点清单（谁带 extras / 谁不带）+ 惰性 + 写路径收紧；
//   2. 显式 API 全表：keys / has_key / size / empty / entry / ref_entry / kind / get_entry<T>
//      / add_entry（**仅新增**）/ set_entry（**upsert**）/ remove(key) / remove(keys) / clear
//      / snapshot / assign；
//   3. 值域（只 `Value` 家族）+ 扩展槽（`kind="JSON"`）；
//   4. 内容比较（修 TF8）+ extras 落盘 round-trip（ascii）；
//   5. 宿主克隆 / 拷贝赋值的深拷贝语义（`unique_ptr` ⇒ 共享在编译期就不可能）；
//   6. 锁纪律回归（M3.5）：删值路径不在持锁期间跑析构 + 并发取强引用。
// ---------------------------------------------------------------------------

#include <asg/core/array.h> // Vec3Array：值域边界的"Data 但非 Value"样本
#include <asg/core/copy_op.h>
#include <asg/core/metadata.h>
#include <asg/core/object.h>
#include <asg/core/objects.h>
#include <asg/core/value.h>
#include <asg/io/ascii_input.h>
#include <asg/io/ascii_output.h>
#include <asg/io/object_factory.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/state/image.h>
#include <asg/state/light.h>
#include <asg/state/material.h>
#include <asg/state/sampler.h>

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace
{
// 未特化 `ValueKindTraits` 的自定义类型 ⇒ `value_kind() == nullptr` ⇒ 不可作元数据值。
struct Unsupported
{
    int x = 0;
};

// 扩展槽用类型：**只有特化 `ValueKindTraits` 之后**才进入值域（见下）。
struct Jsonish
{
    int x = 0;
};
} // namespace

// 扩展槽（提案 1 约束③）：自定义 T 特化 `ValueKindTraits` 即入值域。此处标签取 `"JSON"`，
// 真实场景由该 T 自己提供 `to_json`/`from_json`。⚠️ 必须在**首次实例化之前**声明。
template<>
struct asg::ValueKindTraits<Jsonish>
{
    static constexpr const char* kind() noexcept { return "JSON"; }
};

TEST_CASE("core/metadata.h 挂载点清单：只有会被写出到 glTF 的资产对象带 extras", "[core][metadata][asset]")
{
    // ① 需要 extras 的（`Asset` 派生）——**惰性**：未写时容器不存在。
    auto node = asg::Group::create();
    REQUIRE(node->metadata() == nullptr);
    REQUIRE_FALSE(node->has_metadata());
    REQUIRE(asg::Geometry::create()->metadata() == nullptr); // Geometry : Node ✓
    REQUIRE(asg::Material::create()->metadata() == nullptr); // glTF `materials[]` 有自己的 extras
    REQUIRE(asg::Image::create()->metadata() == nullptr);    // glTF `images[]` / `textures[]`
    REQUIRE(asg::Sampler::create()->metadata() == nullptr);  // glTF `samplers[]`
    REQUIRE(asg::PointLight::create()->metadata() == nullptr); // `Light : Node`（D88）⇒ 白拿 ✓

    // 写路径（**非虚**方法：只有 `Asset` 派生类型有）——取用即建、永不返回 null。
    REQUIRE(node->get_or_create_metadata() != nullptr);
    REQUIRE(node->has_metadata());
    REQUIRE(node->metadata()->empty());

    // ② 不携带的：数据载体 / 容器 / 机制 —— `Object::metadata()` 恒 nullptr。
    //   （`Value<T>` 尤其重要：它是 extras 的**内容**，自己再背一份元数据毫无意义。）
    REQUIRE(asg::Object::create()->metadata() == nullptr);
    REQUIRE(asg::Value<int>::create(1)->metadata() == nullptr);
    REQUIRE(asg::Vec3Array::create()->metadata() == nullptr);
    REQUIRE(asg::Objects::create()->metadata() == nullptr);
    //（`IoOptions` / `Window` / `Viewer` 等运行时宿主同样不携带；`IoOptions` 见 tests/io/io_options_test.cpp。）
}

TEST_CASE("core/metadata.h 显式 API：keys / has_key / add_entry / set_entry / remove / clear",
          "[core][metadata]")
{
    asg::Metadata md; // 栈对象 ✓ —— 它不再是 `Object`，无需 ref_ptr / 工厂 / 计数

    REQUIRE(md.empty());
    REQUIRE(md.size() == 0u);
    REQUIRE(md.keys().empty());

    // --- 写入：`add_entry` **仅新增**（键已存在 ⇒ false 且**不动原值**）...
    REQUIRE(md.add_entry("b", 2));
    REQUIRE(md.add_entry("a", 1));
    REQUIRE(md.add_entry("c", 3));
    REQUIRE_FALSE(md.add_entry("a", 99));
    int a = 0;
    REQUIRE(md.get_entry("a", a));
    REQUIRE(a == 1); // 原值未被覆盖

    // ...`set_entry` **upsert**（存在则覆写、不存在则新建）
    REQUIRE(md.set_entry("a", 11));
    REQUIRE(md.get_entry("a", a));
    REQUIRE(a == 11);
    REQUIRE(md.set_entry("d", 4));
    REQUIRE(md.size() == 4u);

    // --- 枚举：`keys()` 字典序（底层 map 有序 ⇒ 次序确定，便于落盘与断言）
    REQUIRE(md.keys() == std::vector<std::string>{"a", "b", "c", "d"});
    REQUIRE(md.has_key("c"));
    REQUIRE_FALSE(md.has_key("z"));

    // --- 读：`entry()` 裸指针（出锁即失效）/ `ref_entry()` 锁内强引用 / `kind()`
    REQUIRE(md.entry("a") != nullptr);
    REQUIRE(md.entry("z") == nullptr);
    REQUIRE(md.ref_entry("a") != nullptr);
    REQUIRE(md.ref_entry("z") == nullptr);
    REQUIRE(std::string(md.kind("a")) == "SCALAR/INT32");
    REQUIRE(md.kind("z") == nullptr);

    // --- 删除：单条返回"是否删掉"，批量返回**实际删除数**
    REQUIRE(md.remove("a"));
    REQUIRE_FALSE(md.remove("a"));
    REQUIRE(md.size() == 3u);
    REQUIRE(md.remove(std::vector<std::string>{"b", "c", "zzz"}) == 2u); // 不存在的键不计入
    REQUIRE(md.size() == 1u);
    REQUIRE(md.keys() == std::vector<std::string>{"d"});

    md.clear();
    REQUIRE(md.empty());
}

TEST_CASE("core/metadata.h 值域收窄 + 扩展槽：只接受 Value 家族", "[core][metadata]")
{
    asg::Metadata md;

    // ① `Data` 但**不是** `Value`（Array 家族 `value_kind()` 为 nullptr）：拒绝。
    REQUIRE_FALSE(md.add_entry("array", asg::ref_ptr<asg::Data>{asg::Vec3Array::create()}));
    REQUIRE_FALSE(md.set_entry("array2", asg::ref_ptr<asg::Data>{asg::Vec3Array::create()}));
    REQUIRE_FALSE(md.has_key("array"));
    REQUIRE_FALSE(md.has_key("array2"));

    // ② 空值：拒绝。
    REQUIRE_FALSE(md.add_entry("empty", asg::ref_ptr<asg::Data>{}));

    // ③ `Value<T>` 但 T 无 `ValueKindTraits`：拒绝（闭集的内部边界）。
    REQUIRE_FALSE(md.set_entry("custom", asg::Value<Unsupported>::create(Unsupported{})));

    // ④ 值域内：接受（`ref_ptr<Value<T>>` 走 `ref_ptr<Data>` 重载；裸值走模板重载）。
    REQUIRE(md.add_entry("ref", asg::IntValue::create(1)));
    REQUIRE(md.add_entry("bare", 2));
    REQUIRE(md.add_entry("text", "hello")); // const char* → Value<std::string>
    REQUIRE(md.size() == 3u);

    // ⑤ 扩展槽生效：特化 `ValueKindTraits` 后即可入值域、且带自有标签。
    REQUIRE(md.add_entry("json", asg::Value<Jsonish>::create(Jsonish{1})));
    REQUIRE(md.add_entry("json_bare", Jsonish{2}));
    REQUIRE(std::string(md.kind("json")) == "JSON");
    REQUIRE(std::string(md.kind("json_bare")) == "JSON");

    // ⑥ `assign` 同样过值域校验：域外/空条目**被剔除**（fail-closed，不因"来自内部"而放行）。
    std::map<std::string, asg::ref_ptr<asg::Data>> entries;
    entries.emplace("ok", asg::IntValue::create(9));
    entries.emplace("array", asg::Vec3Array::create());
    entries.emplace("empty", asg::ref_ptr<asg::Data>{});
    asg::Metadata other;
    other.assign(std::move(entries));
    REQUIRE(other.size() == 1u);
    REQUIRE(other.has_key("ok"));
    REQUIRE_FALSE(other.has_key("array"));
    REQUIRE_FALSE(other.has_key("empty"));
}

TEST_CASE("core/metadata.h kind：值自带显式类型标签（EXT_structural_metadata 风格）", "[core][metadata]")
{
    asg::Metadata md;
    REQUIRE(md.add_entry("boolean", true));
    REQUIRE(md.add_entry("int32", 1));
    REQUIRE(md.add_entry("uint64", static_cast<uint64_t>(1)));
    REQUIRE(md.add_entry("float32", 1.0f));
    REQUIRE(md.add_entry("float64", 1.0));
    REQUIRE(md.add_entry("string", "s"));
    REQUIRE(md.add_entry("vec3", asg::vec3(1.0f, 2.0f, 3.0f)));
    REQUIRE(md.add_entry("mat4", asg::mat4{}));
    REQUIRE(md.add_entry("blob", asg::block64{}));

    const auto kind_is = [&md](const char* key, const char* expected) {
        const char* k = md.kind(key);
        return k != nullptr && std::string(k) == expected;
    };
    REQUIRE(kind_is("boolean", "BOOLEAN"));
    REQUIRE(kind_is("int32", "SCALAR/INT32"));
    REQUIRE(kind_is("uint64", "SCALAR/UINT64"));
    REQUIRE(kind_is("float32", "SCALAR/FLOAT32"));
    REQUIRE(kind_is("float64", "SCALAR/FLOAT64"));
    REQUIRE(kind_is("string", "STRING"));
    REQUIRE(kind_is("vec3", "VEC3/FLOAT32"));
    REQUIRE(kind_is("mat4", "MAT4/FLOAT32"));
    REQUIRE(kind_is("blob", "BLOB/64"));

    REQUIRE(md.kind("absent") == nullptr); // 键不存在 ⇒ nullptr（不是空串）
}

TEST_CASE("core/metadata.h compare 已升级为内容比较（TF8）", "[core][metadata]")
{
    asg::Metadata lhs;
    asg::Metadata rhs;

    // 同键 **同内容**、但值对象是**两个不同实例** ⇒ 内容比较下相等。
    //（拆分前的"指针值比较"在这条上会判**不等** ⇒ 本断言正是 TF8 的机器证明。）
    REQUIRE(lhs.add_entry("k", 7));
    REQUIRE(rhs.add_entry("k", 7));
    REQUIRE(lhs.entry("k") != rhs.entry("k"));
    REQUIRE(lhs.compare(rhs) == 0);

    // 内容不同 ⇒ 不等，且反向自洽。
    REQUIRE(rhs.set_entry("k", 8));
    REQUIRE(lhs.compare(rhs) != 0);
    REQUIRE(rhs.compare(lhs) == -lhs.compare(rhs));

    // 同键、**kind 不同** ⇒ 按标签定序（"SCALAR/INT32" < "STRING"）。
    REQUIRE(rhs.set_entry("k", "7"));
    REQUIRE(lhs.compare(rhs) == -1);
    REQUIRE(rhs.compare(lhs) == 1);

    // 键序优先；键数少者在前。
    asg::Metadata extra;
    REQUIRE(extra.add_entry("a", 1));
    REQUIRE(extra.add_entry("b", 2));
    REQUIRE(lhs.compare(extra) == 1); // "k" > "a"
}

TEST_CASE("core/metadata.h extras round-trip：值域 + kind + 内容经 ascii 完整往返",
          "[core][metadata][serialize][round_trip]")
{
    asg::Metadata src;
    const asg::vec3 direction(1.0f, -2.5f, 3.0f);
    REQUIRE(src.add_entry("count", 7));
    REQUIRE(src.add_entry("scale", 0.25f));
    REQUIRE(src.add_entry("flag", true));
    REQUIRE(src.add_entry("name", "extras"));
    REQUIRE(src.add_entry("dir", direction));

    // 写端：`Metadata` 是**普通成员方法**（已非 `Object` ⇒ 无虚 read/write、不进对象图）。
    // 真实落盘（glTF `extras`）由写出器遍历 `keys()` + `entry()`/`kind()` 生成 JSON；
    // 此处直接往返以验证"内容 + 标签"可无损重建。
    std::ostringstream oss;
    asg::AsciiOutput out(oss);
    src.write(out);

    std::istringstream iss(oss.str());
    asg::AsciiInput in(iss, asg::ObjectFactory::instance());
    asg::Metadata dst;
    dst.read(in);

    // ① 条目数与**每条的 kind 标签**（流自描述 ⇒ 读回可校验）。
    REQUIRE(dst.size() == 5u);
    const auto kind_is = [&dst](const char* key, const char* expected) {
        const char* k = dst.kind(key);
        return k != nullptr && std::string(k) == expected;
    };
    REQUIRE(kind_is("count", "SCALAR/INT32"));
    REQUIRE(kind_is("scale", "SCALAR/FLOAT32"));
    REQUIRE(kind_is("flag", "BOOLEAN"));
    REQUIRE(kind_is("name", "STRING"));
    REQUIRE(kind_is("dir", "VEC3/FLOAT32"));

    // ② **类型化**读回（不靠形状推断）。
    int count = 0;
    REQUIRE(dst.get_entry("count", count));
    REQUIRE(count == 7);
    float scale = 0.0f;
    REQUIRE(dst.get_entry("scale", scale));
    REQUIRE(scale == 0.25f);
    bool flag = false;
    REQUIRE(dst.get_entry("flag", flag));
    REQUIRE(flag);
    std::string name;
    REQUIRE(dst.get_entry("name", name));
    REQUIRE(name == "extras");
    asg::vec3 dir;
    REQUIRE(dst.get_entry("dir", dir));
    REQUIRE(dir == direction);

    // ③ **整表内容比较**（content compare ⇒ 这条断言才成立）。
    REQUIRE(dst.compare(src) == 0);
}

TEST_CASE("core/metadata.h 宿主克隆 / 拷贝赋值：元数据深拷贝（容器独占）", "[core][metadata]")
{
    auto src = asg::Group::create();
    auto value = asg::IntValue::create(7);
    src->get_or_create_metadata()->add_entry("k", value);
    REQUIRE(src->metadata()->size() == 1u);

    // 克隆：`Group::clone` → 拷贝构造 → `Asset(rhs, copyop)` 深拷贝内容。
    //（容器**不可能共享** —— `unique_ptr<Metadata>` 与 `Metadata` 的删除拷贝构造
    //  把它变成了**编译期**不变量；此处验证的是"内容确实被复制"。）
    auto clone = src->clone(asg::CopyOp{}).cast<asg::Group>();
    REQUIRE(clone != nullptr);
    REQUIRE(clone.get() != src.get());
    REQUIRE(clone->has_metadata());
    REQUIRE(clone->metadata() != src->metadata());
    REQUIRE(clone->metadata()->size() == 1u);
    int cloned = 0;
    REQUIRE(clone->metadata()->get_entry("k", cloned));
    REQUIRE(cloned == 7);
    // 无 CloneOp 映射时值对象按引用共享（浅拷贝语义，与拆分前一致）。
    REQUIRE(clone->metadata()->entry("k") == value.get());

    // 两容器独立：改克隆体不动源。
    REQUIRE(clone->get_or_create_metadata()->remove("k"));
    REQUIRE(clone->metadata()->empty());
    REQUIRE(src->metadata()->size() == 1u);

    // 拷贝赋值：**整表替换**（目标侧原有键一并消失）。
    auto dst = asg::Group::create();
    REQUIRE(dst->get_or_create_metadata()->add_entry("keep", 9));
    *dst = *src;
    REQUIRE(dst->metadata()->size() == 1u);
    REQUIRE_FALSE(dst->metadata()->has_key("keep"));
    REQUIRE(dst->metadata()->has_key("k"));
}

namespace
{
// 探针值：析构时**回调同一宿主的容器**。用于证明四条"删值"路径（覆写 / remove / clear /
// assign）都不在**持锁期间**跑析构 —— 若在锁内，回调会重入同一把非递归 `std::mutex`
//（实测更坏：重入改 `std::map` 会破坏结构，进程异常终止）⇒ **本用例"能跑完"就是判据**。
struct ReentrantValue : asg::Value<int>
{
    asg::Metadata* host = nullptr;

    ~ReentrantValue() override
    {
        if (host != nullptr)
        {
            host->set_entry("reentered", asg::Value<int>::create(1));
        }
    }
};

asg::ref_ptr<ReentrantValue> make_reentrant(asg::Metadata* host)
{
    // 非 Inherit 类型（同 copy_op_test 的 Duplicate）：受控 new + ref_ptr 接管。
    asg::ref_ptr<ReentrantValue> value{new ReentrantValue};
    value->host = host;
    return value;
}
} // namespace

TEST_CASE("core/metadata.h 删值路径不在持锁期间跑析构（值析构可回调本容器）", "[core][metadata]")
{
    // ① 覆写（set_entry 的替换分支）
    {
        asg::Metadata md;
        REQUIRE(md.add_entry("k", asg::ref_ptr<asg::Data>{make_reentrant(&md)}));
        REQUIRE(md.set_entry("k", asg::Value<int>::create(1)));
        REQUIRE(md.has_key("reentered"));
        REQUIRE(md.size() == 2u); // "k" + "reentered"
    }

    // ② remove(key)
    {
        asg::Metadata md;
        REQUIRE(md.add_entry("k", asg::ref_ptr<asg::Data>{make_reentrant(&md)}));
        REQUIRE(md.remove("k"));
        REQUIRE(md.has_key("reentered"));
    }

    // ③ remove(keys)（批量）
    {
        asg::Metadata md;
        REQUIRE(md.add_entry("k", asg::ref_ptr<asg::Data>{make_reentrant(&md)}));
        REQUIRE(md.remove(std::vector<std::string>{"k"}) == 1u);
        REQUIRE(md.has_key("reentered"));
    }

    // ④ clear（整表）
    {
        asg::Metadata md;
        REQUIRE(md.add_entry("k", asg::ref_ptr<asg::Data>{make_reentrant(&md)}));
        md.clear();
        REQUIRE(md.has_key("reentered"));
    }
}

TEST_CASE("core/metadata.h 并发：ref_entry 的查找+取强引用在同一临界区", "[core][metadata]")
{
    asg::Metadata md;
    REQUIRE(md.add_entry("k", asg::Value<int>::create(0)));

    constexpr int iterations = 2000;
    std::atomic<int> refs_taken{0};

    // 写者：反复覆写 / 删除 ⇒ 旧值可能在读者手里，随时可能归零销毁。
    std::thread writer([&md] {
        for (int i = 0; i < iterations; ++i)
        {
            md.set_entry("k", asg::Value<int>::create(i));
            md.remove("k");
        }
        md.set_entry("k", asg::Value<int>::create(iterations)); // 终态：键存在（供断言）
    });

    // 读者：只经 `ref_entry()` 取强引用（锁内 +1）。旧实现把 `+1` 放在锁外 ⇒ 这里会 UAF。
    std::thread reader([&md, &refs_taken] {
        for (int i = 0; i < iterations; ++i)
        {
            auto held = md.ref_entry("k");
            if (held)
            {
                ++refs_taken;
            }
        }
    });

    writer.join();
    reader.join();

    // 判据 1（主）：跑到这里 = 全程未崩溃（无 UAF / 无撕裂）。
    // 判据 2：终态自洽 —— 存活的强引用指向有效 `Value<int>`。
    REQUIRE(md.size() <= 1u);
    const asg::Data* value = md.entry("k");
    REQUIRE(value != nullptr);
    REQUIRE(value->cast<asg::Value<int>>() != nullptr);
    REQUIRE(value->reference_count() >= 1u);
    INFO("reader took " << refs_taken.load() << " references"); // 信息性：不与调度耦合
}
