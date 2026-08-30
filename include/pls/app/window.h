#pragma once

#include <memory>

#include <pls/app/window_traits.h>
#include <pls/core/inherit.h>
#include <pls/core/ref_ptr.h>
#include <pls/maths/mat4.h>
#include <pls/nodes/node.h>

namespace pls
{

// ---------------------------------------------------------------------------
// Window
//
// 应用窗口：封装 GLFW 窗口与渲染后端。参考 vsg::Window 设计，采用
// Inherit<Object, Window>（不在场景图中，不是 Node）。
//
// VSG 的 Window 直接持有 _device/_swapchain 等渲染资源；PLS 中这些资源被
// RenderEngine 整体封装，故 Window 持有 RenderEngine（一一对应映射）。
// 窗口创建与事件由 GLFW 负责，图形 API 资源由 RenderEngine（Diligent）负责。
// ---------------------------------------------------------------------------
class PLS_API Window : public Inherit<Object, Window>
{
public:
    // 静态工厂：创建窗口并初始化渲染后端。traits 缺省为默认参数。
    static ref_ptr<Window> create(const WindowTraits& traits = {});

    // 窗口是否有效（成功创建）。
    bool valid() const noexcept;

    // 是否收到关闭请求（点击关闭按钮或按 Esc）。
    bool should_close() const noexcept;

    // 处理所有窗口事件（glfwPollEvents 是全局的，故声明为 static；必须在渲染循环中调用）。
    static void poll_events();

    // 渲染一帧：同步窗口尺寸后，将场景与 MVP 交给渲染后端绘制并呈现。
    void render_frame(const ref_ptr<Node>& scene_root, const mat4& view_proj_matrix);

    // 当前帧缓冲尺寸（像素）。
    int width() const noexcept;
    int height() const noexcept;

    const char* class_name() const noexcept override;

protected:
    explicit Window(const WindowTraits& traits);
    ~Window() override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pls
