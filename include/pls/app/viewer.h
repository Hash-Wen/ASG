#pragma once

#include <pls/app/view.h>
#include <pls/app/window.h>
#include <pls/app/window_traits.h>
#include <pls/core/inherit.h>
#include <pls/core/ref_ptr.h>
#include <pls/nodes/node.h>

#include <utility>

namespace pls
{

// ---------------------------------------------------------------------------
// Viewer
//
// 最小可用查看器，参考 vsg::app::Viewer 设计：持有单个 View（相机 + 场景）与
// Window，run() 懒创建窗口并循环渲染，直到窗口关闭（关闭按钮或 Esc）。
//
// VSG 原版 Viewer 含多视图、command graph、线程化、动画等完整能力，PLS 最小化
// 仅保留「开窗 + 循环渲染」链路（M5 里程碑，见 docs/roadmap.md）。
// ---------------------------------------------------------------------------
class PLS_API Viewer : public Inherit<Object, Viewer>
{
public:
    Viewer() = default;

    // 窗口参数（run 前可修改，如指定渲染后端 / 窗口尺寸）。
    WindowTraits& window_traits() noexcept { return traits_; }
    const WindowTraits& window_traits() const noexcept { return traits_; }

    // 设置视图（相机 + 场景）。
    void set_view(ref_ptr<View> view) { view_ = std::move(view); }

    // 便捷重载：内部构造 View 并绑定。
    void set_view(ref_ptr<Camera> camera, ref_ptr<Node> scene_graph);

    // 运行主循环：懒创建窗口并循环渲染，直到窗口关闭。
    void run();

    const char* class_name() const noexcept override;

protected:
    ~Viewer() override;

private:
    WindowTraits traits_;
    ref_ptr<Window> window_;
    ref_ptr<View> view_;
};

} // namespace pls
