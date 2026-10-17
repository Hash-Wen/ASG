#include <asg/io/json_input.h>

#include <asg/io/logger.h>

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace asg
{

namespace
{

// 任意 JSON 数值 → T。rapidjson 的 Get* 对类型有断言（如对 double 调 GetInt64 会
// 触发断言）⇒ 必须逐个分支判明，不能只看 IsNumber()。
template<typename T>
bool take_number(const rapidjson::Value& value, T& out)
{
    if (value.IsDouble())
    {
        out = static_cast<T>(value.GetDouble());
        return true;
    }
    if (value.IsInt64())
    {
        out = static_cast<T>(value.GetInt64());
        return true;
    }
    if (value.IsUint64())
    {
        out = static_cast<T>(value.GetUint64());
        return true;
    }
    if (value.IsInt())
    {
        out = static_cast<T>(value.GetInt());
        return true;
    }
    if (value.IsUint())
    {
        out = static_cast<T>(value.GetUint());
        return true;
    }
    return false;
}

bool take_string(const rapidjson::Value& value, std::string& out)
{
    if (!value.IsString())
    {
        return false;
    }
    out.assign(value.GetString(), value.GetStringLength());
    return true;
}

} // namespace

// ---------------------------------------------------------------------------
// Impl：文档栈（根 → 本层）+ "当前键"游标。
//
// 文档顺序是**根在前、本层在后** ⇒ 查找时从 `rbegin()`（本层）往 `rend()`（根）
// 走，第一个含该键的层胜出 = 逐键继承（近层覆盖远层）。
// ---------------------------------------------------------------------------
struct JsonInput::Impl
{
    std::vector<rapidjson::Document> docs; // 链的**根 → 本层**（本层在最后）
    const rapidjson::Value* current = nullptr;
    std::string current_key;
    std::set<std::string> consumed;
    std::size_t matched_count = 0;
    bool parse_ok = true;

    void add_document(std::string_view text)
    {
        rapidjson::Document doc;
        doc.Parse(text.data(), text.size());
        if (doc.HasParseError())
        {
            warn("JsonInput: JSON 解析失败（offset {}）⇒ 该层忽略（fail-closed）", doc.GetErrorOffset());
            parse_ok = false;
            return;
        }
        docs.push_back(std::move(doc));
    }

    template<typename T>
    void read_numbers(size_t num, T* value)
    {
        if (current == nullptr)
        {
            return; // 未匹配 ⇒ 保持块内默认值（值约定 §4.2 第 3 条）
        }

        if (num == 1)
        {
            if (!take_number(*current, value[0]))
            {
                warn("JsonInput: 键 [{}] 的值类型不符（期望数值）⇒ 保持默认", current_key);
            }
            return;
        }

        if (!current->IsArray() || current->Size() < num)
        {
            warn("JsonInput: 键 [{}] 的数组形状不符（需 {} 个数值）⇒ 保持默认", current_key, num);
            return;
        }
        for (size_t i = 0; i < num; ++i)
        {
            if (!take_number((*current)[i], value[i]))
            {
                warn("JsonInput: 键 [{}] 的第 {} 个元素类型不符 ⇒ 保持默认", current_key, i);
                return;
            }
        }
    }

    void read_strings(size_t num, std::string* value)
    {
        if (current == nullptr)
        {
            return;
        }

        if (num == 1)
        {
            if (!take_string(*current, value[0]))
            {
                warn("JsonInput: 键 [{}] 的值类型不符（期望字符串）⇒ 保持默认", current_key);
            }
            return;
        }

        if (!current->IsArray() || current->Size() < num)
        {
            warn("JsonInput: 键 [{}] 的数组形状不符（需 {} 个字符串）⇒ 保持默认", current_key, num);
            return;
        }
        for (size_t i = 0; i < num; ++i)
        {
            if (!take_string((*current)[i], value[i]))
            {
                warn("JsonInput: 键 [{}] 的第 {} 个元素类型不符 ⇒ 保持默认", current_key, i);
                return;
            }
        }
    }

    static bool take_vec3(const rapidjson::Value& value, vec3& out)
    {
        // vec3 = number 数组（值约定 §4.1，与写端 `JsonOutput::write(size_t, const vec3*)` 对称）。
        if (!value.IsArray() || value.Size() < 3)
        {
            return false;
        }
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        if (!take_number(value[0], x) || !take_number(value[1], y) || !take_number(value[2], z))
        {
            return false;
        }
        out = vec3{x, y, z};
        return true;
    }

    void read_vec3s(size_t num, vec3* value)
    {
        if (current == nullptr)
        {
            return;
        }

        if (num == 1)
        {
            if (!take_vec3(*current, value[0]))
            {
                warn("JsonInput: 键 [{}] 的形状不符（期望 3 个数值的数组）⇒ 保持默认", current_key);
            }
            return;
        }

        if (!current->IsArray() || current->Size() < num)
        {
            warn("JsonInput: 键 [{}] 的数组形状不符（需 {} 个 vec3）⇒ 保持默认", current_key, num);
            return;
        }
        for (size_t i = 0; i < num; ++i)
        {
            if (!take_vec3((*current)[i], value[i]))
            {
                warn("JsonInput: 键 [{}] 的第 {} 个元素形状不符 ⇒ 保持默认", current_key, i);
                return;
            }
        }
    }

    void read_paths(size_t num, Path* value)
    {
        if (current == nullptr)
        {
            return;
        }

        auto read_one = [](const rapidjson::Value& v, Path& out) -> bool
        {
            std::string str;
            if (!take_string(v, str))
            {
                return false;
            }
            out = str; // Path 从 UTF-8 字符串构造（值约定 §4.2 第 2 条）
            return true;
        };

        if (num == 1)
        {
            if (!read_one(*current, value[0]))
            {
                warn("JsonInput: 键 [{}] 的值类型不符（期望路径字符串）⇒ 保持默认", current_key);
            }
            return;
        }

        if (!current->IsArray() || current->Size() < num)
        {
            warn("JsonInput: 键 [{}] 的数组形状不符（需 {} 个路径）⇒ 保持默认", current_key, num);
            return;
        }
        for (size_t i = 0; i < num; ++i)
        {
            if (!read_one((*current)[i], value[i]))
            {
                warn("JsonInput: 键 [{}] 的第 {} 个元素类型不符 ⇒ 保持默认", current_key, i);
                return;
            }
        }
    }
};

JsonInput::JsonInput(std::string_view json_text,
                     ref_ptr<ObjectFactory> object_factory,
                     ref_ptr<const IoOptions> options) :
    Input(std::move(object_factory), std::move(options)),
    impl_(std::make_unique<Impl>())
{
    impl_->add_document(json_text);
}

JsonInput::JsonInput(std::vector<std::string> json_documents,
                     ref_ptr<ObjectFactory> object_factory,
                     ref_ptr<const IoOptions> options) :
    Input(std::move(object_factory), std::move(options)),
    impl_(std::make_unique<Impl>())
{
    for (const auto& text : json_documents)
    {
        impl_->add_document(text);
    }
}

JsonInput::~JsonInput() = default;

bool JsonInput::match_property_name(const char* property_name)
{
    impl_->current = nullptr;
    if (property_name == nullptr)
    {
        return false;
    }

    // 本层 → 根：第一个含该键的层胜出（逐键继承）。
    for (auto it = impl_->docs.rbegin(); it != impl_->docs.rend(); ++it)
    {
        if (!it->IsObject() || !it->HasMember(property_name))
        {
            continue;
        }

        const rapidjson::Value& value = (*it)[property_name];
        if (value.IsNull())
        {
            // 值约定 §4.2 第 3 条：显式 null ⇒ warn + 视为缺失（不算错）。
            // ⚠️ 但**键名确实被认领了** ⇒ 仍记入 `consumed`：否则它会被 `unconsumed_keys()` 报成
            //    "段内未识别的键"（判据 4 第三支的消费者据此 warn）⇒ 同一个键报两遍，且第二遍是
            //    **误报**："写了 null"与"拼错了键名"是两回事（后者才是需要人去看的错）。
            impl_->consumed.insert(property_name);
            warn("JsonInput: 键 [{}] 显式 null ⇒ 视为缺失（保持块内默认值）", property_name);
            return false;
        }

        impl_->current = &value;
        impl_->current_key = property_name;
        impl_->consumed.insert(impl_->current_key);
        ++impl_->matched_count;
        return true;
    }
    return false;
}

void JsonInput::read(size_t num, int8_t* value) { impl_->read_numbers(num, value); }
void JsonInput::read(size_t num, uint8_t* value) { impl_->read_numbers(num, value); }
void JsonInput::read(size_t num, int16_t* value) { impl_->read_numbers(num, value); }
void JsonInput::read(size_t num, uint16_t* value) { impl_->read_numbers(num, value); }
void JsonInput::read(size_t num, int32_t* value) { impl_->read_numbers(num, value); }
void JsonInput::read(size_t num, uint32_t* value) { impl_->read_numbers(num, value); }
void JsonInput::read(size_t num, int64_t* value) { impl_->read_numbers(num, value); }
void JsonInput::read(size_t num, uint64_t* value) { impl_->read_numbers(num, value); }
void JsonInput::read(size_t num, float* value) { impl_->read_numbers(num, value); }
void JsonInput::read(size_t num, double* value) { impl_->read_numbers(num, value); }
void JsonInput::read(size_t num, vec3* value) { impl_->read_vec3s(num, value); }
void JsonInput::read(size_t num, std::string* value) { impl_->read_strings(num, value); }
void JsonInput::read(size_t num, Path* value) { impl_->read_paths(num, value); }

ref_ptr<Object> JsonInput::read()
{
    // 已知裁剪：配置块没有对象图（设计页 §9.3-B3 的 warn 兜底）。
    warn("JsonInput::read() 不支持对象引用（配置块无对象图）");
    return {};
}

bool JsonInput::valid() const noexcept
{
    return impl_->parse_ok;
}

std::size_t JsonInput::matched_count() const noexcept
{
    return impl_->matched_count;
}

std::vector<std::string> JsonInput::unconsumed_keys() const
{
    std::vector<std::string> keys;
    std::set<std::string> seen;

    // 本层 → 根：同键只报一次（近层优先），最终按字典序返回（确定性）。
    for (auto it = impl_->docs.rbegin(); it != impl_->docs.rend(); ++it)
    {
        if (!it->IsObject())
        {
            continue;
        }
        for (auto member = it->MemberBegin(); member != it->MemberEnd(); ++member)
        {
            std::string key{member->name.GetString(), member->name.GetStringLength()};
            if (impl_->consumed.count(key) != 0)
            {
                continue;
            }
            if (!seen.insert(key).second)
            {
                continue;
            }
            keys.push_back(std::move(key));
        }
    }

    std::sort(keys.begin(), keys.end());
    return keys;
}

std::map<std::string, std::string, std::less<>> split_json_sections(std::string_view json_text)
{
    std::map<std::string, std::string, std::less<>> sections;

    rapidjson::Document doc;
    doc.Parse(json_text.data(), json_text.size());
    if (doc.HasParseError())
    {
        warn("split_json_sections: JSON 解析失败（offset {}）⇒ 视为空输入（fail-closed）", doc.GetErrorOffset());
        return sections;
    }
    if (!doc.IsObject())
    {
        warn("split_json_sections: 顶层不是对象 ⇒ 视为空输入（fail-closed）");
        return sections;
    }

    for (auto member = doc.MemberBegin(); member != doc.MemberEnd(); ++member)
    {
        const std::string name{member->name.GetString(), member->name.GetStringLength()};
        if (!member->value.IsObject())
        {
            warn("split_json_sections: 段 [{}] 的值不是对象 ⇒ 跳过该段（fail-closed）", name);
            continue;
        }

        // 段文本 = 该子对象的紧凑 JSON（键序沿用原文顺序 —— 段文本只是"待解析的输入"，
        // 真正产出确定性文本的是 `JsonOutput`；读取侧按**键查**、与顺序无关）。
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer{buffer};
        member->value.Accept(writer);
        sections[name] = std::string{buffer.GetString(), buffer.GetSize()};
    }
    return sections;
}

} // namespace asg
