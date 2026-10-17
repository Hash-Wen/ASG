#include <catch2/catch_test_macros.hpp>

#include <asg/app/trackball_settings.h>
// ⚠️ 必须显式引入 `Window` 完整定义：`trackball_settings.h` 经 `ui/pointer_event.h` 看到
// `observer_ptr<Window> window_`，其内联成员一旦被实例化就需要完整类型（同
// `src/app/trackball_settings.cpp:3` 与 `tests/app/trackball_settings_test.cpp` 的既有处理）。
#include <asg/app/window.h>
#include <asg/config/block_names.h>
#include <asg/config/configuration.h>
#include <asg/config/settings.h>
#include <asg/io/logger.h>
#include <asg/state/render_settings.h>

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

// 判据固化（`V6.16` `C5` = `CHANGELOG` `C98`）：把设计页 §7 的判据做成**对每个已登记块自动生效**
// 的通用套件 —— 被测对象 = `config` 域机制本体（`settings.h` / `configuration.h` /
// `block_names.h` + `io/json_input.h`）。
//
// 为什么值得单开一个文件：判据 1 / 4 / 5 在此之前是"**每个块各写一遍**断言"（`render` 在
// `settings_test.cpp`、`trackball` 在 `trackball_settings_test.cpp`）⇒ **新增一个块时漏写判据
// 是完全可能的，而且看不出来**（测试照样全绿）。这里把它改成两件事：
//   ① **判据体 = 模板函数**（按块跑；块只提供"样本"—— 样本与断言的分离点见下）；
//   ② **块清单与 `k_block_names` 用 `static_assert` 锁死** ⇒ 新增块必须同时进两份清单，
//      否则**编译失败**（比"记得补测试"可靠 —— 判据固化真正要的不是"多一条断言"，是"不许漏"）。
//
// ⚠️ 通用性的上限（有意）：判据体只做**与字段无关**的断言（段文本级 + 不生效/不静默），
//    字段级的逐键断言仍留在各块的专属测试里（那里知道字段名，断言更具体）。两者不冲突：
//    这里保证"每个块都被判据覆盖过"，那里保证"这个块的每个字段都对"。

namespace
{

// ---------------------------------------------------------------------------
// 最小捕获 logger：判据 4 的三支都要求"**warn** + 不生效"，而"到底有没有 warn"只能捕获下来看
// （库不带 `CaptureLogger` ⇒ 本文件自带一份，与各测试文件自带 `TypedBlock` 同款手法）。
// ⚠️ `Logger::instance()` 是**进程级**可变单例 ⇒ 用 RAII 守卫，异常路径（Catch2 的断言失败）
//    也会还原 —— 否则后续测试的输出会被悄悄吞掉。
// ---------------------------------------------------------------------------
class CaptureLogger : public asg::Inherit<asg::Logger, CaptureLogger>
{
public:
    const char* class_name() const noexcept override { return "CaptureLogger"; }

    bool has_message(std::string_view needle) const
    {
        for (const std::string& message : messages_)
        {
            if (message.find(needle) != std::string::npos)
            {
                return true;
            }
        }
        return false;
    }

protected:
    ~CaptureLogger() override = default;

    void debug_implementation(const std::string_view&) override {}
    void info_implementation(const std::string_view&) override {}
    // warn / error / fatal 都收（`level` 用基类默认的 `Info` ⇒ warn 及以上都会走到这里）。
    void warn_implementation(const std::string_view& message) override { messages_.emplace_back(message); }
    void error_implementation(const std::string_view& message) override { messages_.emplace_back(message); }
    void fatal_implementation(const std::string_view& message) override { messages_.emplace_back(message); }

private:
    std::vector<std::string> messages_;
};

class LoggerGuard
{
public:
    LoggerGuard()
    {
        previous_ = asg::Logger::instance();
        capture_ = CaptureLogger::create();
        asg::Logger::instance() = capture_;
    }

    LoggerGuard(const LoggerGuard&) = delete;
    LoggerGuard& operator=(const LoggerGuard&) = delete;

    ~LoggerGuard() { asg::Logger::instance() = previous_; }

    // 判据 4 的"**不静默**"断言：捕获里有没有含 `needle` 的告警。
    [[nodiscard]] bool warned_about(std::string_view needle) const { return capture_->has_message(needle); }

private:
    asg::ref_ptr<asg::Logger> previous_;
    asg::ref_ptr<CaptureLogger> capture_;
};

// ---------------------------------------------------------------------------
// 块样本：每个已登记块提供四样东西，判据体据此做**与字段无关**的断言。
//   ① `sample()` / `changed()`：一组非默认值、以及**只改一个键**的另一组（判据 1）；
//   ② `defaults()`：块内成员默认值（判据 4c 的"保持默认"基准）；
//   ③ `wrong_type` / `unknown_key`：两段"坏输入"（判据 4c / 4b）；
//   ④ `unregistered_name`：真实段名的**一个错拼**（判据 4a —— 用错拼而非 `bogus`，因为
//      "把段名拼错"才是这条判据真实要防的失败模式）。
// ---------------------------------------------------------------------------
template<typename Block>
struct JudgedBlock;

template<>
struct JudgedBlock<asg::RenderSettings>
{
    static constexpr std::string_view name = "render";
    static constexpr std::string_view wrong_type = R"({"sample_count":"four"})";
    static constexpr std::string_view unknown_key = R"({"no_such_key":1})";
    static constexpr std::string_view unregistered_name = "renderr";

