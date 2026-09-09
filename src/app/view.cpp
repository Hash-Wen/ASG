#include <pls/app/view.h>

#include <utility>

namespace pls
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
    // E.4 灯光列表克隆：逐灯经 copyop（未登记的灯返回自身强引用，浅拷贝语义）。
    lights_.reserve(rhs.lights_.size());
    for (const auto& light : rhs.lights_)
    {
        lights_.push_back(light ? copyop(light) : ref_ptr<Light>{});
    }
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
    return "pls::View";
}

} // namespace pls
