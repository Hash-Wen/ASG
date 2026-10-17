#include <asg/io/json_output.h>

#include <asg/io/logger.h>

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <cstdint>
#include <map>
#include <string>
#include <type_traits>
#include <utility>

namespace asg
{

namespace
{

// 单个 rapidjson 值的紧凑文本（数值走 rapidjson 的 dtoa ⇒ 最短且往返无损）。
std::string value_to_text(const rapidjson::Value& value)
{
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> writer{buffer};
    value.Accept(writer);
    return std::string{buffer.GetString(), buffer.GetSize()};
}

// 带引号 + 转义的 JSON 字符串字面量。
std::string quoted(const std::string& str)
{
    rapidjson::Value value{str.c_str(), static_cast<rapidjson::SizeType>(str.size())};
    return value_to_text(value);
}

} // namespace

// ---------------------------------------------------------------------------
// Impl：把「属性名 + 值」累积成 `键 → JSON 值文本` 的**字典序**表。
//
// 为什么不直接持一个 `rapidjson::Document` 对象：`Output` 的写入是**流式**的
// （块按自己的顺序调 `write`），而我们需要**确定性**输出 ⇒ 用 `std::map` 收集
// 即天然获得字典序；每个值用局部 Writer 序列化（配置块很小，成本可忽略）。
// ---------------------------------------------------------------------------
struct JsonOutput::Impl
{
    std::string current_key;
    bool key_ready = false;
    std::map<std::string, std::string> members;

    void store(const rapidjson::Value& value)
    {
        if (!key_ready)
        {
            warn("JsonOutput: 未先写属性名就写值 ⇒ 跳过（键 [{}]）", current_key);
            return;
        }
        members[current_key] = value_to_text(value);
    }

    // 数值（整型 / 浮点）：num == 1 ⇒ 标量；否则 ⇒ number 数组。
    template<typename T>
    void store_numbers(size_t num, const T* value)
    {
        if (num == 1)
        {
            store(make_number(value[0]));
            return;
        }

        rapidjson::Document array;
        array.SetArray();
        array.Reserve(static_cast<rapidjson::SizeType>(num), array.GetAllocator());
        for (size_t i = 0; i < num; ++i)
        {
            array.PushBack(make_number(value[i]), array.GetAllocator());
        }
        store(array);
    }

