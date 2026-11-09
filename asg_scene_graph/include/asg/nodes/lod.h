#pragma once

// ---------------------------------------------------------------------------
// LOD —— 层次细节节点（roadmap_v8 B.3，对齐 osg::LOD 的多级 range 语义）。
//
// 与 `osg::LOD` 一致：每个子节点带一个 `[min_range, max_range]`；按相机到 `bound.center`
// 的距离（`DistanceFromEyePoint`）或物体在屏幕上的像素占比（`PixelSizeOnScreen`）选
// **至多一个**子节点。
//
// 为什么不是 VSG 的 2 级简化（`array<Child,2>`）：OSGB（OSG 倾斜摄影）是**多级瓦片树**，
// 需要多级 range。
//
// 选择时机：**收集期**（`backend/scene_collect` 的 `collect_draw_children`）调
// `select_child()`，只递归选中的子节点 —— 通用 Visitor 无相机上下文，故 `traverse`
// 仍是全遍历（与 `Group` 一致），不在这里做相机相关选择。
// ---------------------------------------------------------------------------

#include <asg/core/copy_op.h>
#include <asg/export.h>
#include <asg/maths/sphere.h>
#include <asg/maths/vec3.h>
#include <asg/nodes/bound.h> // 对外唯一包围体表示（`Bound`）；`maths/sphere.h` 仅内部原语
#include <asg/nodes/group.h>

#include <cstdint>
#include <vector>

namespace asg
{

// 中心点选取方式（对齐 `osg::LOD::CenterMode`）。
enum class CenterMode : std::uint8_t
{
    BoundingSphereCenter = 0, // 默认：用 `bound.center`
    UserDefinedCenter = 1,    // 用显式设置的 `bound.center`
};

// 范围语义（对齐 `osg::LOD::RangeMode`）。
enum class RangeMode : std::uint8_t
{
    DistanceFromEyePoint = 0, // 默认：相机到 `center` 的世界距离
    PixelSizeOnScreen = 1,    // 物体在屏幕上的像素占比（OSGB 倾斜摄影惯用）
};

// 多级 LOD 节点（`Group` 派生：复用 children 容器与遍历；选择由收集期读 range 决定）。
class ASG_API LOD : public Inherit<Group, LOD>
{
public:
    struct Range
    {
        float min_range = 0.0f;
        float max_range = 1.0f;
    };

    LOD() = default;
    LOD(const LOD& rhs, const CopyOp& copyop = {});
    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;

    // 包围体（世界空间，`Bound` 体系 —— 见 `bound.h` 头注释）。
    // `nullptr` = 未设置 ⇒ `select_child` 返回 -1（安全失败：`PagedLOD` 不会加载、收集期走 fallback）。
    ref_ptr<Bound> bound;
    CenterMode center_mode = CenterMode::BoundingSphereCenter;
    RangeMode range_mode = RangeMode::DistanceFromEyePoint;
    // 与 `children()` 并行的每子节点 range（长度须一致；`add_child` 保证同步）。
    std::vector<Range> ranges;

    // 追加子节点 + 其 [min,max] range（保持 ranges 与 children 同步）。
    void add_child(ref_ptr<Node> node, float min_range, float max_range);

    // 选当前应显示的子节点索引（-1 = 无）。收集期调用。
    // screen_height：视口高（像素）；fov_y：垂直视场角（弧度，仅 PixelSizeOnScreen 用）。
    [[nodiscard]] int select_child(const dvec3& eye, double screen_height, double fov_y) const;

    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~LOD() override;
};

} // namespace asg
