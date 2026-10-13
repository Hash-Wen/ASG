// Window 实现：封装 GLFW 窗口与 RenderEngine，打通「开窗 → 清屏呈现」链路。

#include <asg/app/window.h>

#include <asg/app/camera.h>
#include <asg/app/view.h>
#include <asg/ui/key_event.h>
#include <asg/ui/pointer_event.h>
#include <asg/ui/scroll_wheel_event.h>
#include <asg/ui/window_event.h>
#include <asg/backend/render_engine.h>

#include <GLFW/glfw3.h>

#if defined(_WIN32)
#    define GLFW_EXPOSE_NATIVE_WIN32
#    include <GLFW/glfw3native.h>
#endif

#include <algorithm>
#include <cstdint>

namespace asg
{

// ---------------------------------------------------------------------------
// Window::Impl：窗口实现状态（非嵌套声明，见 window.h 说明）
// ---------------------------------------------------------------------------
struct Impl
{
    explicit Impl(const WindowTraits& traits) : render_engine(traits.backend) {}

    GLFWwindow* glfw_window = nullptr;
    RenderEngine render_engine;
    int fb_width = 0;
    int fb_height = 0;

    // 事件缓冲：GLFW 回调把平台事件转换为 asg 事件后入队，poll_events() 统一取出。
    Window* owner = nullptr;
    UIEvents buffered_events;
    // 当前按住的鼠标按钮集合（MoveEvent/ButtonReleaseEvent 需要携带）。
    ButtonMask button_mask = BUTTON_MASK_OFF;

    // 首帧内容是否已上屏（glfwShowWindow 只调一次）。窗口创建时隐藏，首次
    // render_frame 完成 Present 后再显示，避免"先显示空窗口 → 白屏一闪"。
    bool content_shown = false;

