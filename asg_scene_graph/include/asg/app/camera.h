#pragma once

#include <asg/app/view_matrix.h>
#include <asg/core/copy_op.h>
#include <asg/maths/mat4.h>
#include <asg/maths/vec3.h>
#include <asg/nodes/node.h>

namespace asg
{

// ---------------------------------------------------------------------------
// Camera
//
// 相机节点：投影矩阵 + 视图矩阵 + 视口。参考 vsg::Camera 设计（Inherit<Node,
// Camera>），视图矩阵对齐 VSG 采用 ref_ptr<ViewMatrix> 策略对象（LookAt 等，
// 供 Trackball 等交互逻辑直接读写 eye/center/up），其余砍掉 state 域包装：
//   - 投影矩阵仍以 mat4 值类型表达（不引入 ProjectionMatrix state 类）；
//   - 视口以轻量 Viewport 结构表达（不引入 ViewportState state 类）。
//
// 可作为场景图节点放置（对齐 VSG「场景内相机」能力），也可作为 View 的成员。
// 提供便捷方法 set_perspective / set_look_at，复用 maths 域的
// perspective / lookAt（反深度、列主序）。
// ---------------------------------------------------------------------------
class ASG_API Camera : public Inherit<Node, Camera>
{
public:
    // 视口：像素矩形。简化自 VSG ViewportState，仅保留 origin + size，
    // 砍掉 Vulkan 依赖的 minDepth/maxDepth。
    struct Viewport
    {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
    };

    Camera();

    // 拷贝构造（配合 CopyOp 克隆体系）：矩阵与视口为纯数据，按值复制。
    Camera(const Camera& rhs, const CopyOp& copyop = {});

    // 克隆自身（必须覆写，否则 Node::clone 会把 Camera 切片成 Node）。
    ref_ptr<Object> clone(const CopyOp& copyop) const override;

    // 投影矩阵（列主序，反深度）。
    const mat4& projection_matrix() const noexcept { return projection_matrix_; }
    void set_projection_matrix(mat4 m) noexcept { projection_matrix_ = m; }

    // 视图矩阵策略对象（LookAt 等，对齐 VSG viewMatrix）。Trackball 等交互
    // 逻辑通过 cast<LookAt>() 直接读写 eye/center/up。
    ref_ptr<ViewMatrix> view_matrix() const noexcept { return view_matrix_; }
    void set_view_matrix(ref_ptr<ViewMatrix> vm) noexcept { view_matrix_ = vm; }

    // 便捷：计算视图矩阵（world → view，列主序），供投影组合。
    mat4 view_transform() const noexcept { return view_matrix_->transform(); }

    // 视口矩形。
    const Viewport& viewport() const noexcept { return viewport_; }
    void set_viewport(Viewport vp) noexcept { viewport_ = vp; }

    // 便捷构造：反深度透视投影（复用 maths::perspective，fovy 为弧度）。
    void set_perspective(float fovy_radians, float aspect_ratio, float z_near, float z_far) noexcept;

    // 便捷构造：以 LookAt 策略设置视图矩阵（eye/center/up，复用 maths::lookAt）。
    void set_look_at(const vec3& eye, const vec3& center, const vec3& up) noexcept;

    const char* class_name() const noexcept override;

protected:
    ~Camera() override;

private:
    mat4 projection_matrix_;
    ref_ptr<ViewMatrix> view_matrix_;
    Viewport viewport_;
};

} // namespace asg
