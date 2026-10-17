#include <asg/io/ascii_input.h>

#include <asg/io/logger.h>

#include <charconv>
#include <system_error>

namespace asg
{

AsciiInput::AsciiInput(std::istream& input, ref_ptr<ObjectFactory> object_factory, ref_ptr<const IoOptions> options) :
    Input(object_factory, options),
    input_(input)
{
}

AsciiInput::~AsciiInput() = default;

bool AsciiInput::match_property_name(const char* property_name)
{
    input_ >> read_property_name_;
    if (read_property_name_ != property_name)
    {
        error("AsciiInput::match_property_name(..) 无法匹配属性名 [{}] 与读取到的 [{}]", property_name, read_property_name_);
        return false;
    }
    return true;
}

// 数值通道：int8/uint8 提升后读取，其余直接 istream>>。
void AsciiInput::read(size_t num, int8_t* value) { _read_with_cast<int16_t>(num, value); }
void AsciiInput::read(size_t num, uint8_t* value) { _read_with_cast<uint16_t>(num, value); }
void AsciiInput::read(size_t num, int16_t* value) { _read(num, value); }
void AsciiInput::read(size_t num, uint16_t* value) { _read(num, value); }
void AsciiInput::read(size_t num, int32_t* value) { _read(num, value); }
void AsciiInput::read(size_t num, uint32_t* value) { _read(num, value); }
void AsciiInput::read(size_t num, int64_t* value) { _read(num, value); }
void AsciiInput::read(size_t num, uint64_t* value) { _read(num, value); }
void AsciiInput::read(size_t num, float* value) { _read(num, value); }
void AsciiInput::read(size_t num, double* value) { _read(num, value); }

void AsciiInput::read(size_t num, vec3* value)
{
    // 逐分量走 float 通道：ascii 下每分量一个数值 token（可读、与写端对称）。
    for (; num > 0; --num, ++value)
    {
        read(1, &(value->x));
        read(1, &(value->y));
        read(1, &(value->z));
    }
}

void AsciiInput::_read_string(std::string& value)
{
    value.clear();

    // 首字符决定分支：引号包裹的字符串逐字符解析，否则按普通 token 收。
    char c = 0;
    input_ >> c;
    if (!input_.good()) return;

    if (c == '"')
    {
        input_.get(c);
        while (input_.good())
        {
            if (c == '\\')
            {
                // 仅还原 \"（与写端对称）；其余反斜杠序列原样保留，round-trip 自洽。
                input_.get(c);
                if (c == '"') value.push_back(c);
                else
                {
                    value.push_back('\\');
                    value.push_back(c);
                }
            }
            else if (c != '"')
            {
                value.push_back(c);
            }
            else
            {
                break; // 闭合引号
            }
            input_.get(c);
        }
    }
    else
    {
        // 无引号：回退首字符后按 token 读（对齐 VSG 语义，修正其丢失首字符问题）。
        input_.putback(c);
        input_ >> value;
    }
}

void AsciiInput::read(size_t num, std::string* value)
{
    if (num == 1)
    {
        _read_string(*value);
    }
    else
    {
        for (; num > 0; --num, ++value)
        {
            _read_string(*value);
        }
    }
}

void AsciiInput::read(size_t num, Path* value)
{
    if (num == 1)
    {
        std::string str;
        _read_string(str);
        *value = str;
    }
    else
    {
        for (; num > 0; --num, ++value)
        {
            std::string str;
            _read_string(str);
            *value = str;
        }
    }
}

bool AsciiInput::_read_object_id(uint32_t& id)
{
    std::string token;
    input_ >> token;
    if (token.compare(0, 3, "id=") != 0)
    {
        return false;
    }

    // std::from_chars：不抛异常（VSG 用 stringstream>>，语义等价）。
    const char* begin = token.data() + 3;
    const char* end = token.data() + token.size();
    auto [ptr, ec] = std::from_chars(begin, end, id);
    if (ec != std::errc() || ptr != end)
    {
        return false;
    }
    return true;
}

ref_ptr<Object> AsciiInput::read()
{
    uint32_t id = 0;
    if (!_read_object_id(id))
    {
        return {};
    }

    // 对象 ID 命中：引用去重，返回已建实例（0 号即 nullptr）。
    if (auto it = object_id_map.find(id); it != object_id_map.end())
    {
        return it->second;
    }

    std::string class_name;
    input_ >> class_name;

    if (class_name == "nullptr")
    {
        object_id_map[id] = {};
        return {};
    }

    auto object = object_factory->create(class_name);
    // 先入 map 再填充：对象自引用（循环引用）时内层 read 能取回外层对象。
    object_id_map[id] = object;

    if (object)
    {
        match_property_name("{");
        object->read(*this);
        match_property_name("}");
    }
    else
    {
        warn("AsciiInput::read(..) 无法创建类实例：{}", class_name);
    }
    return object;
}

} // namespace asg
