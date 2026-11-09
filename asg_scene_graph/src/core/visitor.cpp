// Visitor / ConstVisitor 的 apply 降级转调实现（P1-V，2026-09-04）。
//
// 对齐 VSG Visitor.cpp 的语义：除 apply(Object&)（链终点，空实现）外，每个
// apply(X&) 向上转调其继承层级的直接基类。转调以非限定名调用虚函数 apply：
// 若访问者（*this 的动类型）覆写了目标重载，则虚派发命中覆写；否则落回基类
// Visitor::apply 继续逐级上抛，直到 apply(Object&) 静默终止。
//
// 本 TU 是「派发枢纽」：降级转调需要各类型的完整定义（static_cast 目标），故
// 此处 include nodes/app/ui 各域头；visitor.h / const_visitor.h 保持前向声明，
// 头文件仍不依赖具体节点头（规避 node.h→inherit.h→visitor.h 循环包含）。

#include <asg/core/visitor.h>
#include <asg/core/const_visitor.h>
#include <asg/core/asset.h>
#include <asg/core/data.h>
#include <asg/core/objects.h>

// external.h 的 options 成员为 ref_ptr<IoOptions>（前向声明），实例化需完整类型，
// 故先引入 io/io_options.h（external.cpp 同款处理）。
#include <asg/io/io_options.h>
#include <asg/core/external.h>

#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/nodes/mesh.h>
#include <asg/nodes/node.h>

#include <asg/app/camera.h>
#include <asg/app/view.h>
#include <asg/app/view_matrix.h>
#include <asg/app/viewer.h>
#include <asg/app/window.h>

#include <asg/ui/frame_event.h>
#include <asg/ui/key_event.h>
#include <asg/ui/pointer_event.h>
#include <asg/ui/scroll_wheel_event.h>
#include <asg/ui/ui_event.h>
#include <asg/ui/window_event.h>

namespace asg
{

// ---------------------------------------------------------------------------
// Visitor：非 const 降级转调链
// 链终点 apply(Object&) 为空；Data 家族（Value/Array 等）不经各自 apply 派发，
// 由继承 accept 手动转调 apply(Data&)，故 apply(Data&) 下再转 apply(Object&)。
// ---------------------------------------------------------------------------
void Visitor::apply(Object&) {}

void Visitor::apply(Data& data) { apply(static_cast<Object&>(data)); }

void Visitor::apply(External& external) { apply(static_cast<Object&>(external)); }

void Visitor::apply(Objects& objects) { apply(static_cast<Object&>(objects)); }

void Visitor::apply(Asset& asset) { apply(static_cast<Object&>(asset)); }

void Visitor::apply(Node& node) { apply(static_cast<Asset&>(node)); }

void Visitor::apply(Group& group) { apply(static_cast<Node&>(group)); }

void Visitor::apply(Geometry& geometry) { apply(static_cast<Node&>(geometry)); }
void Visitor::apply(Mesh& mesh) { apply(static_cast<Node&>(mesh)); }

void Visitor::apply(Camera& camera) { apply(static_cast<Node&>(camera)); }

void Visitor::apply(View& view) { apply(static_cast<Group&>(view)); }

void Visitor::apply(Window& window) { apply(static_cast<Object&>(window)); }

void Visitor::apply(Viewer& viewer) { apply(static_cast<Object&>(viewer)); }

void Visitor::apply(ViewMatrix& view_matrix) { apply(static_cast<Object&>(view_matrix)); }

void Visitor::apply(LookAt& look_at) { apply(static_cast<ViewMatrix&>(look_at)); }

// ui 事件族：UIEvent 事件树与节点/数据树独立，各自上抛至 apply(Object&)。
void Visitor::apply(UIEvent& event) { apply(static_cast<Object&>(event)); }

void Visitor::apply(WindowEvent& event) { apply(static_cast<UIEvent&>(event)); }

void Visitor::apply(CloseWindowEvent& event) { apply(static_cast<WindowEvent&>(event)); }

void Visitor::apply(FocusInEvent& event) { apply(static_cast<WindowEvent&>(event)); }

void Visitor::apply(FocusOutEvent& event) { apply(static_cast<WindowEvent&>(event)); }

void Visitor::apply(PointerEvent& event) { apply(static_cast<WindowEvent&>(event)); }

void Visitor::apply(ButtonPressEvent& event) { apply(static_cast<PointerEvent&>(event)); }

void Visitor::apply(ButtonReleaseEvent& event) { apply(static_cast<PointerEvent&>(event)); }

void Visitor::apply(MoveEvent& event) { apply(static_cast<PointerEvent&>(event)); }

void Visitor::apply(KeyEvent& event) { apply(static_cast<WindowEvent&>(event)); }

void Visitor::apply(KeyPressEvent& event) { apply(static_cast<KeyEvent&>(event)); }

void Visitor::apply(KeyReleaseEvent& event) { apply(static_cast<KeyEvent&>(event)); }

void Visitor::apply(ScrollWheelEvent& event) { apply(static_cast<WindowEvent&>(event)); }

// FrameEvent 不属窗口事件（对齐 VSG：vsg::FrameEvent : vsg::UIEvent），故降级到 UIEvent。
void Visitor::apply(FrameEvent& event) { apply(static_cast<UIEvent&>(event)); }

// ---------------------------------------------------------------------------
// ConstVisitor：const 降级转调链（仅 core 节点/数据/视图类型，无 ui 事件集）
// ---------------------------------------------------------------------------
void ConstVisitor::apply(const Object&) {}

void ConstVisitor::apply(const Data& data) { apply(static_cast<const Object&>(data)); }

void ConstVisitor::apply(const External& external) { apply(static_cast<const Object&>(external)); }

void ConstVisitor::apply(const Objects& objects) { apply(static_cast<const Object&>(objects)); }

void ConstVisitor::apply(const Asset& asset) { apply(static_cast<const Object&>(asset)); }

void ConstVisitor::apply(const Node& node) { apply(static_cast<const Asset&>(node)); }

void ConstVisitor::apply(const Group& group) { apply(static_cast<const Node&>(group)); }

void ConstVisitor::apply(const Geometry& geometry) { apply(static_cast<const Node&>(geometry)); }
void ConstVisitor::apply(const Mesh& mesh) { apply(static_cast<const Node&>(mesh)); }

void ConstVisitor::apply(const Camera& camera) { apply(static_cast<const Node&>(camera)); }

void ConstVisitor::apply(const View& view) { apply(static_cast<const Group&>(view)); }

void ConstVisitor::apply(const Window& window) { apply(static_cast<const Object&>(window)); }

void ConstVisitor::apply(const Viewer& viewer) { apply(static_cast<const Object&>(viewer)); }

void ConstVisitor::apply(const ViewMatrix& view_matrix) { apply(static_cast<const Object&>(view_matrix)); }

void ConstVisitor::apply(const LookAt& look_at) { apply(static_cast<const ViewMatrix&>(look_at)); }

} // namespace asg
