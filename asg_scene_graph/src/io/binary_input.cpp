#include <asg/io/binary_input.h>

#include <asg/io/logger.h>

namespace asg
{

BinaryInput::BinaryInput(std::istream& input, ref_ptr<ObjectFactory> object_factory, ref_ptr<const IoOptions> options) :
    Input(object_factory, options),
    input_(input)
{
}

BinaryInput::~BinaryInput() = default;

// 数值通道：原始字节直读（原生字节序，同机 round-trip 自洽）。
void BinaryInput::read(size_t num, int8_t* value) { _read(num, value); }
void BinaryInput::read(size_t num, uint8_t* value) { _read(num, value); }
void BinaryInput::read(size_t num, int16_t* value) { _read(num, value); }
void BinaryInput::read(size_t num, uint16_t* value) { _read(num, value); }
void BinaryInput::read(size_t num, int32_t* value) { _read(num, value); }
void BinaryInput::read(size_t num, uint32_t* value) { _read(num, value); }
void BinaryInput::read(size_t num, int64_t* value) { _read(num, value); }
void BinaryInput::read(size_t num, uint64_t* value) { _read(num, value); }
void BinaryInput::read(size_t num, float* value) { _read(num, value); }
void BinaryInput::read(size_t num, double* value) { _read(num, value); }
// vec3：3×float 连续无 padding，_read 按原始字节读（与 float 连续布局等价）。
void BinaryInput::read(size_t num, vec3* value) { _read(num, value); }

void BinaryInput::_read_string(std::string& value)
{
    uint32_t size = 0;
    input_.read(reinterpret_cast<char*>(&size), sizeof(size));
    value.resize(size);
    if (size > 0)
    {
        input_.read(value.data(), static_cast<std::streamsize>(size));
    }
}

void BinaryInput::read(size_t num, std::string* value)
{
    for (; num > 0; --num, ++value)
    {
        _read_string(*value);
    }
}

void BinaryInput::read(size_t num, Path* value)
{
    for (; num > 0; --num, ++value)
    {
        std::string str;
        _read_string(str);
        *value = str;
    }
}

bool BinaryInput::_read_object_id(uint32_t& id)
{
    input_.read(reinterpret_cast<char*>(&id), sizeof(id));
    return static_cast<bool>(input_.good());
}

ref_ptr<Object> BinaryInput::read()
{
    uint32_t id = 0;
    if (!_read_object_id(id))
    {
        return {};
    }

    // 对象 ID 命中：引用去重（0 号即 nullptr）。
    if (auto it = object_id_map.find(id); it != object_id_map.end())
    {
        return it->second;
    }

    std::string class_name;
    _read_string(class_name);

    if (class_name == "nullptr")
    {
        object_id_map[id] = {};
        return {};
    }

    auto object = object_factory->create(class_name);
    // 先入 map 再填充：对象自引用时内层 read 能取回外层对象。
    object_id_map[id] = object;

    if (object)
    {
        object->read(*this);
    }
    else
    {
        warn("BinaryInput::read(..) 无法创建类实例：{}", class_name);
    }
    return object;
}

} // namespace asg
