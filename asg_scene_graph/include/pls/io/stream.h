#pragma once

#include <pls/core/ref_ptr.h>
#include <pls/core/type_name.h>
#include <pls/io/path.h>
#include <pls/maths/box.h>
#include <pls/maths/mat2.h>
#include <pls/maths/mat3.h>
#include <pls/maths/mat4.h>
#include <pls/maths/plane.h>
#include <pls/maths/quat.h>
#include <pls/maths/sphere.h>
#include <pls/maths/vec2.h>
#include <pls/maths/vec3.h>
#include <pls/maths/vec4.h>

#include <istream>
#include <ostream>
#include <set>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace pls
{

// ---------------------------------------------------------------------------
// indentation —— 流缩进辅助
//
// 用于格式化嵌套输出（如打印场景树时逐级缩进）。本身只是一个持 int 的轻量
// 结构，开销可忽略；输出时按 indent 数量打印空格。
// ---------------------------------------------------------------------------
struct indentation
{
    int indent = 0;

    indentation& operator+=(int delta)
    {
        indent += delta;
        return *this;
    }
    indentation& operator-=(int delta)
    {
        indent -= delta;
        return *this;
    }
};

[[nodiscard]] inline indentation operator+(const indentation& lhs, const int rhs)
{
    return indentation{lhs.indent + rhs};
}

[[nodiscard]] inline indentation operator-(const indentation& lhs, const int rhs)
{
    return indentation{lhs.indent - rhs};
}

inline std::ostream& operator<<(std::ostream& output, const indentation& in)
{
    for (int i = 0; i < in.indent; ++i) output.put(' ');
    return output;
}

// ---------------------------------------------------------------------------
// make_string —— 把若干可流输出的值拼接成字符串
//
// 相比逐个 std::to_string 再相加，走流可以复用本文件为 PLS 类型（Vec3/Mat4/
// ref_ptr 等）提供的 operator<< 重载，输出格式保持一致。
// ---------------------------------------------------------------------------
template<typename... Args>
[[nodiscard]] std::string make_string(const Args&... args)
{
    std::ostringstream stream;
    (stream << ... << args);
    return stream.str();
}

// ---------------------------------------------------------------------------
// maths 类型的流重载
//
// 输出格式与 VSG 对齐（分量以空格分隔），使序列化文本可被 VSG 生态工具理解。
// 矩阵采用列主序，输出时按「行」打印（遍历行 r、列 c），与数学书写习惯一致；
// 输入时按相反顺序读回，保证 round-trip 一致。
// ---------------------------------------------------------------------------

// --- Vec2 ---

template<typename T>
std::ostream& operator<<(std::ostream& output, const Vec2<T>& vec)
{
    output << vec.x << " " << vec.y;
    return output;
}

template<typename T>
std::istream& operator>>(std::istream& input, Vec2<T>& vec)
{
    input >> vec.x >> vec.y;
    return input;
}

// --- Vec3 ---

template<typename T>
std::ostream& operator<<(std::ostream& output, const Vec3<T>& vec)
{
    output << vec.x << " " << vec.y << " " << vec.z;
    return output;
}

template<typename T>
std::istream& operator>>(std::istream& input, Vec3<T>& vec)
{
    input >> vec.x >> vec.y >> vec.z;
    return input;
}

// --- Vec4 ---

template<typename T>
std::ostream& operator<<(std::ostream& output, const Vec4<T>& vec)
{
    output << vec.x << " " << vec.y << " " << vec.z << " " << vec.w;
    return output;
}

template<typename T>
std::istream& operator>>(std::istream& input, Vec4<T>& vec)
{
    input >> vec.x >> vec.y >> vec.z >> vec.w;
    return input;
}

// --- Quat ---

template<typename T>
std::ostream& operator<<(std::ostream& output, const Quat<T>& q)
{
    output << q.x << " " << q.y << " " << q.z << " " << q.w;
    return output;
}

template<typename T>
std::istream& operator>>(std::istream& input, Quat<T>& q)
{
    input >> q.x >> q.y >> q.z >> q.w;
    return input;
}

// --- Plane（法线 + 距离，4 分量）---

template<typename T>
std::ostream& operator<<(std::ostream& output, const Plane<T>& p)
{
    output << p.value[0] << " " << p.value[1] << " " << p.value[2] << " " << p.value[3];
    return output;
}

template<typename T>
std::istream& operator>>(std::istream& input, Plane<T>& p)
{
    input >> p.value[0] >> p.value[1] >> p.value[2] >> p.value[3];
    return input;
}

// --- Sphere（球心 + 半径，4 分量）---

template<typename T>
std::ostream& operator<<(std::ostream& output, const Sphere<T>& sp)
{
    output << sp.value[0] << " " << sp.value[1] << " " << sp.value[2] << " " << sp.value[3];
    return output;
}

template<typename T>
std::istream& operator>>(std::istream& input, Sphere<T>& sp)
{
    input >> sp.value[0] >> sp.value[1] >> sp.value[2] >> sp.value[3];
    return input;
}

// --- Mat2 / Mat3 / Mat4（列主序存储，按行输出）---

template<typename T>
std::ostream& operator<<(std::ostream& output, const Mat2<T>& mat)
{
    output << "\n";
    for (std::size_t r = 0; r < 2; ++r)
    {
        output << "    ";
        for (std::size_t c = 0; c < 2; ++c)
        {
            output << mat(c, r) << (c + 1 < 2 ? " " : "");
        }
        output << "\n";
    }
    return output;
}

template<typename T>
std::istream& operator>>(std::istream& input, Mat2<T>& mat)
{
    for (std::size_t r = 0; r < 2; ++r)
    {
        for (std::size_t c = 0; c < 2; ++c)
        {
            input >> mat(c, r);
        }
    }
    return input;
}

template<typename T>
std::ostream& operator<<(std::ostream& output, const Mat3<T>& mat)
{
    output << "\n";
    for (std::size_t r = 0; r < 3; ++r)
    {
        output << "    ";
        for (std::size_t c = 0; c < 3; ++c)
        {
            output << mat(c, r) << (c + 1 < 3 ? " " : "");
        }
        output << "\n";
    }
    return output;
}

template<typename T>
std::istream& operator>>(std::istream& input, Mat3<T>& mat)
{
    for (std::size_t r = 0; r < 3; ++r)
    {
        for (std::size_t c = 0; c < 3; ++c)
        {
            input >> mat(c, r);
        }
    }
    return input;
}

template<typename T>
std::ostream& operator<<(std::ostream& output, const Mat4<T>& mat)
{
    output << "\n";
    for (std::size_t r = 0; r < 4; ++r)
    {
        output << "    ";
        for (std::size_t c = 0; c < 4; ++c)
        {
            output << mat(c, r) << (c + 1 < 4 ? " " : "");
        }
        output << "\n";
    }
    return output;
}

template<typename T>
std::istream& operator>>(std::istream& input, Mat4<T>& mat)
{
    for (std::size_t r = 0; r < 4; ++r)
    {
        for (std::size_t c = 0; c < 4; ++c)
        {
            input >> mat(c, r);
        }
    }
    return input;
}

// --- Box（最小角 + 最大角）---

template<typename T>
std::ostream& operator<<(std::ostream& output, const Box<T>& bx)
{
    output << "\n";
    output << "    " << bx.min << "\n";
    output << "    " << bx.max << "\n";
    return output;
}

template<typename T>
std::istream& operator>>(std::istream& input, Box<T>& bx)
{
    input >> bx.min >> bx.max;
    return input;
}

// ---------------------------------------------------------------------------
// ref_ptr 的流输出
//
// 打印为 ref_ptr<T>(class_name 指针) 的形式，便于调试对象图时区分类型与地址。
// 只输出不读入：指针无法从文本安全恢复，反序列化由 ObjectFactory 重建对象完成。
// ---------------------------------------------------------------------------
template<typename T>
std::ostream& operator<<(std::ostream& output, const ref_ptr<T>& ptr)
{
    if (ptr)
        output << "ref_ptr<" << type_name<T>() << ">(" << ptr->class_name() << " " << ptr.get() << ")";
    else
        output << "ref_ptr<" << type_name<T>() << ">(nullptr)";
    return output;
}

// ---------------------------------------------------------------------------
// std::pair 流重载
// ---------------------------------------------------------------------------

template<typename T, typename R>
std::ostream& operator<<(std::ostream& output, const std::pair<T, R>& pr)
{
    output << pr.first << " " << pr.second;
    return output;
}

template<typename T, typename R>
std::istream& operator>>(std::istream& input, std::pair<T, R>& pr)
{
    input >> pr.first >> pr.second;
    return input;
}

// ---------------------------------------------------------------------------
// 枚举通用流输出
//
// 以底层整型值输出，使 enum class（如 FileType）可直接流输出。
// VSG 原版用 std::enable_if 把 T 置于非推导上下文（靠第二参数推导），
// PLS 改用 C++20 约束，语义更直观且错误信息更清晰。
// ---------------------------------------------------------------------------
template<typename T>
    requires std::is_enum_v<T>
std::ostream& operator<<(std::ostream& stream, const T& e)
{
    return stream << static_cast<std::underlying_type_t<T>>(e);
}

// ---------------------------------------------------------------------------
// Path 流重载（内部按平台宽窄存储，统一按 UTF-8 出入流）
// ---------------------------------------------------------------------------

inline std::ostream& operator<<(std::ostream& output, const Path& path)
{
    output << path.string();
    return output;
}

inline std::istream& operator>>(std::istream& input, Path& path)
{
    std::string str;
    input >> str;
    path = str;
    return input;
}

// ---------------------------------------------------------------------------
// 容器流重载（vector / set）
//
// 输出为 { a, b, c } 形式（空容器输出 {}）。读入 vector 时按「先读元素个数，
// 再逐个读入」的格式（与 VSG 一致），因此必须先写入 size()。
// ---------------------------------------------------------------------------

template<typename T>
std::ostream& operator<<(std::ostream& output, const std::vector<T>& values)
{
    if (values.empty())
        output << "{}";
    else
    {
        output << "{ ";

        output << values.front();
        for (std::size_t i = 1; i < values.size(); ++i)
        {
            output << ", " << values[i];
        }

        output << " }";
    }
    return output;
}

template<typename T>
std::ostream& operator<<(std::ostream& output, const std::set<T>& values)
{
    if (values.empty())
        output << "{}";
    else
    {
        output << "{ ";

        bool first = true;
        for (const auto& v : values)
        {
            if (!first)
                output << ", ";
            else
                first = false;

            output << v;
        }

        output << " }";
    }
    return output;
}

} // namespace pls
