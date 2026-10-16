#include <asg/config/settings.h>

#include <asg/config/block_names.h>

#include <utility>

namespace asg
{

ref_ptr<Settings> Settings::create(ref_ptr<const Settings> parent)
{
    return ref_ptr<Settings>(new Settings(std::move(parent)));
}

Settings::Settings(ref_ptr<const Settings> parent) : parent_(std::move(parent))
{
}

Settings::~Settings() = default;

const char* Settings::class_name() const noexcept
{
    return "asg::Settings";
}

ref_ptr<Settings> Settings::derive() const
{
    // 只挂父层引用、**不搬本层的段**：子层的"继承"由 find 上溯实现（见头文件说明）。
    return ref_ptr<Settings>(new Settings(ref_ptr<const Settings>(this)));
}

void Settings::set_block_text(std::string_view name, std::string text)
{
    blocks_[std::string{name}] = std::move(text);
}

std::optional<std::string> Settings::find_block_text(std::string_view name) const
{
    if (auto it = blocks_.find(name); it != blocks_.end())
    {
        return it->second;
    }
    // 本层没有 ⇒ 沿链上溯 —— 这就是"优先级 = 链的深度"的全部实现。
    if (parent_)
    {
        return parent_->find_block_text(name);
    }
    return std::nullopt;
}

bool Settings::has_block(std::string_view name) const noexcept
{
    return blocks_.find(name) != blocks_.end();
}

void Settings::clear_block(std::string_view name)
{
    blocks_.erase(std::string{name});
}

bool Settings::is_block_name_known(std::string_view name) noexcept
{
    for (auto known : k_block_names)
    {
        if (known == name)
        {
            return true;
        }
    }
    return false;
}

} // namespace asg
