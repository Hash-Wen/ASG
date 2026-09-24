#pragma once

#include <algorithm>
#include <set>
#include <vector>

namespace asg
{

// ---------------------------------------------------------------------------
// 容器包含判断工具，参考 vsg::contains.h 设计。提供 set / vector / 参数包
// 三种重载，供遍历过滤、资源查找等场景复用。
//
// 说明：
//   - set 版本用 count != 0 判断命中（set 中重复计数无意义，但语义直白，
//     与 vector 版本风格统一，保持原版写法）。
//   - vector 版本用 std::find 顺序查找，命中即返回 true。
//   - 参数包版本用折叠表达式展开为 (value == arg1) || (value == arg2) || ...
// ---------------------------------------------------------------------------

// set 容器包含判断。
template<typename T>
bool contains(const T& value, const std::set<T>& container)
{
    return container.count(value) != 0;
}

// vector 容器包含判断。
template<typename T>
bool contains(const T& value, const std::vector<T>& container)
{
    return std::find(container.begin(), container.end(), value) != container.end();
}

// 参数列表包含判断：value 与任一参数相等即返回 true。
template<typename T, typename... Args>
bool contains(const T& value, const Args&... args)
{
    return ((value == args) || ...);
}

} // namespace asg
