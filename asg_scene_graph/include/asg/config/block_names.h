#pragma once

// ---------------------------------------------------------------------------
// 配置块名字表 + 编译期把关（`decisions.md` **D106** 口径 ②；设计页
// `docs/planning/config_options.md` §3.2）
//
// 键方案 = **字符串短名**（块自带 `k_options_name`）+ **集中名字表** + **编译期双向把关**。
// 短名**同时是 JSON 段名** ⇒ 它是对外契约：改块**类名**不破配置，改**本表里的名字**
// 才是破坏性变更（本机制唯一不可逆项，见设计页 §6 风险 6）。
//
// 为什么需要"集中出现一次"：C++20 **没有跨 TU 的编译期全局注册表** ⇒ 编译期查重的
// 唯一可行前提就是"名字在某处集中出现一次"，下面这张表即那个"某处"。
//
// 三道把关：
//   ① `block_names_unique()`：两个块同名 ⇒ `static_assert` **编译失败**；
//   ② `SettingBlock` concept：新块忘了进表 ⇒ 在 `Settings::set<T>` / `find<T>` 处
//      **编译失败**（"漏登记"）；
//   ③ 表里留了**过期名字** ⇒ 编译期查不出（无消费者）⇒ 由单测兜（`tests/config/`）。
//
// 顺带收益：这张表**同时是判据 4（fail-closed）的"合法段名集合"** —— JSON 导入时
// "未知段名" = 不在表里 ⇒ 判别依据免费拿到（`Settings::is_block_name_known`）。
// ---------------------------------------------------------------------------

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <string_view>

namespace asg
{

// ---------------------------------------------------------------------------
// 集中名字表：**段名 ↔ 类型**在本构建内的唯一真源。
//
// 新增一个配置块的完整动作 = ① 块加 `static constexpr const char* k_options_name`；
// ② 在此加一行短名。两处名字必须一致（否则 concept 挡下）。
// ---------------------------------------------------------------------------
inline constexpr std::array k_block_names{
    std::string_view{"render"},    // RenderSettings（state/render_settings.h）
    std::string_view{"trackball"}, // TrackballSettings（app/trackball_settings.h）
};

// ---------------------------------------------------------------------------
// 把关 ①：表内查重（编译期）。
//
// 为什么不用 `std::set` / 运行期查：名字是**编译期常量**，重名应当在**编译期**就炸，
// 而不是等到某台机器上跑到某个分支才 warn。
// ---------------------------------------------------------------------------
consteval bool block_names_unique()
{
    auto copy = k_block_names;
    std::sort(copy.begin(), copy.end());
    for (std::size_t i = 1; i < copy.size(); ++i)
    {
        if (copy[i] == copy[i - 1])
        {
            return false;
        }
    }
    return true;
}

static_assert(block_names_unique(), "配置块名重复（k_block_names 中有同名段）");

// ---------------------------------------------------------------------------
// 把关 ②：登记检查 + `SettingBlock` concept。
//
// ⚠️ 实现要点（**勿退回直写版**）：`HasOptionsName` 先探"有没有这个名字"，`block_registered`
//    再用 `if constexpr` 分支查表。若把 `T::k_options_name` 直接写进 `block_registered`
//    的**函数体**（无保护），则对 `SettingBlock<int>` 这类"根本没有名字"的类型会在
//    concept 求值处**硬错**（consteval 函数体不是 SFINAE 上下文）—— 那样就没法写
//    `!SettingBlock<T>` 的反向断言了。
// ---------------------------------------------------------------------------
template<typename T>
concept HasOptionsName = requires {
    { T::k_options_name } -> std::convertible_to<const char*>;
};

template<typename T>
consteval bool block_registered()
{
    if constexpr (HasOptionsName<T>)
    {
        for (auto n : k_block_names)
        {
            if (n == std::string_view{T::k_options_name})
            {
                return true;
            }
        }
    }
    return false;
}

// 合法的配置块：有短名，且短名**已登记**进表。
// 表的另一重身份见文件头「顺带收益」：它同时是判据 4 的合法段名集合。
template<typename T>
concept SettingBlock = HasOptionsName<T> && block_registered<T>();

} // namespace asg
