#include <pls/io/extras.h>

#include <pls/core/value.h>
#include <pls/io/logger.h>

#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <cstdint>
#include <cstring>
#include <type_traits>
#include <utility>
#include <vector>

namespace pls
{
namespace
{

// --- base64（`BLOB/64|128` 的 JSON 表示；口径见 value.h 的 BLOB 注释）------------
// 自实现而非引库：只有"标准字母表 + `=` 补齐"这一种形态、无 URL-safe/无 MIME 换行需求。
constexpr char kBase64Chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string base64_encode(const void* data, std::size_t size)
{
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    std::string out;
    out.reserve(((size + 2) / 3) * 4);
    for (std::size_t i = 0; i < size; i += 3)
    {
        const std::uint32_t b0 = bytes[i];
        const std::uint32_t b1 = (i + 1 < size) ? bytes[i + 1] : 0u;
        const std::uint32_t b2 = (i + 2 < size) ? bytes[i + 2] : 0u;
        const std::uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(kBase64Chars[(triple >> 18) & 0x3Fu]);
        out.push_back(kBase64Chars[(triple >> 12) & 0x3Fu]);
        out.push_back((i + 1 < size) ? kBase64Chars[(triple >> 6) & 0x3Fu] : '=');
        out.push_back((i + 2 < size) ? kBase64Chars[triple & 0x3Fu] : '=');
    }
    return out;
}

int base64_value(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

bool base64_decode(const char* text, std::size_t size, std::vector<std::uint8_t>& out)
{
    out.clear();
    if (size == 0 || size % 4 != 0) return false; // 只接受我们写出的"补齐到 4 的倍数"形态
    out.reserve((size / 4) * 3);
    for (std::size_t i = 0; i < size; i += 4)
    {
        int values[4] = {0, 0, 0, 0};
        int pad = 0;
        for (int j = 0; j < 4; ++j)
        {
            const char c = text[i + static_cast<std::size_t>(j)];
            if (c == '=')
            {
                ++pad;
            }
            else
            {
                values[j] = base64_value(c);
                if (values[j] < 0) return false;
            }
        }
        const std::uint32_t triple = (static_cast<std::uint32_t>(values[0]) << 18)
                                     | (static_cast<std::uint32_t>(values[1]) << 12)
                                     | (static_cast<std::uint32_t>(values[2]) << 6)
                                     | static_cast<std::uint32_t>(values[3]);
        out.push_back(static_cast<std::uint8_t>((triple >> 16) & 0xFFu));
        if (pad < 2) out.push_back(static_cast<std::uint8_t>((triple >> 8) & 0xFFu));
        if (pad < 1) out.push_back(static_cast<std::uint8_t>(triple & 0xFFu));
    }
    return true;
}

// --- 类型 ↔ JSON（表驱动；`kind` 已保证类型，故无运行期类型判断）----------------
template<typename T>
void to_json(rapidjson::Value& out, rapidjson::Document::AllocatorType& allocator, const T& value)
{
    if constexpr (std::is_same_v<T, bool>)
    {
        out.SetBool(value);
    }
    else if constexpr (std::is_same_v<T, std::string>)
    {
        // 长度感知：值里可能有 `\0`（JSON 会写成 `\u0000`，仍是合法 JSON）。
        out.SetString(value.data(), static_cast<rapidjson::SizeType>(value.size()), allocator);
    }
    else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>)
    {
        // 整型走**整型节点**（不转 double）：`int64`/`uint64` 超过 2^53 时 double 会丢位。
        out.SetInt64(static_cast<std::int64_t>(value));
    }
    else if constexpr (std::is_integral_v<T>)
    {
        out.SetUint64(static_cast<std::uint64_t>(value));
    }
    else if constexpr (std::is_floating_point_v<T>)
    {
        // rapidjson 的 dtoa = 最短且往返无损（`float` 经 double 中转仍逐位精确）。
        out.SetDouble(static_cast<double>(value));
    }
    else if constexpr (std::is_same_v<T, block64> || std::is_same_v<T, block128>)
    {
        const std::string text = base64_encode(&value, sizeof(T));
        out.SetString(text.data(), static_cast<rapidjson::SizeType>(text.size()), allocator);
    }
    else
    {
        // 向量 / 四元数 / 矩阵：**number 数组**。
        // `mat4` 按**列主序**落 16 个数（PLS 的 mat4 与 glm/VSG 同为列主序、内存连续 ⇒
        // 直接按 float 展开即 glTF 要求的列主序）。
        static_assert(std::is_same_v<T, vec2> || std::is_same_v<T, vec3> || std::is_same_v<T, vec4>
                          || std::is_same_v<T, quat> || std::is_same_v<T, mat4>,
                      "to_json 未覆盖该类型：新增值类型须同时补 ValueKindTraits 与本函数");
        static_assert(sizeof(T) % sizeof(float) == 0, "分量必须是连续 float");
        const auto* components = reinterpret_cast<const float*>(&value);
        constexpr std::size_t count = sizeof(T) / sizeof(float);
        out.SetArray();
        out.Reserve(static_cast<rapidjson::SizeType>(count), allocator);
        for (std::size_t i = 0; i < count; ++i)
        {
            rapidjson::Value component;
            component.SetDouble(static_cast<double>(components[i]));
            out.PushBack(component, allocator);
        }
    }
}

// 整型的范围校验赋值（rapidjson 按**字面量范围**选存储类型 ⇒ 四种都要能取）。
template<typename T, typename U>
bool assign_if_in_range(U raw, T& value)
{
    if (!std::in_range<T>(raw))
    {
        return false;
    }
    value = static_cast<T>(raw);
    return true;
}

template<typename T>
bool from_json(const rapidjson::Value& in, T& value)
{
    if constexpr (std::is_same_v<T, bool>)
    {
        if (!in.IsBool()) return false;
        value = in.GetBool();
        return true;
    }
    else if constexpr (std::is_same_v<T, std::string>)
    {
        if (!in.IsString()) return false;
        value.assign(in.GetString(), in.GetStringLength());
        return true;
    }
    else if constexpr (std::is_integral_v<T>)
    {
        // **只接受整型节点**（`1.0` 这类浮点写法不进整型：形状与 kind 不符 ⇒ 跳过 + warn）。
        if (in.IsInt()) return assign_if_in_range(in.GetInt(), value);
        if (in.IsUint()) return assign_if_in_range(in.GetUint(), value);
        if (in.IsInt64()) return assign_if_in_range(in.GetInt64(), value);
        if (in.IsUint64()) return assign_if_in_range(in.GetUint64(), value);
        return false;
    }
    else if constexpr (std::is_floating_point_v<T>)
    {
        if (!in.IsNumber()) return false; // 接受整数写法（`1` → 1.0，无损）
        value = static_cast<T>(in.GetDouble());
        return true;
    }
    else if constexpr (std::is_same_v<T, block64> || std::is_same_v<T, block128>)
    {
        if (!in.IsString()) return false;
        std::vector<std::uint8_t> bytes;
        if (!base64_decode(in.GetString(), in.GetStringLength(), bytes)) return false;
        if (bytes.size() != sizeof(T)) return false;
        std::memcpy(&value, bytes.data(), sizeof(T));
        return true;
    }
    else
    {
        static_assert(std::is_same_v<T, vec2> || std::is_same_v<T, vec3> || std::is_same_v<T, vec4>
                          || std::is_same_v<T, quat> || std::is_same_v<T, mat4>,
                      "from_json 未覆盖该类型：新增值类型须同时补 ValueKindTraits 与本函数");
        constexpr std::size_t count = sizeof(T) / sizeof(float);
        if (!in.IsArray() || in.Size() != count) return false;
        auto* components = reinterpret_cast<float*>(&value);
        for (std::size_t i = 0; i < count; ++i)
        {
            const rapidjson::Value& component = in[static_cast<rapidjson::SizeType>(i)];
            if (!component.IsNumber()) return false;
            components[i] = static_cast<float>(component.GetDouble());
        }
        return true;
    }
}

template<typename T>
void write_typed(rapidjson::Value& out, rapidjson::Document::AllocatorType& allocator, const Data& data)
{
    // `kind` 由同一个 `T` 推出（`ValueKindTraits<T>`）⇒ 此处向下转型安全。
    to_json(out, allocator, static_cast<const Value<T>*>(&data)->value());
}

template<typename T>
bool read_typed(const rapidjson::Value& in, ref_ptr<Data>& result)
{
    T value{};
    if (!from_json(in, value))
    {
        return false;
    }
    result = Value<T>::create(value);
    return true;
}

struct KindOps
{
    const char* kind;
    void (*write)(rapidjson::Value&, rapidjson::Document::AllocatorType&, const Data&);
    bool (*read)(const rapidjson::Value&, ref_ptr<Data>&);
};

// 值域全集（**与 `value.h` 的 `ValueKindTraits` 一一对应**，19 条）：
// 加新值类型时**两处都要动**（`ValueKindTraits` 给标签、此处给 JSON 映射）。
// `"JSON"`（自定义 T 扩展槽）**不在表内** ⇒ 两个方向都跳过 + warn（见 extras.h「未做」）。
constexpr KindOps kKindOps[] = {
    {"BOOLEAN", &write_typed<bool>, &read_typed<bool>},
    {"STRING", &write_typed<std::string>, &read_typed<std::string>},
    {"SCALAR/INT8", &write_typed<std::int8_t>, &read_typed<std::int8_t>},
    {"SCALAR/UINT8", &write_typed<std::uint8_t>, &read_typed<std::uint8_t>},
    {"SCALAR/INT16", &write_typed<std::int16_t>, &read_typed<std::int16_t>},
    {"SCALAR/UINT16", &write_typed<std::uint16_t>, &read_typed<std::uint16_t>},
    {"SCALAR/INT32", &write_typed<std::int32_t>, &read_typed<std::int32_t>},
    {"SCALAR/UINT32", &write_typed<std::uint32_t>, &read_typed<std::uint32_t>},
    {"SCALAR/INT64", &write_typed<std::int64_t>, &read_typed<std::int64_t>},
    {"SCALAR/UINT64", &write_typed<std::uint64_t>, &read_typed<std::uint64_t>},
    {"SCALAR/FLOAT32", &write_typed<float>, &read_typed<float>},
    {"SCALAR/FLOAT64", &write_typed<double>, &read_typed<double>},
    {"VEC2/FLOAT32", &write_typed<vec2>, &read_typed<vec2>},
    {"VEC3/FLOAT32", &write_typed<vec3>, &read_typed<vec3>},
    {"VEC4/FLOAT32", &write_typed<vec4>, &read_typed<vec4>},
    {"QUAT/FLOAT32", &write_typed<quat>, &read_typed<quat>},
    {"MAT4/FLOAT32", &write_typed<mat4>, &read_typed<mat4>},
    {"BLOB/64", &write_typed<block64>, &read_typed<block64>},
    {"BLOB/128", &write_typed<block128>, &read_typed<block128>},
};

const KindOps* find_kind_ops(const char* kind)
{
    if (kind == nullptr)
    {
        return nullptr;
    }
    for (const auto& ops : kKindOps)
    {
        if (std::strcmp(ops.kind, kind) == 0)
        {
            return &ops;
        }
    }
    return nullptr;
}

// **回退 (b)**：无 kind 表时按**形状**推断 canonical kind（**非保真**，见 extras.h 文件头）。
// 无法唯一确定的形状（如 5 元素数组）返回 nullptr ⇒ 调用方跳过 + warn。
const char* infer_kind(const rapidjson::Value& in)
{
    if (in.IsBool()) return "BOOLEAN";
    if (in.IsString()) return "STRING"; // `BLOB` 与 `STRING` 形状相同 ⇒ canonical 取 STRING
    if (in.IsInt()) return "SCALAR/INT32";
    if (in.IsUint()) return "SCALAR/UINT32";
    if (in.IsInt64()) return "SCALAR/INT64";
    if (in.IsUint64()) return "SCALAR/UINT64";
    if (in.IsNumber()) return "SCALAR/FLOAT64"; // 其余数值（含 double）
    if (in.IsArray())
    {
        switch (in.Size())
        {
        case 2: return "VEC2/FLOAT32";
        case 3: return "VEC3/FLOAT32";
        case 4: return "VEC4/FLOAT32"; // `QUAT` 与 `VEC4` 形状相同 ⇒ canonical 取 VEC4
        case 16: return "MAT4/FLOAT32";
        default: return nullptr;
        }
    }
    return nullptr;
}

} // namespace

void write_extras(const Metadata& metadata, rapidjson::Value& out, rapidjson::Document::AllocatorType& allocator)
{
    out.SetObject();
    // 取**整表快照**（持锁一次）⇒ ① 发射期间不受并发增删影响；② 键序 = 字典序（确定性）。
    //（不用逐键 `entry()`：那是"出锁即失效"的裸指针，见 metadata.h 锁纪律①。）
    const auto entries = metadata.snapshot();

    std::vector<std::pair<std::string, const char*>> emitted_kinds;
    emitted_kinds.reserve(entries.size());
    for (const auto& entry : entries)
    {
        if (entry.first == kExtrasKindsKey)
        {
            // 保留键名被用户占用 ⇒ 跳过该条（否则读侧分不清"值"与"kind 表"）。
            warn("write_extras: 元数据键 '{}' 与保留键同名，已跳过（该键名保留给本桥）", kExtrasKindsKey);
            continue;
        }
        const Data* data = entry.second.get();
        const char* kind = data != nullptr ? data->value_kind() : nullptr;
        const KindOps* ops = find_kind_ops(kind);
        if (ops == nullptr)
        {
            // fail-closed：宁可在写端少一个键（+ 显式告警），也不产出无法读回的东西。
            warn("write_extras: 条目 '{}' 的 kind 无 JSON 映射（非值域成员或未实现的扩展槽），已跳过", entry.first);
            continue;
        }
        rapidjson::Value value;
        ops->write(value, allocator, *data);
        rapidjson::Value key(entry.first.data(), static_cast<rapidjson::SizeType>(entry.first.size()), allocator);
        out.AddMember(key, value, allocator);
        emitted_kinds.emplace_back(entry.first, kind);
    }

    // 保留键（**固定追加在最后**，不算入"元数据键字典序"）：`<键 → kind>` ⇒ 读侧保真还原。
    // 无任何值发射时不写它（保持 `{}` 干净）。
    if (!emitted_kinds.empty())
    {
        rapidjson::Value kind_table(rapidjson::kObjectType);
        for (const auto& emitted : emitted_kinds)
        {
            rapidjson::Value key(emitted.first.data(), static_cast<rapidjson::SizeType>(emitted.first.size()), allocator);
            rapidjson::Value kind(emitted.second, allocator);
            kind_table.AddMember(key, kind, allocator);
        }
        rapidjson::Value kinds_key(kExtrasKindsKey, allocator);
        out.AddMember(kinds_key, kind_table, allocator);
    }
}

void read_extras(Metadata& metadata, const rapidjson::Value& in)
{
    if (!in.IsObject())
    {
        warn("read_extras: 入参不是 JSON 对象，元数据表未改动");
        return;
    }

    // 保留键里的 kind 表（(a)）：缺失/非对象 ⇒ 全走形状推断 (b)。
    const rapidjson::Value* kinds = nullptr;
    if (auto itr = in.FindMember(kExtrasKindsKey); itr != in.MemberEnd())
    {
        if (itr->value.IsObject())
        {
            kinds = &itr->value;
        }
        else
        {
            warn("read_extras: 保留键 '{}' 不是对象，已忽略（该表将走形状推断）", kExtrasKindsKey);
        }
    }

    std::map<std::string, ref_ptr<Data>> entries;
    for (auto member = in.MemberBegin(); member != in.MemberEnd(); ++member)
    {
        const std::string key(member->name.GetString(), member->name.GetStringLength());
        if (key == kExtrasKindsKey)
        {
            continue; // 保留键不是元数据条目
        }

        // (a) 优先查 kind 表；(b) 查不到 ⇒ 形状推断。
        const char* kind = nullptr;
        if (kinds != nullptr)
        {
            if (auto itr = kinds->FindMember(key.c_str()); itr != kinds->MemberEnd() && itr->value.IsString())
            {
                kind = itr->value.GetString();
            }
        }
        if (kind == nullptr)
        {
            kind = infer_kind(member->value);
            if (kind == nullptr)
            {
                warn("read_extras: 条目 '{}' 的形状无法唯一确定 kind，已跳过", key);
                continue;
            }
        }

        const KindOps* ops = find_kind_ops(kind);
        if (ops == nullptr)
        {
            warn("read_extras: 条目 '{}' 的 kind '{}' 无 JSON 映射（未知或未实现的扩展槽），已跳过", key, kind);
            continue;
        }
        ref_ptr<Data> value;
        if (!ops->read(member->value, value))
        {
            warn("read_extras: 条目 '{}' 的值形状与 kind '{}' 不符，已跳过", key, kind);
            continue;
        }
        entries.emplace(key, std::move(value));
    }

    // **整表替换**：extras 即该对象的元数据全集（不保留目标侧原有键）。
    metadata.assign(std::move(entries));
}

std::string extras_to_string(const Metadata& metadata)
{
    rapidjson::Document document;
    write_extras(metadata, document, document.GetAllocator());

    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
    document.Accept(writer);
    return std::string(buffer.GetString(), buffer.GetSize());
}

bool extras_from_string(Metadata& metadata, const std::string& json)
{
    rapidjson::Document document;
    document.Parse(json.c_str(), json.size());
    if (document.HasParseError())
    {
        warn("extras_from_string: JSON 解析失败（offset {}），元数据表未改动", document.GetErrorOffset());
        return false;
    }
    read_extras(metadata, document);
    return true;
}

} // namespace pls
