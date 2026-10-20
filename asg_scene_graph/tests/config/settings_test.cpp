#include <catch2/catch_test_macros.hpp>

#include <asg/config/block_names.h>
#include <asg/config/settings.h>
#include <asg/state/render_settings.h>

#include <optional>
#include <string>
#include <string_view>

// 被测头文件：include/asg/config/settings.h（+ config/block_names.h）
// 本文件覆盖：
//   1. `derive()` 派生一层**不污染父层**（设计页判据 3：覆盖只写子层）
//   2. `find_block_text` 沿链上溯 + **整链缺失 = 失败**（判据 3 的元断言：防"取默认值"假通过）
//   3. `has_block` / `clear_block` 只作用于本层（"覆盖"与"继承"的判别点）
//   4. 名字表：编译期查重 + `SettingBlock` concept 正/负例 + 段名合法性（判据 4 的依据）

namespace
{
// 反面样本：**有短名但没进表**（模拟"新块忘了登记"）⇒ `SettingBlock` 必须不满足。
struct UnregisteredBlock
{
    static constexpr const char* k_options_name = "unregistered";
};

// 类型化往返用块（`C2`）：段名借用已登记的 `"render"`（本文件不进真实 `RenderSettings`）。
struct TypedBlock
{
    static constexpr const char* k_options_name = "render";

    int32_t count = 1;
    std::string label = "default";

    void read(asg::Input& input)
    {
        input.read("count", count);
        input.read("label", label);
    }

    void write(asg::Output& output) const
    {
        output.write("count", count);
        output.write("label", label);
    }
};
} // namespace

TEST_CASE("config/settings.h derive 派生一层不污染父层", "[config][settings][derive]")
{
    auto root = asg::Settings::create();
    root->set_block_text("render", R"({"sample_count":4})");

    auto child = root->derive();
    child->set_block_text("render", R"({"sample_count":8})");

    const auto root_value = root->find_block_text("render");
    const auto child_value = child->find_block_text("render");

    REQUIRE(root_value.has_value());
    REQUIRE(child_value.has_value());
    REQUIRE(*root_value == std::string{R"({"sample_count":4})"});
    REQUIRE(*child_value == std::string{R"({"sample_count":8})"});

    SECTION("链方向单向：子层持父层，父层不反持子层")
    {
        REQUIRE(root->parent() == nullptr);
        REQUIRE(child->parent().get() == root.get());
    }

    SECTION("派生不搬本层的段（继承靠上溯，不靠拷贝）")
    {
        REQUIRE(child->block_count() == 1);
        REQUIRE(root->block_count() == 1);
    }
}

TEST_CASE("config/settings.h find 沿链上溯且整链缺失即失败", "[config][settings][find]")
{
    auto root = asg::Settings::create();
    auto middle = root->derive();
    auto leaf = middle->derive();

    SECTION("值只在链根时，叶子也能读到（这就是继承）")
    {
        root->set_block_text("render", "root");
        REQUIRE(leaf->find_block_text("render") == std::optional<std::string>{"root"});
    }

    SECTION("近层压过远层（优先级 = 链的深度）")
    {
        root->set_block_text("render", "root");
        middle->set_block_text("render", "middle");
        REQUIRE(leaf->find_block_text("render") == std::optional<std::string>{"middle"});
    }

    SECTION("整条链都没有 ⇒ 失败（不得静默回落到任何默认值）")
    {
        REQUIRE_FALSE(leaf->find_block_text("render").has_value());
        REQUIRE_FALSE(root->find_block_text("render").has_value());
    }
}

TEST_CASE("config/settings.h has_block / clear_block 只作用于本层", "[config][settings][layer]")
{
    auto root = asg::Settings::create();
    root->set_block_text("render", "root");
    auto child = root->derive();

    // 子层没显式设过 ⇒ 本层无，但 find 能继承读到。
    REQUIRE(root->has_block("render"));
    REQUIRE_FALSE(child->has_block("render"));
    REQUIRE(child->find_block_text("render") == std::optional<std::string>{"root"});

    // 子层覆盖 ⇒ 父层逐位不变。
    child->set_block_text("render", "child");
    REQUIRE(child->has_block("render"));
    REQUIRE(root->find_block_text("render") == std::optional<std::string>{"root"});

    // 清掉本层 ⇒ 重新看到父层的值（不是"清成默认值"）。
    child->clear_block("render");
    REQUIRE_FALSE(child->has_block("render"));
    REQUIRE(child->find_block_text("render") == std::optional<std::string>{"root"});
}

TEST_CASE("config/block_names.h 名字表与 SettingBlock 把关", "[config][block_names][concept]")
{
    // --- 编译期：表内查重 ---------------------------------------------------
    STATIC_REQUIRE(asg::block_names_unique());

    // --- 编译期：concept 正/负例 --------------------------------------------
    STATIC_REQUIRE(asg::HasOptionsName<asg::RenderSettings>);
    STATIC_REQUIRE(asg::SettingBlock<asg::RenderSettings>); // 已登记 ✓
    STATIC_REQUIRE_FALSE(asg::SettingBlock<UnregisteredBlock>); // 漏登记 ⇒ 挡下
    // 根本没有 `k_options_name` 的类型必须**不硬错**地判 false（见 block_names.h 的 if constexpr 说明）。
    STATIC_REQUIRE_FALSE(asg::SettingBlock<int>);
    STATIC_REQUIRE_FALSE(asg::SettingBlock<std::string>);

    // --- 运行期：段名合法性（判据 4「未知段名」的现成判别依据）-----------------
    REQUIRE(asg::Settings::is_block_name_known("render"));
    REQUIRE_FALSE(asg::Settings::is_block_name_known("no_such_block"));

    // --- 表里不留"过期名字"（编译期查不出的那条，钉在单测里）-------------------
    // 当前两项：`render`（`state::RenderSettings`）+ `trackball`（`app::TrackballSettings`，`C93`）。
    REQUIRE(asg::k_block_names.size() == 2);
    REQUIRE(asg::k_block_names[0] == std::string_view{"render"});
    REQUIRE(asg::k_block_names[1] == std::string_view{"trackball"});
}

