#include <asg/nodes/matrix_transform.h>

#include <asg/io/input.h>
#include <asg/io/output.h>

#include <string>
#include <utility>

namespace asg
{

namespace
{
// mat4 数值比较：按「列外行内」分量逐一比较（与 read/write 的 key 顺序一致）。
int compare_mat(const mat4& lhs, const mat4& rhs)
{
    for (int c = 0; c < 4; ++c)
    {
        for (int r = 0; r < 4; ++r)
        {
            const float a = lhs.value[c][r];
            const float b = rhs.value[c][r];
            if (a != b)
            {
                return a < b ? -1 : 1;
            }
        }
    }
    return 0;
}
} // namespace

MatrixTransform::MatrixTransform(const MatrixTransform& rhs, const CopyOp& copyop)
    : Inherit<Group, MatrixTransform>(rhs, copyop), matrix(rhs.matrix)
{
}

MatrixTransform::~MatrixTransform()
{
}

ref_ptr<Object> MatrixTransform::clone(const CopyOp& copyop) const
{
    return MatrixTransform::create(*this, copyop);
}

const char* MatrixTransform::class_name() const noexcept
{
    return "asg::MatrixTransform";
}

void MatrixTransform::read(Input& input)
{
    Group::read(input);
    // 16 分量（列外行内）逐项读写；key 形如 matrix.r.c。
    for (int c = 0; c < 4; ++c)
    {
        for (int r = 0; r < 4; ++r)
        {
            const std::string key = "matrix." + std::to_string(r) + "." + std::to_string(c);
            input.read_value<float>(key.c_str(), matrix.value[c][r]);
        }
    }
}

void MatrixTransform::write(Output& output) const
{
    Group::write(output);
    for (int c = 0; c < 4; ++c)
    {
        for (int r = 0; r < 4; ++r)
        {
            const std::string key = "matrix." + std::to_string(r) + "." + std::to_string(c);
            output.write_value<float>(key.c_str(), matrix.value[c][r]);
        }
    }
}

int MatrixTransform::compare(const Object& rhs) const
{
    if (int r = Group::compare(rhs); r != 0)
    {
        return r;
    }
    const auto& other = static_cast<const MatrixTransform&>(rhs);
    return compare_mat(matrix, other.matrix);
}

} // namespace asg
