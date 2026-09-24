#pragma once

#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

#include <asg/core/object.h>
#include <asg/core/ref_ptr.h>

namespace asg
{

// ---------------------------------------------------------------------------
// 值/指针比较工具，参考 vsg::compare.h 设计。提供带容差的数值比较、容器
// 逐元素比较与指针解引用比较，供状态合并、去重、单元测试等场景复用。
//
// 说明：
//   - compare_value 的泛型版本对浮点使用 epsilon 容差，对整数自动退化为
//     精确比较（numeric_limits<int>::epsilon() == 0），无需特化。
//   - compare_pointer 在指针不同但均非空时比较指向的值，是侵入式体系下
//     比较两个引用计数对象内容的惯用方式。
// ---------------------------------------------------------------------------

// 数值容差比较：两标量之差不超过 epsilon 即视为相等。
// 默认使用类型自身的机器精度。
template<typename T>
bool compare_value(T lhs, T rhs, T epsilon = std::numeric_limits<T>::epsilon())
{
    return std::abs(lhs - rhs) <= epsilon;
}

// 容器逐元素比较：长度不同直接不等，否则逐元素用 operator== 比较。
template<typename T>
bool compare_value(const std::vector<T>& lhs, const std::vector<T>& rhs)
{
    if (lhs.size() != rhs.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < lhs.size(); ++i)
    {
        if (!(lhs[i] == rhs[i]))
        {
            return false;
        }
    }
    return true;
}

// 指针比较：同一指针视为相等；不同指针在两者均非空时比较其指向的值。
// 空指针与非空指针视为不等。
template<typename T>
bool compare_pointer(const T* lhs, const T* rhs)
{
    return (lhs == rhs) || (lhs != nullptr && rhs != nullptr && *lhs == *rhs);
}

// ref_ptr 版：转发到裸指针比较。
template<typename T>
bool compare_pointer(const ref_ptr<T>& lhs, const ref_ptr<T>& rhs)
{
    return compare_pointer(lhs.get(), rhs.get());
}

// Object 比较：同一指针视为相等；不同指针在两者均非空时走 is_same_object
// （当前为指针相等语义）。对应 vsg::compare_objects，后续 Object 具备内容
// 比较能力（元数据/状态）后在此扩展，调用点无需改动。
inline bool compare_objects(const Object* lhs, const Object* rhs)
{
    return (lhs == rhs) || (lhs != nullptr && rhs != nullptr && lhs->is_same_object(*rhs));
}

// ref_ptr 版：转发到裸指针比较。
template<typename T>
bool compare_objects(const ref_ptr<T>& lhs, const ref_ptr<T>& rhs)
{
    return compare_objects(lhs.get(), rhs.get());
}

} // namespace asg