    // 最近一次 render_frame(view) 的 view：缩放回调靠它**在模态拖拽期间**立刻补一帧（见下）。
    ref_ptr<View> last_view;
    // 缩放回调重入保护（回调里会再入 render_frame → Present）。
    bool in_size_callback = false;
};

namespace
{

// ---------------------------------------------------------------------------
// GLFW 键码 → asg 键符号映射（对齐 VSG 的键码标准化思路）
// ---------------------------------------------------------------------------

// 修饰键按下事件仅记录于 keyModifier 位掩码，keyBase 置 KEY_Undefined（VSG 同款语义）。
KeySymbol map_key(int glfw_key)
{
    switch (glfw_key)
    {
        case GLFW_KEY_SPACE: return KEY_Space;
        case GLFW_KEY_ESCAPE: return KEY_Escape;
        case GLFW_KEY_ENTER: return KEY_Return;
        case GLFW_KEY_TAB: return KEY_Tab;
        case GLFW_KEY_BACKSPACE: return KEY_BackSpace;
        case GLFW_KEY_INSERT: return KEY_Insert;
        case GLFW_KEY_DELETE: return KEY_Delete;
        case GLFW_KEY_HOME: return KEY_Home;
        case GLFW_KEY_END: return KEY_End;
        case GLFW_KEY_PAGE_UP: return KEY_Page_Up;
        case GLFW_KEY_PAGE_DOWN: return KEY_Page_Down;
        case GLFW_KEY_LEFT: return KEY_Left;
        case GLFW_KEY_RIGHT: return KEY_Right;
        case GLFW_KEY_UP: return KEY_Up;
        case GLFW_KEY_DOWN: return KEY_Down;
        case GLFW_KEY_LEFT_SHIFT:
        case GLFW_KEY_RIGHT_SHIFT:
        case GLFW_KEY_LEFT_CONTROL:
        case GLFW_KEY_RIGHT_CONTROL:
        case GLFW_KEY_LEFT_ALT:
        case GLFW_KEY_RIGHT_ALT:
        case GLFW_KEY_LEFT_SUPER:
        case GLFW_KEY_RIGHT_SUPER:
            return KEY_Undefined;
        default:
            break;
    }

    // 字母：GLFW 键码 'A'(65)~'Z'(90)，映射到 KEY_a~KEY_z（VSG 以小写为 base，
    // 大写形态由 Shift 修饰计算 keyModified）。
    if (glfw_key >= GLFW_KEY_A && glfw_key <= GLFW_KEY_Z)
    {
        return static_cast<KeySymbol>('a' + (glfw_key - GLFW_KEY_A));
    }
    // 数字与标点：GLFW 键码即 ASCII 码，与 KeySymbol 数值一致，直接透传。
    if (glfw_key >= 0x21 && glfw_key <= 0x7E)
    {
        return static_cast<KeySymbol>(glfw_key);
    }
    // 功能键 F1~F12（GLFW 290 起，KeySymbol 0xFFBE 起，均连续）。
    if (glfw_key >= GLFW_KEY_F1 && glfw_key <= GLFW_KEY_F12)
    {
        return static_cast<KeySymbol>(KEY_F1 + (glfw_key - GLFW_KEY_F1));
    }
    return KEY_Undefined;
}

// Shift 修饰键变换：按住 Shift 时小写字母转大写（VSG keyModified 语义）。
KeySymbol key_modified(KeySymbol base, KeyModifier modifier)
{
    if ((modifier & MODKEY_Shift) != 0 && base >= KEY_a && base <= KEY_z)
    {
        return static_cast<KeySymbol>(base - ('a' - 'A'));
    }
    return base;
}

// GLFW 修饰键位 → asg KeyModifier 位掩码。
KeyModifier glfw_mods_to_key_modifier(int glfw_mods)
{
    KeyModifier result = MODKEY_OFF;
    if ((glfw_mods & GLFW_MOD_SHIFT) != 0)
    {
        result = static_cast<KeyModifier>(result | MODKEY_Shift);
    }
    if ((glfw_mods & GLFW_MOD_CONTROL) != 0)
    {
        result = static_cast<KeyModifier>(result | MODKEY_Control);
    }
    if ((glfw_mods & GLFW_MOD_ALT) != 0)
    {
        result = static_cast<KeyModifier>(result | MODKEY_Alt);
    }
    if ((glfw_mods & GLFW_MOD_SUPER) != 0)
    {
        result = static_cast<KeyModifier>(result | MODKEY_Meta);
    }
    return result;
}

// GLFW 鼠标按钮 → ButtonMask 位。
// ⚠️ **两套编号约定不同 ⇒ 必须交换"右"与"中"**：
//   GLFW：0=左、1=右、2=中；ButtonMask 用 VSG / X11 惯例（1=左、2=中、3=右）。
//   历史缺陷（2026-10-08 修）：旧映射按 0/1/2 → MASK_1/2/3 直译，于是"中键"拿到
//   MASK_3 —— 而 Trackball 只认 MASK_1（旋转）/MASK_2（平移）⇒ **中键平移完全无
//   响应**、右键却变成平移；同时右键缩放（VSG 的 zoomButtonMask = MASK_3）永不触发。
ButtonMask button_mask_for_glfw_button(int button)
{
    switch (button)
    {
        case GLFW_MOUSE_BUTTON_LEFT: return BUTTON_MASK_1;
        case GLFW_MOUSE_BUTTON_MIDDLE: return BUTTON_MASK_2;
        case GLFW_MOUSE_BUTTON_RIGHT: return BUTTON_MASK_3;
        case 3: return BUTTON_MASK_4;
        case 4: return BUTTON_MASK_5;
        default: return BUTTON_MASK_OFF;
    }
}

// ---------------------------------------------------------------------------
// 帧缓冲尺寸落地的**唯一入口**（每帧轮询与 GLFW 回调两条路共用）
//
// 修 backlog 2026-09-12「窗口缩放」的两个独立缺陷：
//   ① **不跟随**：此前**未注册任何 resize 回调**，只靠主循环每帧轮询 ⇒ Windows 交互式拖拽
//      （模态 resize 循环占住消息泵）时"拖着不动、松手才跳"。修法 = 注册
//      `glfwSetFramebufferSizeCallback`，并在回调里**立刻补一帧**（模态循环里消息仍会被分发）。
//   ② **比例变了**：viewport 本来就跟（取自 render target），错的是**相机投影** —— aspect 是
//      示例里的编译期常量（`set_perspective(k_fov_y, 16.0f/9.0f, …)`），全库没有"尺寸变了 →
//      重算投影"的点 ⇒ 画面被拉伸。修法 = 这里把新尺寸的 aspect 交给相机
//      （`Camera::set_aspect_ratio`：只换 aspect、保留 fov/near/far；自定义投影矩阵的相机不受影响）。
// 主循环里的轮询路径**保留为兜底**（其他平台 / 事件缺失时仍能收敛到正确尺寸）。
// ---------------------------------------------------------------------------
void apply_framebuffer_size(Impl& impl, int width, int height, View* view)
{
    impl.fb_width = width;
    impl.fb_height = height;
    impl.render_engine.resize(width, height);

    if (view != nullptr && width > 0 && height > 0)
    {
        if (ref_ptr<Camera> camera = view->camera())
        {
            camera->set_aspect_ratio(static_cast<float>(width) / static_cast<float>(height));
        }
    }
}

// GLFW 帧缓冲尺寸回调（用 **framebuffer** 而非 window size：前者已含 DPI 缩放）：
// 更新尺寸 → 交换链 resize → 相机 aspect 跟随 → **立刻出一帧**（拖拽期间跟手）。
void framebuffer_size_callback(GLFWwindow* window, int width, int height)
{
    auto* impl = static_cast<Impl*>(glfwGetWindowUserPointer(window));
    if (impl == nullptr || impl->owner == nullptr)
    {
        return;
    }
    if (width == impl->fb_width && height == impl->fb_height)
    {
        return; // 尺寸没变（回调可能被重复触发）
    }
    if (impl->in_size_callback)
    {
        return; // 防重入：下面会在回调里再入 render_frame → Present
    }

    impl->in_size_callback = true;
    apply_framebuffer_size(*impl, width, height, impl->last_view.get());
    if (impl->last_view)
    {
        impl->owner->render_frame(impl->last_view);
    }
    impl->in_size_callback = false;
}

// ---------------------------------------------------------------------------
// GLFW 事件回调：统一把平台事件转换为 asg 平台无关事件，缓冲到 Window::Impl。
// 经 glfwSetWindowUserPointer 保存 Impl*，回调取回后直接读写（见 window.h 中
// 对 Impl 采用非嵌套声明的说明）。
// ---------------------------------------------------------------------------

void key_callback(GLFWwindow* window, int key, int /*scancode*/, int action, int glfw_mods)
{
    auto* impl = static_cast<Impl*>(glfwGetWindowUserPointer(window));
    if (impl == nullptr || impl->owner == nullptr)
    {
        return;
    }
    const auto modifier = glfw_mods_to_key_modifier(glfw_mods);
    const auto base = map_key(key);
    const auto modified = key_modified(base, modifier);
    const auto time = clock::now();
    if (action == GLFW_PRESS || action == GLFW_REPEAT)
    {
        impl->buffered_events.push_back(
            KeyPressEvent::create(impl->owner, time, base, modified, modifier, action == GLFW_REPEAT ? 1u : 0u));
    }
    else if (action == GLFW_RELEASE)
    {
        impl->buffered_events.push_back(KeyReleaseEvent::create(impl->owner, time, base, modified, modifier));
    }
}

void mouse_button_callback(GLFWwindow* window, int button, int action, int /*glfw_mods*/)
{
    auto* impl = static_cast<Impl*>(glfwGetWindowUserPointer(window));
    if (impl == nullptr || impl->owner == nullptr)
    {
        return;
    }
    double x = 0.0;
    double y = 0.0;
    glfwGetCursorPos(window, &x, &y);
    const auto time = clock::now();
    const auto mask_for_button = button_mask_for_glfw_button(button);
    // button_ 字段 = GLFW 原始按钮索引 + 1（**平台编号**，仅供调试 / 扩展参考）。
    // 语义判定一律走 mask（对齐 VSG），此处**不做**编号换算 —— 两套编号不可混用
    // （GLFW 0=左/1=右/2=中 与 ButtonMask 1=左/2=中/3=右 的顺序不同）。
    const auto button_index = static_cast<uint32_t>(button) + 1u;
    if (action == GLFW_PRESS)
    {
        impl->button_mask = static_cast<ButtonMask>(impl->button_mask | mask_for_button);
        impl->buffered_events.push_back(
            ButtonPressEvent::create(impl->owner, time, static_cast<int32_t>(x), static_cast<int32_t>(y), impl->button_mask, button_index));
    }
    else if (action == GLFW_RELEASE)
    {
        // 释放事件携带按下时的按钮集合，随后从掩码中清除该按钮。
        impl->buffered_events.push_back(
            ButtonReleaseEvent::create(impl->owner, time, static_cast<int32_t>(x), static_cast<int32_t>(y), impl->button_mask, button_index));
        impl->button_mask = static_cast<ButtonMask>(impl->button_mask & ~mask_for_button);
    }
}

void cursor_pos_callback(GLFWwindow* window, double x, double y)
{
    auto* impl = static_cast<Impl*>(glfwGetWindowUserPointer(window));
    if (impl == nullptr || impl->owner == nullptr)
    {
        return;
    }
    impl->buffered_events.push_back(
        MoveEvent::create(impl->owner, clock::now(), static_cast<int32_t>(x), static_cast<int32_t>(y), impl->button_mask));
}

void scroll_callback(GLFWwindow* window, double xoffset, double yoffset)
{
    auto* impl = static_cast<Impl*>(glfwGetWindowUserPointer(window));
    if (impl == nullptr || impl->owner == nullptr)
    {
        return;
    }
    impl->buffered_events.push_back(
        ScrollWheelEvent::create(impl->owner, clock::now(), vec3{static_cast<float>(xoffset), static_cast<float>(yoffset), 0.0f}));
}

void window_focus_callback(GLFWwindow* window, int focused)
{
    auto* impl = static_cast<Impl*>(glfwGetWindowUserPointer(window));
    if (impl == nullptr || impl->owner == nullptr)
    {
        return;
    }
    const auto time = clock::now();
    if (focused == GLFW_TRUE)
    {
        impl->buffered_events.push_back(FocusInEvent::create(impl->owner, time));
    }
    else
    {
        impl->buffered_events.push_back(FocusOutEvent::create(impl->owner, time));
    }
}

void window_close_callback(GLFWwindow* window)
{
    auto* impl = static_cast<Impl*>(glfwGetWindowUserPointer(window));
    if (impl == nullptr || impl->owner == nullptr)
    {
        return;
    }
    impl->buffered_events.push_back(CloseWindowEvent::create(impl->owner, clock::now()));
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

    // 记录宿主窗口指针（事件构造需要），并把 Impl* 挂到 GLFW 窗口上供回调取用。
    impl_->owner = this;
    glfwSetWindowUserPointer(impl_->glfw_window, impl_.get());
    glfwSetKeyCallback(impl_->glfw_window, key_callback);
    glfwSetMouseButtonCallback(impl_->glfw_window, mouse_button_callback);
    glfwSetCursorPosCallback(impl_->glfw_window, cursor_pos_callback);
    glfwSetScrollCallback(impl_->glfw_window, scroll_callback);
    glfwSetWindowFocusCallback(impl_->glfw_window, window_focus_callback);
    glfwSetWindowCloseCallback(impl_->glfw_window, window_close_callback);
    // 缩放跟随（见 framebuffer_size_callback 上方说明）：回调里补帧 ⇒ 拖拽期间不漏帧。
    glfwSetFramebufferSizeCallback(impl_->glfw_window, framebuffer_size_callback);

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
    // E.1b：worker 线程数随窗口 traits 传入（OpenGL 后端内部忽略）。
    // v6 V6.4：引擎级渲染设置同样随 traits 传入（本类是 traits 的载体，见 WindowTraits::render_settings）。
    const auto worker_threads = static_cast<uint32_t>(std::max(traits.num_worker_threads, 0));
    if (!impl_->render_engine.initialize(native_handle, impl_->fb_width, impl_->fb_height, traits.vsync,
                                         worker_threads, traits.render_settings))
    {
        glfwDestroyWindow(impl_->glfw_window);
        impl_->glfw_window = nullptr;
        terminate_glfw();
        return;
    }

    // 不在此显示窗口：保持 GLFW_VISIBLE=FALSE 隐藏，等首次 render_frame 完成 Present
    // 后再 glfwShowWindow（见 render_frame），避免"空窗口先显示 → 白屏一闪"。
    // 修复（2026-09）：曾在此用「空首帧清屏 + set_skip_next_present 跳过 Present」规避 DG GL
    // 交换链被 Clear-only 帧破坏的问题；但该空帧内 create_pipeline_resources + SetPipelineState
    // + Flush 在 GL 后端同样破坏状态，导致后续 Draw 提交但不显示（viewer/checker_texture -m gl
    // 只有背景）。现由 RecordTraversal::record 对空 view 直接返回处理，构造阶段不做任何渲染。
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

bool Window::poll_events(UIEvents& events)
{
    if (!valid())
    {
        return false;
    }
    glfwPollEvents();
    // 把本窗口缓冲的事件合并到外部列表（VSG Window::pollEvents 同款 splice 语义）。
    events.splice(events.end(), impl_->buffered_events);
    return true;
}

void Window::close()
{
    if (impl_->glfw_window != nullptr)
    {
        glfwSetWindowShouldClose(impl_->glfw_window, GLFW_TRUE);
    }
}

void Window::render_frame(const ref_ptr<View>& view)
{
    if (!valid())
    {
        return;
    }

    // 记住本帧的 view：缩放回调要靠它**在模态拖拽期间**立刻补一帧（见 framebuffer_size_callback）。
    impl_->last_view = view;

    // 同步帧缓冲尺寸（**兜底路径**，主修在 framebuffer_size_callback）：调整交换链 + 相机 aspect。
    int fb_width = 0;
    int fb_height = 0;
    glfwGetFramebufferSize(impl_->glfw_window, &fb_width, &fb_height);
    if (fb_width != impl_->fb_width || fb_height != impl_->fb_height)
    {
        apply_framebuffer_size(*impl_, fb_width, fb_height, view.get());
    }

    // ⚠️ 显示判据是"**这一帧真的画了内容**"，不是"调用过一次 render_frame"（2026-09-15 修）：
    // 此前无条件在第一次调用后显示窗口 —— 若那一帧因空 view / 拿不到渲染目标 / 管线未就绪而
    // **提前退出**（`render_frame` 返回 false），显示出来的就是一块**空白窗口**（用户报告的
    // "白屏一闪"成因之一）。注意 `Window` 构造已保证窗口**隐藏创建**（GLFW_VISIBLE=FALSE）。
    const bool drew_content = impl_->render_engine.render_frame(view);

    // 首帧内容已绘制并 Present 完成 → 此刻显示窗口。仅触发一次。
    if (!impl_->content_shown && drew_content)
    {
        glfwShowWindow(impl_->glfw_window);
        impl_->content_shown = true;
    }
}

int Window::width() const noexcept
{
    return impl_->fb_width;
}

int Window::height() const noexcept
{
    return impl_->fb_height;
}

// 客户区尺寸（**窗口坐标**，非物理像素）：与指针事件 x_/y_ 同一坐标系。
// 高 DPI 下 glfwGetWindowSize 给逻辑尺寸、glfwGetFramebufferSize 给物理尺寸，
// 二者相差系统缩放比例（本机 125%）—— 把"像素位移"换算成比例时必须用本组。
int Window::client_width() const noexcept
{
    int width = 0;
    int height = 0;
    glfwGetWindowSize(impl_->glfw_window, &width, &height);
    return width;
}

int Window::client_height() const noexcept
{
    int width = 0;
    int height = 0;
    glfwGetWindowSize(impl_->glfw_window, &width, &height);
    return height;
}

void Window::set_title(const std::string& title)
{
    if (impl_->glfw_window)
    {
        glfwSetWindowTitle(impl_->glfw_window, title.c_str());
    }
}

void Window::set_position(int frame_x, int frame_y)
{
    if (impl_->glfw_window == nullptr)
    {
        return;
    }
    // glfwSetWindowPos 定位的是客户区左上角；把外框目标坐标换算成客户区坐标：
    // 客户区 = 外框 + (左边框, 标题栏高)。frame size 由系统按窗口样式给出。
    int left = 0, top = 0, right = 0, bottom = 0;
    glfwGetWindowFrameSize(impl_->glfw_window, &left, &top, &right, &bottom);
    glfwSetWindowPos(impl_->glfw_window, frame_x + left, frame_y + top);
}

const char* Window::class_name() const noexcept
{
    return "asg::Window";
}

} // namespace asg
