// glTF 往返 **R3**：把 `write_gltf` 的每条 warn 分类为"必须修 / 可接受（白名单 + 理由）"。
//
// 为什么需要这条：往返（read → write → read）的**静默丢信息**都表现为一条 warn。
// 只要 warn 不为零，"往返等价"就只是一个没人验过的说法 —— 这是 `gltf_roundtrip.md` §3 的 R3。
//
// 做法：临时替换 `Logger::instance()` 为计数实现（`Logger` 的 `*_implementation` 是纯虚钩子，
// 工程里已有 `StdLogger` 这个先例），把 warn 收集起来按资产分组断言。
// ⚠️ 必须**恢复**原来的 logger：其它用例也依赖它（Catch2 里用 RAII 守卫）。

#include <asg/core/array.h>
#include <asg/io/gltf.h>
#include <asg/io/logger.h>
#include <asg/nodes/geometry.h>
#include <asg/state/material.h>
#include <asg/state/sampler.h>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace
{

// 收集 warn/error 的 logger（info/debug 丢弃，避免刷屏）。
class CountingLogger : public asg::Inherit<asg::Logger, CountingLogger>
{
public:
    std::vector<std::string> warnings;
    std::vector<std::string> errors;

protected:
    void debug_implementation(const std::string_view&) override {}
    void info_implementation(const std::string_view&) override {}
    void warn_implementation(const std::string_view& message) override
    {
        warnings.emplace_back(message);
    }
    void error_implementation(const std::string_view& message) override
    {
        errors.emplace_back(message);
    }
    void fatal_implementation(const std::string_view& message) override
    {
        errors.emplace_back(message);
    }
};

// RAII：替换 logger，析构时恢复。
class LoggerSwap
{
public:
    explicit LoggerSwap(asg::ref_ptr<CountingLogger> replacement)
        : saved_(asg::Logger::instance())
    {
        asg::Logger::instance() = std::move(replacement);
    }
    ~LoggerSwap() { asg::Logger::instance() = saved_; }

    LoggerSwap(const LoggerSwap&) = delete;
    LoggerSwap& operator=(const LoggerSwap&) = delete;

private:
    asg::ref_ptr<asg::Logger> saved_;
};

// 列出资产根目录下所有 `.gltf`（与 assets_smoke_test 同口径）。
std::vector<std::filesystem::path> list_models(const std::filesystem::path& root)
{
    std::vector<std::filesystem::path> out;
    if (!std::filesystem::exists(root))
    {
        return out;
    }
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root))
    {
        if (!entry.is_regular_file())
        {
            continue;
        }
        const auto& path = entry.path();
        if (path.extension() == ".gltf")
        {
            out.push_back(path);
        }
    }
    return out;
}

// 已知且**已归类**的告警白名单：key = 告警开头的稳定片段，value = 为什么可以接受。
// ⚠️ 加白名单必须写理由；**不能**为了让用例变绿而无脑加。
struct Allowance
{
    const char* prefix;
    const char* reason;
};
// ⚠️ 空数组在 MSVC 上非法（C2466）⇒ 用 vector，条目按需增删。
// 每条都必须写清"为什么可接受"，否则就是在掩盖信息丢失。
const std::vector<Allowance> k_allowed = {
    {"write_gltf: 自定义 shader ", "glTF 没有对应概念，属规范边界（§2-B）；能写出的只有 PBR 语义"},
    {"write_gltf: 采样器的 W 轴寻址与 U 不同", "glTF `samplers` 无 `wrapR` 字段（§2-B）；按 U 写出是唯一可用语义"},
    {"write_gltf: 采样器各向异性 ", "glTF 无各向异性字段（§2-B）"},
};

} // namespace

