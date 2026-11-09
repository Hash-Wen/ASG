// ---------------------------------------------------------------------------
// LOD 演示（v8 B.3）：一个球，**近处高细分、远处低细分**。
// 用鼠标滚轮拉近/拉远，观察球在"距离 12"处从低分辨率（segments=8，明显棱角）
// 切到高分辨率（segments=32，光滑）。
// ---------------------------------------------------------------------------

#include <asg/app/quickstart.h>
#include <asg/maths/vec3.h>
#include <asg/nodes/geometry_builder.h>
#include <asg/nodes/group.h>
#include <asg/nodes/lod.h>
#include <asg/nodes/geometry.h> // create_sphere 返回 Geometry（ref_ptr 析构需完整类型）

int main()
{
    using namespace asg;

    auto scene = Group::create();

    // LOD 球：距离 < 12 ⇒ 高细分（32 段）；12~60 ⇒ 低细分（8 段）。
    // `LOD::bound` 是 `ref_ptr<Bound>`（v8 C7 起，见 `nodes/bound.h`）：球必须包成 `SphereBound`。
    auto lod = LOD::create();
    lod->bound = SphereBound::create(dsphere{dvec3{0.0, 0.0, 0.0}, 3.0});
    lod->add_child(create_sphere(3.0f, 32), 0.0f, 12.0f); // 近：光滑
    lod->add_child(create_sphere(3.0f, 8), 12.0f, 60.0f); // 远：棱角分明
    scene->add_child(lod);

    // 初始相机在距离 ~15（落在"远"档），滚轮拉近到 < 12 会切到高分辨率。
    QuickstartOptions options;
    options.eye = vec3{0.0f, 3.0f, 15.0f};
    options.center = vec3{0.0f, 0.0f, 0.0f};

    return show(scene, options);
}
