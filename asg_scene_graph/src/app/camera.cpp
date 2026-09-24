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
      viewport_(rhs.viewport_)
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
    projection_matrix_ = perspective(fovy_radians, aspect_ratio, z_near, z_far);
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