// ---------------------------------------------------------------------------
// R3 判据：**任一资产的往返都不应产生未分类的 warn**。
// 失败时把全部 warn 打出来（按资产分组），便于一条条归类。
// ---------------------------------------------------------------------------
TEST_CASE("io/往返 R3：write_gltf 的 warn 必须全部归类", "[io][roundtrip][warn]")
{
    const std::filesystem::path root{ASG_TEST_ASSET_DIR};
    const auto models = list_models(root);
    REQUIRE(!models.empty());

    auto counting = CountingLogger::create();
    CountingLogger* sink = counting.get();

    struct AssetWarnings
    {
        std::vector<std::string> messages;
    };
    std::map<std::string, AssetWarnings> collected;

    {
        LoggerSwap swap(counting);

        // **判据自己的判据**（防假绿）：先证明这套捕获真的能收到 `asg::warn`。
        // 若这里失败，说明 logger 单例没被替换（例如 `warn()` 走的是另一份实例），
        // 那么下面的"零告警"就是假的 —— 这正是本项目反复强调的"空判据"风险。
        sink->warnings.clear();
        asg::warn("roundtrip_warn_test: capture probe");
        REQUIRE(sink->warnings.size() == 1u);
        for (const auto& model : models)
        {
            const asg::ref_ptr<asg::Object> first = asg::read_gltf(asg::Path(model.string()));
            if (first == nullptr)
            {
                continue; // 拒读的资产由其它用例负责
            }
            const std::string stem = model.stem().string();

            sink->warnings.clear();
            const std::filesystem::path out =
                std::filesystem::temp_directory_path() / ("asg_rt_warn_" + stem + ".gltf");
            std::filesystem::remove(out);
            std::filesystem::remove(out.string() + ".bin");
            const bool ok = asg::write_gltf(first, out.string());
            std::filesystem::remove(out);
            std::filesystem::remove(out.string() + ".bin");

            AssetWarnings& entry = collected[stem];
            entry.messages = sink->warnings;
            INFO("资产 " << stem << " 写出成功=" << ok);
        }
    }

    // 逐资产归类：把未命中白名单的告警汇总成一条失败信息（比逐条 REQUIRE 更好定位）。
    std::string unclassified;
    for (const auto& [asset, entry] : collected)
    {
        for (const std::string& message : entry.messages)
        {
            bool allowed = false;
            for (const Allowance& allowance : k_allowed)
            {
                if (message.rfind(allowance.prefix, 0) == 0)
                {
                    allowed = true;
                    break;
                }
            }
            if (!allowed)
            {
                unclassified += "\n  [" + asset + "] " + message;
            }
        }
    }

    INFO("未归类的 warn：" << (unclassified.empty() ? "（无）" : unclassified));
    REQUIRE(unclassified.empty());
}

// ---------------------------------------------------------------------------
// 白名单**不是装饰**：这条用例造一个同时触发三条"规范边界"告警的小场景，
// 断言 ①三条都真的触发（否则白名单就是空的）、②它们都能被上面的规则归类。
// 这样"零告警"的结论才有意义：说明我们**认识每一条告警**，而不是碰巧没触发。
// ---------------------------------------------------------------------------
TEST_CASE("io/往返 R3：规范边界告警确实会被触发且已归类", "[io][roundtrip][warn]")
{
    auto geometry = asg::Geometry::create();
    geometry->vertex_array = asg::Vec3Array::create(
        {asg::vec3{0.0f, 0.0f, 0.0f}, asg::vec3{1.0f, 0.0f, 0.0f}, asg::vec3{0.0f, 1.0f, 0.0f}});
    geometry->indices = asg::UShortArray::create({0u, 1u, 2u});

    auto material = asg::Material::create();
    material->shader = "probe/custom"; // 触发"自定义 shader 无落点"
    material->base_color_factor = asg::vec4{1.0f, 0.0f, 0.0f, 1.0f};

    auto sampler = asg::Sampler::create();
    sampler->address_mode_u = asg::AddressMode::Repeat;
    sampler->address_mode_w = asg::AddressMode::ClampToEdge; // 触发 wrapR
    sampler->max_anisotropy = 8.0f;                                    // 触发各向异性
    material->sampler = sampler;

    geometry->material = material;

    auto counting = CountingLogger::create();
    CountingLogger* sink = counting.get();

    std::vector<std::string> messages;
    {
        LoggerSwap swap(counting);
        const auto out =
            std::filesystem::temp_directory_path() / "asg_rt_warn_probe.gltf";
        std::filesystem::remove(out);
        std::filesystem::remove(out.string() + ".bin");
        REQUIRE(asg::write_gltf(asg::ref_ptr<asg::Object>(geometry), out.string()));
        std::filesystem::remove(out);
        std::filesystem::remove(out.string() + ".bin");
        messages = sink->warnings;
    }

    INFO("实际告警数：" << messages.size());
    for (const auto& message : messages)
    {
        INFO("  " << message);
    }
    REQUIRE(messages.size() >= 3u);

    std::string unclassified;
    for (const std::string& message : messages)
    {
        bool allowed = false;
        for (const Allowance& allowance : k_allowed)
        {
            if (message.rfind(allowance.prefix, 0) == 0)
            {
                allowed = true;
                break;
            }
        }
        if (!allowed)
        {
            unclassified += "\n  " + message;
        }
    }
    INFO("未归类：" << (unclassified.empty() ? "（无）" : unclassified));
    REQUIRE(unclassified.empty());
}