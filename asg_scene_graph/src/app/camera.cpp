#include <asg/app/camera.h>

#include <asg/maths/transform.h>

namespace asg
{

Camera::Camera()
    : view_matrix_(LookAt::create())
{
}

Camera::Camera(const Camera& rhs, const CopyOp& copyop)
    : Inherit<Node, Camera>(rhs, copyop),
      projection_matrix_(rhs.projection_matrix_),
      view_matrix_(copyop(rhs.view_matrix_)),
      viewport_(rhs.viewport_),
      fovy_(rhs.fovy_),
      aspect_(rhs.aspect_),
      z_near_(rhs.z_near_),
      z_far_(rhs.z_far_),
      perspective_active_(rhs.perspective_active_)
{
}

Camera::~Camera()
{
}

ref_ptr<Object> Camera::clone(const CopyOp& copyop) const
{
    return Camera::create(*this, copyop);
}

void Camera::set_perspective(float fovy_radians, float aspect_ratio, float z_near, float z_far) noexcept
{
    // 参数**留存**：窗口尺寸变化时 `set_aspect_ratio` 据此重算，不必重新拿到 fov/near/far。
    fovy_ = fovy_radians;
    aspect_ = aspect_ratio;
    z_near_ = z_near;
    z_far_ = z_far;
    perspective_active_ = true;
    projection_matrix_ = perspective(fovy_, aspect_, z_near_, z_far_);
}

void Camera::set_aspect_ratio(float aspect_ratio) noexcept
{
    // 只对"由 set_perspective 配置"的相机生效：自定义投影矩阵不该被窗口缩放悄悄改写。
    if (!perspective_active_ || !(aspect_ratio > 0.0f) || aspect_ratio == aspect_)
    {
        return;
    }
    aspect_ = aspect_ratio;
    projection_matrix_ = perspective(fovy_, aspect_, z_near_, z_far_);
}

void Camera::set_look_at(const vec3& eye, const vec3& center, const vec3& up) noexcept
{
    view_matrix_ = LookAt::create(eye, center, up);
}

const char* Camera::class_name() const noexcept
{
    return "asg::Camera";
}

} // namespace asg
