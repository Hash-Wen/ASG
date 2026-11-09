#pragma once

#include <memory>

#include <asg/ui/ui_event.h>
#include <asg/app/window_traits.h>
#include <asg/core/inherit.h>
#include <asg/core/observable.h>
#include <asg/core/ref_ptr.h>
#include <asg/nodes/node.h>

namespace asg
{

class View;

// 窗口实现的 Pimpl 前向声明：完整定义在 src/app/window.cpp。采用非嵌套形式
// （而非类内 struct Impl），使同翻译单元内的 GLFW 回调自由函数无需 friend
// 即可直接读写 Impl（glfwSetWindowUserPointer 保存 Impl* 供回调取用）。
struct Impl;

// ---------------------------------------------------------------------------
// Window
//
// 应用窗口：封装 GLFW 窗口与渲染后端。参考 vsg::Window 设计，采用
// Inherit<Object, Window>（不在场景图中，不是 Node）。
//
// VSG 的 Window 直接持有 _device/_swapchain 等渲染资源；asg 中这些资源被
// RenderEngine 整体封装，故 Window 持有 RenderEngine（一一对应映射）。
// 窗口创建与事件由 GLFW 负责，图形 API 资源由 RenderEngine（Diligent）负责。
// ---------------------------------------------------------------------------
class ASG_API Window : public Inherit<ObservableObject, Window>
{
public:
    // 静态工厂：创建窗口并初始化渲染后端。traits 缺省为默认参数。
    static ref_ptr<Window> create(const WindowTraits& traits = {});

    // 窗口是否有效（成功创建）。
    bool valid() const noexcept;

    // 是否收到关闭请求（点击关闭按钮或按 Esc）。
    bool should_close() const noexcept;

    // 处理所有窗口事件（glfwPollEvents 是全局的，只需调用一次即可处理所有
    // 窗口），并把本窗口缓冲的事件合并到 events。必须在渲染循环中调用。
    bool poll_events(UIEvents& events);

    // 请求关闭窗口（设置 GLFW should-close 标志）。CloseHandler 等事件处理器
    // 通过它响应 Esc 键 / 关闭按钮。
    void close();

    // 渲染一帧：同步窗口尺寸后，将 view（内含 Camera + 场景）交给渲染后端绘制并呈现。
    // MVP 由后端内部从 view 的 Camera 提取，调用方无需手动计算。view 可为空（仅清屏）。
    void render_frame(const ref_ptr<View>& view);

    // 当前帧缓冲尺寸（**物理像素**）。渲染 / 交换链 / viewport 用这个。
    int width() const noexcept;
    int height() const noexcept;

    // 当前客户区尺寸（**窗口坐标**，与指针事件 x_/y_ 同一坐标系）。
    // ⚠️ 两者在高 DPI 下**不相等**（帧缓冲 = 客户区 × 系统缩放比例）。凡是把
    // 「像素位移」换算成「比例」的逻辑（如 Trackball 的轨迹球归一化）必须用本组；
    // 用帧缓冲会让灵敏度随系统缩放漂移（历史缺陷，见 CHANGELOG C37）。
    int client_width() const noexcept;
    int client_height() const noexcept;

    // 设置窗口标题（运行时更新，如实时显示 FPS/后端名）。
    void set_title(const std::string& title);

    // 移动窗口：参数为窗口「外框」左上角屏幕坐标（含标题栏/边框），与
    // WindowTraits::x/y（客户区左上角）语义不同。多窗口拼排（如四后端 2×2 对比）
    // 应使用外框坐标直接按网格对位，避免逐端补偿系统装饰尺寸差异。
    void set_position(int frame_x, int frame_y);

    const char* class_name() const noexcept override;

protected:
    explicit Window(const WindowTraits& traits);
    ~Window() override;

private:
    std::unique_ptr<Impl> impl_;
};

} // namespace asg
