// Window 实现：封装 GLFW 窗口与 RenderEngine，打通「开窗 → 清屏呈现」链路。

#include <pls/app/window.h>

#include <pls/backend/render_engine.h>

#include <GLFW/glfw3.h>

#if defined(_WIN32)
#    define GLFW_EXPOSE_NATIVE_WIN32
#    include <GLFW/glfw3native.h>
#endif

namespace pls
{

namespace
{

// Esc 按键回调：请求关闭窗口。
void key_callback(GLFWwindow* window, int key, int /*scancode*/, int action, int /*mods*/)
{
    if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
    {
        glfwSetWindowShouldClose(window, GLFW_TRUE);
    }
}

// GLFW 全局初始化/清理的引用计数：支持多窗口共存，最后一个窗口销毁时统一
// 调用 glfwTerminate。
int g_glfw_ref_count = 0;

bool init_glfw()
{
    if (g_glfw_ref_count == 0 && !glfwInit())
    {
        return false;
    }
    ++g_glfw_ref_count;
    return true;
}

void terminate_glfw()
{
    if (g_glfw_ref_count > 0 && --g_glfw_ref_count == 0)
    {
        glfwTerminate();
    }
}

} // namespace

struct Window::Impl
{
    explicit Impl(const WindowTraits& traits) : render_engine(traits.backend) {}

    GLFWwindow* glfw_window = nullptr;
    RenderEngine render_engine;
    int fb_width = 0;
    int fb_height = 0;
};

ref_ptr<Window> Window::create(const WindowTraits& traits)
{
    return ref_ptr<Window>{new Window(traits)};
}

Window::Window(const WindowTraits& traits) : impl_(std::make_unique<Impl>(traits))
{
    if (!init_glfw())
    {
        return;
    }

    // GLFW 只负责窗口与事件，图形 API（含 surface/上下文）全部交给 Diligent。
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    // 先隐藏窗口，渲染好首帧后再显示，避免首帧前暴露系统默认白底。
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);

    impl_->glfw_window = glfwCreateWindow(traits.width, traits.height, traits.title.c_str(), nullptr, nullptr);
    if (!impl_->glfw_window)
    {
        terminate_glfw();
        return;
    }

    glfwSetKeyCallback(impl_->glfw_window, key_callback);

    // 按需设置窗口位置（负值表示交由系统级联放置）。注意 glfwSetWindowPos 的 x/y 是
    // 客户区左上角坐标，标题栏/边框位于其上方与左侧，传 0 会把标题栏推出屏幕外。
    if (traits.x >= 0 && traits.y >= 0)
    {
        glfwSetWindowPos(impl_->glfw_window, traits.x, traits.y);
    }

    // 帧缓冲尺寸可能与窗口客户区尺寸不同（高 DPI 下），以帧缓冲为准初始化交换链。
    glfwGetFramebufferSize(impl_->glfw_window, &impl_->fb_width, &impl_->fb_height);

    void* native_handle = nullptr;
#if defined(_WIN32)
    native_handle = glfwGetWin32Window(impl_->glfw_window);
#endif

    // 初始化渲染后端；失败则销毁窗口并标记为无效，避免进入「白屏且不报错」状态。
    if (!impl_->render_engine.initialize(native_handle, impl_->fb_width, impl_->fb_height))
    {
        glfwDestroyWindow(impl_->glfw_window);
        impl_->glfw_window = nullptr;
        terminate_glfw();
        return;
    }

    // 渲染首帧后再显示窗口，消除「白底 → 清屏色」的瞬间闪烁。
    impl_->render_engine.render_frame(ref_ptr<Node>{}, mat4{});
    glfwShowWindow(impl_->glfw_window);
}

Window::~Window()
{
    if (impl_->glfw_window)
    {
        glfwDestroyWindow(impl_->glfw_window);
        impl_->glfw_window = nullptr;
    }
    terminate_glfw();
}

bool Window::valid() const noexcept
{
    return impl_->glfw_window != nullptr;
}

bool Window::should_close() const noexcept
{
    return impl_->glfw_window != nullptr && glfwWindowShouldClose(impl_->glfw_window);
}

void Window::poll_events()
{
    glfwPollEvents();
}

void Window::render_frame(const ref_ptr<Node>& scene_root, const mat4& view_proj_matrix)
{
    if (!valid())
    {
        return;
    }

    // 同步帧缓冲尺寸：窗口缩放时调整交换链。
    int fb_width = 0;
    int fb_height = 0;
    glfwGetFramebufferSize(impl_->glfw_window, &fb_width, &fb_height);
    if (fb_width != impl_->fb_width || fb_height != impl_->fb_height)
    {
        impl_->fb_width = fb_width;
        impl_->fb_height = fb_height;
        impl_->render_engine.resize(fb_width, fb_height);
    }

    impl_->render_engine.render_frame(scene_root, view_proj_matrix);
}

int Window::width() const noexcept
{
    return impl_->fb_width;
}

int Window::height() const noexcept
{
    return impl_->fb_height;
}

const char* Window::class_name() const noexcept
{
    return "pls::Window";
}

} // namespace pls