    static asg::RenderSettings defaults() { return asg::RenderSettings{}; }

    static asg::RenderSettings sample()
    {
        return asg::RenderSettings{.sample_count = 4, .prep_workers = 2, .upload_budget_per_frame = 8};
    }

    static asg::RenderSettings changed()
    {
        asg::RenderSettings block = sample();
        block.sample_count = 2; // 只改这一个键
        return block;
    }
};

template<>
struct JudgedBlock<asg::TrackballSettings>
{
    static constexpr std::string_view name = "trackball";
    static constexpr std::string_view wrong_type = R"({"zoom_scale":"fast"})";
    static constexpr std::string_view unknown_key = R"({"zoom_mim_distance_ratio":0.5})"; // 拼错
    static constexpr std::string_view unregistered_name = "trackbal";

    static asg::TrackballSettings defaults() { return asg::TrackballSettings{}; }

    static asg::TrackballSettings sample()
    {
        return asg::TrackballSettings{.rotate_button_mask = asg::BUTTON_MASK_2,
                                      .pan_button_mask = asg::BUTTON_MASK_1,
                                      .zoom_button_mask = asg::BUTTON_MASK_3,
                                      .zoom_scale = 2.5f,
                                      .supports_throw = false,
                                      .zoom_min_distance_ratio = 0.25f};
    }

