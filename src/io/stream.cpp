// ---------------------------------------------------------------------------
// stream.cpp
//
// stream.h 是 header-only（全部为模板与 inline 函数），本文件不承载实现，
// 仅作为「编译期自检」并入构建：让全部流重载都被实例化一遍，确保模板体内的
// 错误（成员名写错、类型不匹配等）在构建期暴露，而非等到使用方实例化时才报。
//
// 这样 stream.h 即使暂时无人 include，也能被持续验证。
// ---------------------------------------------------------------------------

#include <pls/io/stream.h>

#include <pls/maths/transform.h>

namespace pls
{

namespace detail
{

// 覆盖 io/stream.h 提供的全部流重载类型，逐一实例化输出与输入。
[[maybe_unused]] void stream_instantiation_check(std::ostream& os, std::istream& is)
{
    const vec2 v2{};
    const vec3 v3{};
    const vec4 v4{};
    const quat q{};
    const plane pl{};
    const sphere sp{};
    const mat2 m2{};
    const mat3 m3{};
    const mat4 m4{};
    const box bx{};

    os << v2 << v3 << v4 << q << pl << sp << m2 << m3 << m4 << bx;

    vec2 v2_in{};
    vec3 v3_in{};
    vec4 v4_in{};
    quat q_in{};
    plane pl_in{};
    sphere sp_in{};
    mat2 m2_in{};
    mat3 m3_in{};
    mat4 m4_in{};
    box bx_in{};

    is >> v2_in >> v3_in >> v4_in >> q_in >> pl_in >> sp_in >> m2_in >> m3_in >> m4_in >> bx_in;

    // 枚举（依赖 is_enum_v 约束的通用重载）。
    os << FileType::Directory;

    // Path 与容器。
    const Path p{};
    const std::vector<vec3> vecs{};
    const std::set<int> ints{};
    os << p << vecs << ints;

    Path p_in{};
    is >> p_in;

    // 智能指针（仅输出）。
    const ref_ptr<Object> ptr{};
    os << ptr;

    // 缩进辅助与拼接。
    const indentation ind{4};
    os << ind;
    (void)make_string(v3, " ", m4);

    // pair 双向。
    const std::pair<vec3, int> pr_out{};
    os << pr_out;
    std::pair<vec3, int> pr_in{};
    is >> pr_in;
}

} // namespace detail

} // namespace pls