TEST_CASE("config/settings.h set<T> / find<T> 类型化往返（C2）", "[config][settings][typed]")
{
    auto root = asg::Settings::create();

    // 整条链都没有该段 ⇒ nullopt（**不静默回落到默认值**）。
    REQUIRE_FALSE(root->find<TypedBlock>().has_value());

    TypedBlock block;
    block.count = 7;
    block.label = "from_code";
    root->set(block);

    const auto loaded = root->find<TypedBlock>();
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->count == 7);
    REQUIRE(loaded->label == std::string{"from_code"});

    // 写入的确实是**文本层**（段名 = `k_options_name`），可被 `find_block_text` 观察到。
    REQUIRE(root->find_block_text("render") == std::optional<std::string>{R"({"count":7,"label":"from_code"})"});
}

TEST_CASE("config/settings.h 逐键合并：原始输入层只设部分键", "[config][settings][typed][inherit]")
{
    auto root = asg::Settings::create(); // 默认层（完整块）
    TypedBlock base;
    base.count = 1;
    base.label = "from_base"; // ⚠️ 故意 ≠ TypedBlock 的成员默认值，使断言有判别力
    root->set(base);

    auto cli = root->derive(); // CLI 层：只给了 count（模拟原始输入）
    cli->set_block_text("render", R"({"count":99})");

    const auto merged = cli->find<TypedBlock>();
    REQUIRE(merged.has_value());
    REQUIRE(merged->count == 99);
    // 逐键继承：label 来自**默认层**。若实现退化为"整段取最近层"，这里会得到
    // TypedBlock 的成员默认值 "default" ⇒ 本断言即该语义细化的牙齿。
    REQUIRE(merged->label == std::string{"from_base"});
}

TEST_CASE("config/settings.h RenderSettings 块往返（X6）+ 链空 = 块内默认值", "[config][settings][render]")
{
    // --- 零扰动哨兵 ---------------------------------------------------------
    // 链为空 / 链上没有 `"render"` 段 ⇒ 消费者回**块内成员默认值**；这三个值就是
    // `V6.4`（1×）/ `M3a`（自动 worker）/ `M3b`（不限额度）的"关"档 ⇒ 零扰动是构造性的。
    const asg::RenderSettings defaults{};
    REQUIRE(defaults.sample_count == 1);
    REQUIRE(defaults.prep_workers == 0);
    REQUIRE(defaults.upload_budget_per_frame == 0);

    auto root = asg::Settings::create();
    REQUIRE_FALSE(root->find<asg::RenderSettings>().has_value()); // 不静默回落到默认值

    // --- 往返：整段写 → 逐字段读回 ------------------------------------------
    // `JsonOutput` 用 `std::map` 收集 ⇒ 键序**字典序**（与块的书写顺序无关）⇒ 可做字节级断言。
    root->set(asg::RenderSettings{.sample_count = 4, .prep_workers = 2, .upload_budget_per_frame = 8});
    // v7 `C19`/`C20`：`render` 段新增 `gpu_cull` / `bench` / `dg_info`（默认 false）⇒ 期望文本同步。
    // v7 `C19`/`C20`：`render` 段新增 `gpu_cull` / `bench` / `dg_info`（默认 0）。⚠️ 配置层无 bool
    // ⇒ 以 `int8_t` 0/1 落盘（同 `trackball` 的 `supports_throw`）。
    REQUIRE(root->find_block_text("render") ==
            std::optional<std::string>{R"({"bench":0,"dg_info":0,"gl_modern_path":0,"gpu_cull":0,"prep_workers":2,"sample_count":4,"upload_budget_per_frame":8})"});

    const auto loaded = root->find<asg::RenderSettings>();
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->sample_count == 4);
    REQUIRE(loaded->prep_workers == 2);
    REQUIRE(loaded->upload_budget_per_frame == 8);

    SECTION("must-differ：改一个键 ⇒ 文本必须不同（防\"相等\"假通过）")
    {
        auto other = asg::Settings::create();
        other->set(asg::RenderSettings{.sample_count = 2});
        REQUIRE(other->find_block_text("render") != root->find_block_text("render"));
    }

    SECTION("逐键合并：上层只给一个键 ⇒ 其余键来自下层（非块内默认值）")
    {
        auto cli = root->derive();
        cli->set_block_text("render", R"({"sample_count":2})");
        const auto merged = cli->find<asg::RenderSettings>();
        REQUIRE(merged.has_value());
        REQUIRE(merged->sample_count == 2);
        REQUIRE(merged->prep_workers == 2);            // 来自下层（≠ 块内默认 0 ⇒ 有判别力）
        REQUIRE(merged->upload_budget_per_frame == 8); // 同上
    }
}
