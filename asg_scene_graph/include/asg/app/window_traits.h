#pragma once

#include <string>

#include <asg/backend/render_engine.h>
#include <asg/state/render_settings.h>

namespace asg
{

// ---------------------------------------------------------------------------
// WindowTraits
//
// 窗口创建参数（值类型）。参考 vsg::WindowTraits 设计，但 asg 简化为纯数据
// 结构：无需 ref_ptr / clone，仅在 Window::create 时作为参数一次性使用。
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

    // 引擎级渲染设置（v6 V6.4）：本结构只做**载体**，实际生效值（能力协商后的采样数）
    // 存在 `RenderEngine::Impl` 里（`M3`，不新增第二处真源）。
    // 窗口路径开 MSAA 由引擎自建多采样靶 + 帧内 resolve 回后备缓冲实现（交换链图像是单采样）；
    // 靶创建失败或档位不支持时回落并告警，实际值见 `RenderEngine::sample_count()`。
    RenderSettings render_settings;
};

} // namespace asg
