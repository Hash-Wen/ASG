#pragma once

#include <string>

#include <asg/backend/render_engine.h>
#include <asg/config/settings.h>
#include <asg/core/ref_ptr.h>

namespace asg
{

// ---------------------------------------------------------------------------
// WindowTraits
//
// 窗口创建参数（值类型）。参考 vsg::WindowTraits 设计，但 asg 简化为纯数据
// 结构：无基类、不 clone，仅在 Window::create 时作为参数一次性使用
// （`V6.16` 起含一个 `ref_ptr<Settings>` 成员 —— 配置链由使用方持有，本结构只借一份引用）。
// ---------------------------------------------------------------------------
struct WindowTraits
{
    // 窗口客户区尺寸（像素）。
    int width = 1280;
    int height = 720;

    // 窗口「客户区」左上角屏幕坐标（像素）。注意 GLFW 的 x/y 是客户区（内容区）左上角，
    // 标题栏/边框位于其上方与左侧，故传 0 会把标题栏推出屏幕外。负值表示交由系统
    // 决定（默认级联放置）。
    int x = -1;
    int y = -1;

    // 窗口标题。
    std::string title = "asg";

    // 渲染后端，默认 D3D12（当前验收环境；multi_backend 示例显式指定四后端）。
    RenderEngine::Backend backend = RenderEngine::Backend::D3D12;

    // 是否开启垂直同步（Present 的 SyncInterval）：true = 等 vsync（默认，锁帧率防撕裂），
    // false = 立即呈现（不锁帧，可能画面撕裂）。高刷屏想提帧数时设为 false。
    bool vsync = true;

    // 渲染 worker 线程数（里程碑 E.1b：>0 时创建对应数量的 deferred context 供并行
    // 录制；0 = 单线程现状）。OpenGL 后端无 deferred context，会忽略该值并告警。
    int num_worker_threads = 0;

    // 引擎级渲染设置的**配置链**（v6 V6.4 → **V6.16 `X6`**）：持 `ref_ptr<Settings>`，
    // 其 `"render"` 段即 `state::RenderSettings`（段名登记于 `config/block_names.h`）。
    //   · **默认空**（nullptr）⇒ 链上没有该段 ⇒ 引擎回 `RenderSettings` 的**成员默认值**
    //     （1× / 自动 worker / 不限额度）⇒ **零扰动是构造性的**（同 `sample_count = 1`）；
    //   · 只做**载体**：实际生效值（能力协商后的采样数）仍存在 `RenderEngine::Impl` 里
    //     （`M3`，不新增第二处真源），可经 `sample_count()` 读回；
    //   · ⚠️ 链在**构造期读一次**（口径 = 构造快照，`decisions.md` `D106` 的 `A2`）：
    //     改配置 = 重建对象，或显式再调一次 apply。
    // 窗口路径开 MSAA 由引擎自建多采样靶 + 帧内 resolve 回后备缓冲实现（交换链图像是单采样）；
    // 靶创建失败或档位不支持时回落并告警，实际值见 `RenderEngine::sample_count()`。
    ref_ptr<Settings> render_settings;
};

} // namespace asg
