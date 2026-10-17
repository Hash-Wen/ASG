#include <asg/io/binary_output.h>

namespace asg
{

BinaryOutput::BinaryOutput(std::ostream& output, ref_ptr<const IoOptions> options) :
    Output(options),
    output_(output)
{
}

BinaryOutput::~BinaryOutput() = default;

// 数值通道：原始字节直写（原生字节序）。
void BinaryOutput::write(size_t num, const int8_t* value) { _write(num, value); }
void BinaryOutput::write(size_t num, const uint8_t* value) { _write(num, value); }
void BinaryOutput::write(size_t num, const int16_t* value) { _write(num, value); }
void BinaryOutput::write(size_t num, const uint16_t* value) { _write(num, value); }
void BinaryOutput::write(size_t num, const int32_t* value) { _write(num, value); }
void BinaryOutput::write(size_t num, const uint32_t* value) { _write(num, value); }
void BinaryOutput::write(size_t num, const int64_t* value) { _write(num, value); }
void BinaryOutput::write(size_t num, const uint64_t* value) { _write(num, value); }
void BinaryOutput::write(size_t num, const float* value) { _write(num, value); }
void BinaryOutput::write(size_t num, const double* value) { _write(num, value); }
// vec3：3×float 连续无 padding，_write 按原始字节写（与 float 连续布局等价）。
void BinaryOutput::write(size_t num, const vec3* value) { _write(num, value); }

void BinaryOutput::_write_string(const std::string& str)
{
    const uint32_t size = static_cast<uint32_t>(str.size());
    output_.write(reinterpret_cast<const char*>(&size), sizeof(size));
    if (size > 0)
    {
        output_.write(str.data(), static_cast<std::streamsize>(size));
    }
}

void BinaryOutput::write(size_t num, const std::string* value)
{
    for (; num > 0; --num, ++value)
    {
        _write_string(*value);
    }
}

void BinaryOutput::write(size_t num, const Path* value)
{
    for (; num > 0; --num, ++value)
    {
        _write_string(value->string());
    }
}

void BinaryOutput::write(const Object* object)
{
    // 已写对象（含 nullptr 预置 id=0）：只写引用 ID。
    if (auto it = object_id_map.find(object); it != object_id_map.end())
    {
        const uint32_t id = it->second;
        write(1, &id);
        return;
    }

    const uint32_t id = object_id++;
    object_id_map[object] = id;

    if (object)
    {
        write(1, &id);
        _write_string(object->class_name());
        object->write(*this);
    }
    else
    {
        // 防御分支：Output 构造已把 nullptr 预置为 id=0，正常不会到达。
        write(1, &id);
        _write_string("nullptr");
    }
}

} // namespace asg
