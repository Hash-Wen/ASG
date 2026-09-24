#include <asg/app/view.h>

#include <utility>

namespace asg
{

View::View(ref_ptr<Camera> camera, ref_ptr<Node> scene_graph) : camera_(std::move(camera))
{
    if (scene_graph)
    {
        add_child(std::move(scene_graph));
    }
}

View::View(const View& rhs, const CopyOp& copyop)
    : Inherit<Group, View>(rhs, copyop), camera_(copyop(rhs.camera_))
{
    // v5 G2 收尾：灯不再是独立列表 —— `Light` 是**场景图节点**，随基类 Group 的深拷贝
    // 一并克隆（旧实现此处单独克隆 `lights_`；该成员已移除）。
}

View::~View()
{
}

ref_ptr<Object> View::clone(const CopyOp& copyop) const
{
    return View::create(*this, copyop);
}

const char* View::class_name() const noexcept
{
    return "asg::View";
}

} // namespace asg
