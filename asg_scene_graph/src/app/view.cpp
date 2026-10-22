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
    // v7 `V7.5`：骨架是**纯数据**（关节指针 + 逆绑定矩阵），按值复制即可；
    // 关节指针仍指向同一批 `MatrixTransform`（场景图克隆时的既有语义：指针不随 deep copy 重映射）。
    skeletons_ = rhs.skeletons_;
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
