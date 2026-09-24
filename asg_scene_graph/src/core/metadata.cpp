#include <pls/core/metadata.h>

#include <pls/core/data.h>
#include <pls/core/value.h>
#include <pls/io/input.h>
#include <pls/io/logger.h>
#include <pls/io/output.h>

#include <cstring>
#include <utility>

namespace pls
{

Metadata::Metadata() = default;

Metadata::~Metadata() = default;

bool Metadata::add_entry(const std::string& key, const char* value)
{
    return add_entry(key, StringValue::create(value));
}

bool Metadata::set_entry(const std::string& key, const char* value)
{
    return set_entry(key, StringValue::create(value));
}

bool Metadata::is_supported_value(const ref_ptr<Data>& value)
{
    // 「是 `Data` 家族」由参数类型保证（值域收窄的第二半）；「自带显式类型标签」排除
    // `Data` 里的非值成员（`Array` / `Array2D` / `Array3D` 的 `value_kind()` 继承
    // `Data` 默认实现返回 nullptr）。⇒ 值域 = `Value<T>` 且 `ValueKindTraits<T>` 有定义（闭集）。
    return value != nullptr && value->value_kind() != nullptr;
}

Data* Metadata::checked_value(const ref_ptr<Data>& value) const
{
    if (!is_supported_value(value))
    {
        // ⚠️ 用 `warn` 而非 `assert`：域外输入是**契约内**的（返回 false），Debug 下 abort
        //    会与契约自相矛盾，也让"故意的负例测试"无法存在（先例 = ObjectFactory::create）。
        warn("Metadata: 值域只接受 Value 家族（Data::value_kind() != nullptr），已拒绝");
        return nullptr;
    }
    return value.get();
}

std::vector<std::string> Metadata::keys() const
{
    std::scoped_lock<std::mutex> guard(mutex_);
    std::vector<std::string> result;
    result.reserve(entries_.size());
    for (const auto& entry : entries_)
    {
        result.push_back(entry.first);
    }
    return result;
}

bool Metadata::has_key(const std::string& key) const
{
    std::scoped_lock<std::mutex> guard(mutex_);
    return entries_.find(key) != entries_.end();
}

std::size_t Metadata::size() const
{
    std::scoped_lock<std::mutex> guard(mutex_);
    return entries_.size();
}

bool Metadata::empty() const
{
    std::scoped_lock<std::mutex> guard(mutex_);
    return entries_.empty();
}

const Data* Metadata::entry(const std::string& key) const
{
    // ⚠️ 返回裸指针 ⇒ **出锁即失效**（锁纪律①）。跨线程/需长期持有请用 `ref_entry()`。
    std::scoped_lock<std::mutex> guard(mutex_);
    auto itr = entries_.find(key);
    return itr == entries_.end() ? nullptr : itr->second.get();
}

ref_ptr<Data> Metadata::ref_entry(const std::string& key) const
{
    // **唯一"锁内取强引用"的入口**（锁纪律①）：查找与 `+1` 在同一临界区。
    // 写成 `ref_ptr{entry(key)}` 是错的 —— 出锁到 `ref()` 之间存在 UAF 窗口
    //（另一线程可在此窗口内 remove 掉该值 ⇒ 在已释放对象上自增计数）。
    std::scoped_lock<std::mutex> guard(mutex_);
    auto itr = entries_.find(key);
    return itr == entries_.end() ? ref_ptr<Data>{} : itr->second;
}

const char* Metadata::kind(const std::string& key) const
{
    std::scoped_lock<std::mutex> guard(mutex_);
    auto itr = entries_.find(key);
    // `value_kind()` 返回 `ValueKindTraits` 中的静态字面量 ⇒ 出锁后仍有效。
    return itr == entries_.end() ? nullptr : itr->second->value_kind();
}

bool Metadata::add_entry(const std::string& key, const ref_ptr<Data>& value)
{
    if (checked_value(value) == nullptr)
    {
        return false;
    }
    std::scoped_lock<std::mutex> guard(mutex_);
    if (entries_.find(key) != entries_.end())
    {
        return false; // 仅新增：键已存在 ⇒ 不动原值（std::map::insert 语义）
    }
    entries_.emplace(key, value);
    return true;
}

bool Metadata::set_entry(const std::string& key, const ref_ptr<Data>& value)
{
    if (checked_value(value) == nullptr)
    {
        return false;
    }
    // ⚠️ 覆写时**旧值不得在锁内析构**（锁纪律②）：先摘到局部，出锁后由其析构。
    ref_ptr<Data> replaced;
    {
        std::scoped_lock<std::mutex> guard(mutex_);
        auto itr = entries_.find(key);
        if (itr == entries_.end())
        {
            entries_.emplace(key, value);
        }
        else
        {
            replaced = std::move(itr->second);
            itr->second = value;
        }
    }
    // replaced 在此（**锁外**）析构。
    return true;
}

bool Metadata::remove(const std::string& key)
{
    // 摘出到局部 ⇒ **锁外**析构（锁纪律②）。
    ref_ptr<Data> removed;
    {
        std::scoped_lock<std::mutex> guard(mutex_);
        auto itr = entries_.find(key);
        if (itr == entries_.end())
        {
            return false;
        }
        removed = std::move(itr->second);
        entries_.erase(itr);
    }
    return true;
}

std::size_t Metadata::remove(const std::vector<std::string>& keys)
{
    // 批量同理：整批在锁内**摘出**、出锁后统一析构（锁纪律②）。
    std::vector<ref_ptr<Data>> removed;
    removed.reserve(keys.size());
    {
        std::scoped_lock<std::mutex> guard(mutex_);
        for (const auto& key : keys)
        {
            auto itr = entries_.find(key);
            if (itr == entries_.end())
            {
                continue;
            }
            removed.push_back(std::move(itr->second));
            entries_.erase(itr);
        }
    }
    // removed 在此（**锁外**）析构。
    return removed.size();
}

void Metadata::clear() noexcept
{
    // 整表 swap 到局部 ⇒ **锁外**析构（`swap` 为节点操作、不抛异常，保持 noexcept）。
    std::map<std::string, ref_ptr<Data>> doomed;
    {
        std::scoped_lock<std::mutex> guard(mutex_);
        doomed.swap(entries_);
    }
    // doomed 在此（**锁外**）析构。
}

std::map<std::string, ref_ptr<Data>> Metadata::snapshot() const
{
    std::scoped_lock<std::mutex> guard(mutex_);
    return entries_;
}

void Metadata::assign(std::map<std::string, ref_ptr<Data>> entries)
{
    // 值域校验：域外/空条目**剔除**（fail-closed，不因"来自内部"而放行）。
    std::map<std::string, ref_ptr<Data>> accepted;
    for (auto& entry : entries)
    {
        if (is_supported_value(entry.second))
        {
            accepted.emplace(entry.first, std::move(entry.second));
        }
        else
        {
            warn("Metadata::assign: 条目 '{}' 为空或非 Value 家族，已剔除", entry.first);
        }
    }

    // 整表替换：旧表 swap 到局部 ⇒ **锁外**析构（锁纪律②）。
    std::map<std::string, ref_ptr<Data>> replaced;
    {
        std::scoped_lock<std::mutex> guard(mutex_);
        replaced.swap(entries_);
        entries_ = std::move(accepted);
    }
    // replaced 在此（**锁外**）析构。
}

void Metadata::write(Output& output) const
{
    // 取**快照**（持锁拷贝）后在**锁外**逐条写盘 ⇒ 序列化期不受并发增删影响，
    // 且不在锁内跑值对象的 `write()`（可能耗时、可能再取别的锁）。
    const auto entries = snapshot();
    output.write_value<uint32_t>("entry_count", static_cast<uint32_t>(entries.size()));
    for (const auto& entry : entries)
    {
        // `kind` 显式写入（提案 1 约束①）：JSON 端据此映射，不靠 C++ 类型名推断。
        std::string key = entry.first;
        std::string kind = entry.second->value_kind();
        output.write("key", key);
        output.write("kind", kind);
        output.write_object("value", entry.second.get());
    }
}

void Metadata::read(Input& input)
{
    // 表结构 = `entry_count` + 逐条 `{key, kind, value}`（显式循环，同 `Objects::read`）。
    uint32_t count = 0;
    input.read_value<uint32_t>("entry_count", count);

    std::map<std::string, ref_ptr<Data>> entries;
    for (uint32_t i = 0; i < count; ++i)
    {
        std::string key;
        std::string kind;
        input.read("key", key);
        input.read("kind", kind);
        ref_ptr<Object> value = input.read_object<Object>("value");

        Data* data = value ? value->cast<Data>() : nullptr;
        const char* actual_kind = data ? data->value_kind() : nullptr;
        // 双重校验：① 值域内（有 kind）；② **与写入时的标签一致**（流自描述 ⇒ 可校验）。
        // 不符则丢弃该条（fail-closed），不把坏数据带进表。
        if (actual_kind == nullptr || kind != actual_kind)
        {
            warn("Metadata::read: 条目 '{}' 的值不在值域内或 kind 不符（写入 '{}' / 实际 '{}'），已丢弃",
                 key,
                 kind,
                 actual_kind != nullptr ? actual_kind : "<无标签>");
            continue;
        }
        entries.emplace(std::move(key), ref_ptr<Data>{data});
    }
    assign(std::move(entries));
}

int Metadata::compare(const Metadata& rhs) const
{
    // 两把锁：`std::scoped_lock` 内部采用 `std::lock` 的**防死锁**算法，同时锁两把是安全的
    //（A/B 与 B/A 并发比较不会死锁）。且期间**不做任何引用计数增减**（锁纪律③）。
    std::scoped_lock guard(mutex_, rhs.mutex_);

    auto lhs_itr = entries_.begin();
    auto rhs_itr = rhs.entries_.begin();
    for (; lhs_itr != entries_.end() && rhs_itr != rhs.entries_.end(); ++lhs_itr, ++rhs_itr)
    {
        if (lhs_itr->first != rhs_itr->first)
        {
            return lhs_itr->first < rhs_itr->first ? -1 : 1;
        }
        // 同键：**先比类型标签、再比内容**（M4 由"指针值比较"升级为内容比较，修 TF8）
        // ⇒ round-trip 断言可直接用 `compare() == 0`。
        const Data* lhs_value = lhs_itr->second.get();
        const Data* rhs_value = rhs_itr->second.get();
        if (lhs_value == nullptr || rhs_value == nullptr)
        {
            return lhs_value == rhs_value ? 0 : (lhs_value == nullptr ? -1 : 1);
        }
        const int kind_result = std::strcmp(lhs_value->value_kind(), rhs_value->value_kind());
        if (kind_result != 0)
        {
            return kind_result < 0 ? -1 : 1;
        }
        const int value_result = lhs_value->compare_value(*rhs_value);
        if (value_result != 0)
        {
            return value_result < 0 ? -1 : 1;
        }
    }
    // 前缀相同：项数少者在前。
    if (lhs_itr == entries_.end() && rhs_itr == rhs.entries_.end())
    {
        return 0;
    }
    return lhs_itr == entries_.end() ? -1 : 1;
}

} // namespace pls
