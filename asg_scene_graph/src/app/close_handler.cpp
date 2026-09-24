// CloseHandler 实现：响应 Esc 键 / 关闭请求，关闭产生事件的窗口。

#include <asg/app/close_handler.h>

#include <asg/ui/key_event.h>
#include <asg/app/window.h>
#include <asg/ui/window_event.h>

namespace asg
{

ref_ptr<CloseHandler> CloseHandler::create()
{
    return ref_ptr<CloseHandler>{new CloseHandler()};
}

void CloseHandler::apply(KeyPressEvent& event)
{
    if (event.key_base_ == KEY_Escape && event.window_)
    {
        if (auto window = event.window_.ref_ptr())
        {
            window->close();
        }
    }
}

const char* CloseHandler::class_name() const noexcept
{
    return "asg::CloseHandler";
}

} // namespace asg