    // 浮点走 double / 整型走 int64 / uint64 —— 与值约定 §4.1 一致
    // （整型**不走 double**，避免 53 位截断）。
    template<typename T>
    static rapidjson::Value make_number(T value)
    {
        if constexpr (std::is_floating_point_v<T>)
        {
            return rapidjson::Value{static_cast<double>(value)};
        }
        else if constexpr (std::is_signed_v<T>)
        {
            return rapidjson::Value{static_cast<int64_t>(value)};
        }
        else
        {
            return rapidjson::Value{static_cast<uint64_t>(value)};
        }
    }
};

JsonOutput::JsonOutput() : Output(), impl_(std::make_unique<Impl>())
{
}

JsonOutput::JsonOutput(ref_ptr<const IoOptions> options) : Output(std::move(options)), impl_(std::make_unique<Impl>())
{
}

JsonOutput::~JsonOutput() = default;

void JsonOutput::write_property_name(const char* property_name)
{
    impl_->current_key = property_name != nullptr ? property_name : std::string{};
    impl_->key_ready = true;
}

void JsonOutput::write_end_of_line()
{
    // 结构化后端：成员在 `write(..)` 时即已落表，此处只需闭合"当前键"。
    impl_->key_ready = false;
}

void JsonOutput::write(size_t num, const int8_t* value) { impl_->store_numbers(num, value); }
void JsonOutput::write(size_t num, const uint8_t* value) { impl_->store_numbers(num, value); }
void JsonOutput::write(size_t num, const int16_t* value) { impl_->store_numbers(num, value); }
void JsonOutput::write(size_t num, const uint16_t* value) { impl_->store_numbers(num, value); }
void JsonOutput::write(size_t num, const int32_t* value) { impl_->store_numbers(num, value); }
void JsonOutput::write(size_t num, const uint32_t* value) { impl_->store_numbers(num, value); }
void JsonOutput::write(size_t num, const int64_t* value) { impl_->store_numbers(num, value); }
void JsonOutput::write(size_t num, const uint64_t* value) { impl_->store_numbers(num, value); }
void JsonOutput::write(size_t num, const float* value) { impl_->store_numbers(num, value); }
void JsonOutput::write(size_t num, const double* value) { impl_->store_numbers(num, value); }

void JsonOutput::write(size_t num, const vec3* value)
{
    // vec3 = number 数组（值约定 §4.1，与 glTF 一致）；多值 ⇒ 数组的数组。
    if (num == 1)
    {
        rapidjson::Document array;
        array.SetArray();
        (void)array.GetAllocator();
        array.PushBack(rapidjson::Value{static_cast<double>(value->x)}, array.GetAllocator());
        array.PushBack(rapidjson::Value{static_cast<double>(value->y)}, array.GetAllocator());
        array.PushBack(rapidjson::Value{static_cast<double>(value->z)}, array.GetAllocator());
        impl_->store(array);
        return;
    }

    rapidjson::Document outer;
    outer.SetArray();
    for (size_t i = 0; i < num; ++i)
    {
        rapidjson::Value inner{rapidjson::kArrayType};
        inner.PushBack(rapidjson::Value{static_cast<double>(value[i].x)}, outer.GetAllocator());
        inner.PushBack(rapidjson::Value{static_cast<double>(value[i].y)}, outer.GetAllocator());
        inner.PushBack(rapidjson::Value{static_cast<double>(value[i].z)}, outer.GetAllocator());
        outer.PushBack(inner, outer.GetAllocator());
    }
    impl_->store(outer);
}

void JsonOutput::write(size_t num, const std::string* value)
{
    if (num == 1)
    {
        impl_->store(rapidjson::Value{value->c_str(), static_cast<rapidjson::SizeType>(value->size())});
        return;
    }

    rapidjson::Document array;
    array.SetArray();
    for (size_t i = 0; i < num; ++i)
    {
        array.PushBack(rapidjson::Value{value[i].c_str(), static_cast<rapidjson::SizeType>(value[i].size())},
                       array.GetAllocator());
    }
    impl_->store(array);
}

void JsonOutput::write(size_t num, const Path* value)
{
    // Path ⇒ UTF-8 字符串（值约定 §4.2 第 2 条，对齐 `Path::string()` 既有口径）。
    if (num == 1)
    {
        const std::string str = value->string();
        impl_->store(rapidjson::Value{str.c_str(), static_cast<rapidjson::SizeType>(str.size())});
        return;
    }

    rapidjson::Document array;
    array.SetArray();
    for (size_t i = 0; i < num; ++i)
    {
        const std::string str = value[i].string();
        array.PushBack(rapidjson::Value{str.c_str(), static_cast<rapidjson::SizeType>(str.size())},
                       array.GetAllocator());
    }
    impl_->store(array);
}

void JsonOutput::write(const Object* object)
{
    // 已知裁剪：配置块没有对象图（设计页 §7 风险 10 / §9.3-B3 的 warn 兜底）。
    warn("JsonOutput::write(const Object*) 不支持对象引用（配置块无对象图）⇒ 跳过：{}",
         object != nullptr ? object->class_name() : "nullptr");
}

std::string JsonOutput::text() const
{
    std::string out;
    out += '{';
    bool first = true;
    for (const auto& [key, value] : impl_->members)
    {
        if (!first)
        {
            out += ',';
        }
        first = false;
        out += quoted(key);
        out += ':';
        out += value;
    }
    out += '}';
    return out;
}

std::size_t JsonOutput::member_count() const noexcept
{
    return impl_->members.size();
}

} // namespace asg
