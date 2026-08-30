#pragma once

#include <pls/core/copy_op.h>
#include <pls/maths/mat4.h>
#include <pls/maths/vec3.h>
#include <pls/nodes/node.h>

namespace pls
{

// ---------------------------------------------------------------------------
// Camera
//
// 相机节点：投影矩阵 + 视图矩阵 + 视口。参考 vsg::Camera 设计（Inherit<Node,
// Camera>），但按 PLS 决策砍掉 state 域包装：
//   - VSG 原版投影/视图矩阵用 ref_ptr<ProjectionMatrix>/ref_ptr<ViewMatrix>
//     （state 域类），视口用 ref_ptr<ViewportState>；
//   - PLS 直接以 mat4 值类型 + 轻量 Viewport 结构表达，不引入 state 域。
//
// 可作为场景图节点放置（对齐 VSG「场景内相机」能力），也可作为 View 的成员。
// 提供便捷方法 set_perspective / set_look_at，复用 maths 域的
// perspective / lookAt（反深度、列主序）。
// ---------------------------------------------------------------------------
class PLS_API Camera : public Inherit<Node, Camera>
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

    // 视图矩阵（列主序）。
    const mat4& view_matrix() const noexcept { return view_matrix_; }
    void set_view_matrix(mat4 m) noexcept { view_matrix_ = m; }

    // 视口矩形。
    const Viewport& viewport() const noexcept { return viewport_; }
    void set_viewport(Viewport vp) noexcept { viewport_ = vp; }

    // 便捷构造：反深度透视投影（复用 maths::perspective，fovy 为弧度）。
    void set_perspective(float fovy_radians, float aspect_ratio, float z_near, float z_far) noexcept;

    // 便捷构造：视图矩阵（复用 maths::lookAt）。
    void set_look_at(const vec3& eye, const vec3& center, const vec3& up) noexcept;

    const char* class_name() const noexcept override;

protected:
    ~Camera() override;

private:
    mat4 projection_matrix_;
    mat4 view_matrix_;
    Viewport viewport_;
};

} // namespace pls