    static asg::TrackballSettings changed()
    {
        asg::TrackballSettings block = sample();
        block.zoom_scale = 0.5f; // 只改这一个键
        return block;
    }
};

// ⚠️ **判据清单 ↔ 名字表锁死**（本文件的"牙齿"）：新增配置块必须同时进 `k_block_names` 与这里。
inline constexpr std::array k_judged_names{
    JudgedBlock<asg::RenderSettings>::name,
    JudgedBlock<asg::TrackballSettings>::name,
};

static_assert(k_judged_names.size() == asg::k_block_names.size(),
              "新增配置块后必须在本文件补一组判据样本（判据固化：不许有块逃过判据）");
static_assert(JudgedBlock<asg::RenderSettings>::name == std::string_view{asg::RenderSettings::k_options_name});
static_assert(JudgedBlock<asg::TrackballSettings>::name == std::string_view{asg::TrackballSettings::k_options_name});

// 段文本 = 机制的中间表示 ⇒ 与字段无关的比较都落在它上面。
template<typename Block>
std::string text_of(const Block& block)
{
    auto settings = asg::Settings::create();
    settings->set(block);
    return settings->find_block_text(Block::k_options_name).value_or("<missing>");
}

// 把 `extra`（形如 `{"k":v}`）的成员并进 `base`（形如 `{...}`）。**有意只用字符串拼接**：
// 测试的依赖面里没有 rapidjson（它被 PIMPL 封在 io 的 .cpp 里），而判据关心的是"段里多了一个
// 键"这件事，不是 JSON 排版。
std::string splice_member(std::string_view base, std::string_view extra)
{
    const std::string_view base_inner = base.substr(1, base.size() - 2);
    std::string text{"{"};
    text += extra.substr(1, extra.size() - 2); // 去掉 extra 的外层花括号
    if (!base_inner.empty())
    {
        text += ",";
        text += base_inner;
    }
    text += "}";
    return text;
}

// 段文本里**第一个键名**（块自己写出来的文本 ⇒ 该键必然是这个块认识的键）。
// 用途：判据 4d 要造"**已知**键 + `null`"这种输入，而"知道键名"是块专属知识 —— 从文本里取，
// 判据体就不必为每个块再维护一份键名清单。
std::string first_key_of(std::string_view block_text)
{
    const std::size_t open_quote = block_text.find('"');
    const std::size_t colon = block_text.find(':', open_quote);
    if (open_quote == std::string_view::npos || colon == std::string_view::npos || colon <= open_quote + 1)
    {
        return {};
    }
    return std::string{block_text.substr(open_quote + 1, colon - open_quote - 2)};
}

// ---------------------------------------------------------------------------
// 判据体（**按块跑**）。
// ---------------------------------------------------------------------------
template<typename Block>
void run_judgement()
{
    using Sample = JudgedBlock<Block>;
    const std::string block_name{Block::k_options_name};

    // ---- 判据 1：往返（字节级）+ must-differ --------------------------------
    auto layer = asg::Settings::create();
    REQUIRE_FALSE(layer->find<Block>().has_value()); // 判据 3/5 的元断言：空链**不**静默回默认值

    layer->set(Sample::sample());
    const auto sample_text = layer->find_block_text(block_name);
    REQUIRE(sample_text.has_value());
    REQUIRE_FALSE(sample_text->empty());

    const auto loaded = layer->find<Block>();
    REQUIRE(loaded.has_value());

    // 真往返：读回来的值再写一遍 ⇒ 段文本必须**字节级**相同（键序由写端决定 ⇒ 确定性）。
    REQUIRE(text_of(*loaded) == *sample_text);

    // must-differ：只改一个键 ⇒ 文本必须不同（防"相等"这一侧恒真假通过）。
    REQUIRE(text_of(Sample::changed()) != *sample_text);

    // ---- 判据 4a：**段名未知**（错拼）⇒ warn + 不生效 -----------------------
    {
        LoggerGuard guard;
        auto configuration = asg::Configuration::create();
        configuration->add_from_text(
            asg::SettingsSource::File,
            "{\"" + block_name + "\":" + *sample_text + ",\"" + std::string{Sample::unregistered_name} + "\":{\"x\":1}}");

        // 正例（名字对）收下；错拼的名字**不进**任何层 ⇒ 不可能生效。
        REQUIRE(configuration->section_count(asg::SettingsSource::File) == 1);
        REQUIRE(configuration->sections(asg::SettingsSource::File).count(block_name) == 1);
        REQUIRE(configuration->sections(asg::SettingsSource::File).count(std::string{Sample::unregistered_name}) == 0);
        REQUIRE(guard.warned_about(std::string{Sample::unregistered_name})); // **不静默**
    }

    // ---- 判据 4b：**段内键未知** ⇒ warn + 不生效 ---------------------------
    {
        LoggerGuard guard;
        auto with_unknown = asg::Settings::create();
        with_unknown->set_block_text(block_name, splice_member(*sample_text, Sample::unknown_key));

        const auto loaded_with_unknown = with_unknown->find<Block>();
        REQUIRE(loaded_with_unknown.has_value());
        // 反向断言（"生效值等于不写该键"）：多出来的键对结果**逐字节无影响**。
        REQUIRE(text_of(*loaded_with_unknown) == *sample_text);
        REQUIRE(guard.warned_about("未被块识别")); // **不静默**（正是拼错键名的失败模式）
    }

    // ---- 判据 4c：**类型不符** ⇒ warn + 该键保持块内默认值 ------------------
    {
        LoggerGuard guard;
        auto wrong = asg::Settings::create();
        wrong->set_block_text(block_name, std::string{Sample::wrong_type});

        const auto loaded_wrong = wrong->find<Block>();
        REQUIRE(loaded_wrong.has_value());
        // 段里只有那一个（类型错的）键 ⇒ 读回来的块应当**逐键等于块内默认值**。
        REQUIRE(text_of(*loaded_wrong) == text_of(Sample::defaults()));
        REQUIRE((guard.warned_about("类型不符") || guard.warned_about("形状不符"))); // **不静默**
    }

    // ---- 判据 4d：**已知键**写 `null` ⇒ 视为缺失，且**不得**被误报成"未识别的键" ----
    // （这一支是 `C98` 顺带修的一处真误报：`JsonInput::match_property_name` 原先在 null 分支
    //   直接返回、**不记已认领** ⇒ 该键会落进 `unconsumed_keys()` ⇒ 同一个键报两遍、且第二遍
    //   说的是"未识别"。把 null 与"拼错键名"混为一谈，正是告警最容易被忽略的失效方式。）
    {
        LoggerGuard guard;
        const std::string known_key = first_key_of(*sample_text);
        REQUIRE_FALSE(known_key.empty());

        auto with_null = asg::Settings::create();
        with_null->set_block_text(block_name, "{\"" + known_key + "\":null}");

        const auto loaded_with_null = with_null->find<Block>();
        REQUIRE(loaded_with_null.has_value());
        REQUIRE(text_of(*loaded_with_null) == text_of(Sample::defaults())); // null ⇒ 视为缺失
        REQUIRE(guard.warned_about("显式 null"));                            // 值约定 §4.2-3：须 warn
        REQUIRE_FALSE(guard.warned_about("未被块识别"));                     // 但它**不是**未知键
    }
}

} // namespace

TEST_CASE("config 判据固化：对每个已登记块自动跑判据 1 / 4 / 5", "[config][judgement]")
{
    // 判据清单里的每个名字都必须是**已登记**段名（清单与名字表锁死的运行期那一半；
    // 编译期那一半 = 上面的 `static_assert`）。
    for (const std::string_view name : k_judged_names)
    {
        REQUIRE(asg::Settings::is_block_name_known(name));
    }

    SECTION("render（state::RenderSettings）")
    {
        run_judgement<asg::RenderSettings>();
    }

    SECTION("trackball（app::TrackballSettings）")
    {
        run_judgement<asg::TrackballSettings>();
    }
}
