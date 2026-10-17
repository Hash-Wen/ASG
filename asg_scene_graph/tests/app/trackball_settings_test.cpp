#include <catch2/catch_test_macros.hpp>

#include <asg/app/camera.h>
#include <asg/app/trackball.h>
#include <asg/app/trackball_settings.h>
#include <asg/config/configuration.h>
#include <asg/config/settings.h>
#include <asg/io/json_output.h>

#include <string>

// 被测头文件：include/asg/app/trackball_settings.h（+ `app/trackball.h` 的配置入口）
// 本文件覆盖：
//   1. 块往返（`ButtonMask` 走数值通道 / `bool` 走 `int8` 通道）
//   2. **must-differ**：改任一成员 ⇒ JSON 文本必须不同（防"恒真"假通过）
//   3. `Trackball::apply_options`：链上没有该段 ⇒ **原样不动**（零扰动）
//   4. `Trackball::capture_options` ⇒ 再 `apply_options` 回读一致
//   5. **判据 2 在消费者侧**：CLI 层只给一个键 ⇒ 该键生效、其余保持默认

TEST_CASE("app/trackball_settings.h 块往返（ButtonMask 数值通道 + bool int8 通道）",
          "[app][trackball][config]")
{
    asg::TrackballSettings source;
    source.rotate_button_mask = asg::BUTTON_MASK_2;
    source.zoom_scale = 2.5f;
    source.supports_throw = false;
    source.zoom_min_distance_ratio = 0.25f; // 缩放下限（V6.12 ③）也走同一往返

    auto settings = asg::Settings::create();
    settings->set(source);

    const auto loaded = settings->find<asg::TrackballSettings>();
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->rotate_button_mask == asg::BUTTON_MASK_2);
    REQUIRE(loaded->pan_button_mask == asg::BUTTON_MASK_2); // 未被覆盖 ⇒ 块内默认值
    REQUIRE(loaded->zoom_button_mask == asg::BUTTON_MASK_3);
    REQUIRE(loaded->zoom_scale == 2.5f);
    REQUIRE_FALSE(loaded->supports_throw);
    REQUIRE(loaded->zoom_min_distance_ratio == 0.25f);
}

TEST_CASE("app/trackball_settings.h must-differ：改任一成员 ⇒ JSON 文本必须不同",
          "[app][trackball][config]")
{
    const auto text_of = [](const asg::TrackballSettings& block)
    {
        asg::JsonOutput output;
        block.write(output);
        return output.text();
    };

    const asg::TrackballSettings base;
    const std::string base_text = text_of(base);

    SECTION("按钮掩码变化")
    {
        asg::TrackballSettings other;
        other.rotate_button_mask = asg::BUTTON_MASK_3;
        REQUIRE(text_of(other) != base_text);
    }
    SECTION("缩放速率变化")
    {
        asg::TrackballSettings other;
        other.zoom_scale = 0.5f;
        REQUIRE(text_of(other) != base_text);
    }
    SECTION("惯性开关变化")
    {
        asg::TrackballSettings other;
        other.supports_throw = false;
        REQUIRE(text_of(other) != base_text);
    }
    SECTION("缩放下限变化")
    {
        asg::TrackballSettings other;
        other.zoom_min_distance_ratio = 0.0f;
        REQUIRE(text_of(other) != base_text);
    }
}

TEST_CASE("app/trackball.h apply_options / capture_options（判据 2 在消费者侧）",
          "[app][trackball][config]")
{
    auto camera = asg::Camera::create();
    auto trackball = asg::Trackball::create(camera);

    SECTION("链上没有该段 ⇒ 原样不动（零扰动）")
    {
        auto empty = asg::Settings::create();
        trackball->apply_options(*empty);

        REQUIRE(trackball->zoom_scale == 1.0f);
        REQUIRE(trackball->supports_throw);
        REQUIRE(trackball->zoom_min_distance_ratio == 0.01f); // 护栏默认值也**不被改动**
        REQUIRE(trackball->rotate_button_mask == asg::BUTTON_MASK_1);
    }

    SECTION("CLI 层只给一个键 ⇒ 该键生效、其余保持默认")
    {
        auto configuration = asg::Configuration::create();
        configuration->add_from_text(asg::SettingsSource::CommandLine, R"({"trackball":{"zoom_scale":3.0}})");
        const auto settings = configuration->build();

        trackball->apply_options(*settings);

        REQUIRE(trackball->zoom_scale == 3.0f);
        REQUIRE(trackball->supports_throw);
        REQUIRE(trackball->rotate_button_mask == asg::BUTTON_MASK_1);
    }

    SECTION("capture ⇒ 目标层可回读，且与对象当前值一致")
    {
        trackball->zoom_scale = 0.25f;
        trackball->supports_throw = false;
        trackball->zoom_min_distance_ratio = 0.0f;
        trackball->pan_button_mask = asg::BUTTON_MASK_3;

        auto target = asg::Settings::create();
        trackball->capture_options(*target);

        const auto captured = target->find<asg::TrackballSettings>();
        REQUIRE(captured.has_value());
        REQUIRE(captured->zoom_scale == 0.25f);
        REQUIRE_FALSE(captured->supports_throw);
        REQUIRE(captured->zoom_min_distance_ratio == 0.0f);
        REQUIRE(captured->pan_button_mask == asg::BUTTON_MASK_3);
        REQUIRE(captured->rotate_button_mask == asg::BUTTON_MASK_1); // 未改 ⇒ 保持默认
    }
}
