#pragma once

#include <pls/core/inherit.h>
#include <pls/core/visitor.h>

namespace pls
{

// ---------------------------------------------------------------------------
// CloseHandler
//
// 事件处理器：响应 Esc 键请求关闭产生事件的窗口（对齐 VSG vsg::CloseHandler）。
// 替代旧的「Window 构造里硬编码 Esc 回调」——关闭行为从窗口下沉到应用层，
// 由 Viewer 统一分发，窗口类不再感知具体按键语义。
//
// 与 VSG 的差异：PLS 单窗口模型，无多窗口 / windowOnly 分支；事件里携带的
// window 弱引用直接决定目标窗口。
// ---------------------------------------------------------------------------
class PLS_API CloseHandler : public Inherit<Visitor, CloseHandler>
{
public:
    // 工厂：无状态（目标窗口由事件携带），无需参数。
    static ref_ptr<CloseHandler> create();

    void apply(KeyPressEvent& event) override;

    const char* class_name() const noexcept override;

private:
    CloseHandler() = default;
};

} // namespace pls
