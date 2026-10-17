#include <asg/io/ascii_output.h>

#include <cmath>
#include <cstring>

namespace asg
{

AsciiOutput::AsciiOutput(std::ostream& output, ref_ptr<const IoOptions> options) :
    Output(options),
    output_(output)
{
}

AsciiOutput::~AsciiOutput() = default;

std::ostream& AsciiOutput::_indent()
{
    output_.write(indentation_string_, std::min(indentation_, std::strlen(indentation_string_)));
    return output_;
}

void AsciiOutput::write_property_name(const char* property_name)
{
    _indent() << property_name;
}

void AsciiOutput::write_end_of_line()
{
    output_ << '\n';
}

// 数值通道：int8/uint8 提升后写出（写 "0"/"1" 而非字符），其余直接流输出。
void AsciiOutput::write(size_t num, const int8_t* value) { _write_with_cast<int16_t>(num, value); }
void AsciiOutput::write(size_t num, const uint8_t* value) { _write_with_cast<uint16_t>(num, value); }
void AsciiOutput::write(size_t num, const int16_t* value) { _write(num, value); }
void AsciiOutput::write(size_t num, const uint16_t* value) { _write(num, value); }
void AsciiOutput::write(size_t num, const int32_t* value) { _write(num, value); }
void AsciiOutput::write(size_t num, const uint32_t* value) { _write(num, value); }
void AsciiOutput::write(size_t num, const int64_t* value) { _write(num, value); }
void AsciiOutput::write(size_t num, const uint64_t* value) { _write(num, value); }

// 实数：设精度后走 NaN/Inf 兜底路径（float 6 位、double 12 位，对齐 VSG）。
void AsciiOutput::write(size_t num, const float* value)
{
    output_.precision(6);
    _write_real(num, value);
}

void AsciiOutput::write(size_t num, const double* value)
{
    output_.precision(12);
    _write_real(num, value);
}

void AsciiOutput::write(size_t num, const vec3* value)
{
    // 逐分量走 float 通道：precision 6 + NaN/Inf 兜底 + 每行 12 值换行计数，
    // 与读端 AsciiInput::read(size_t, vec3*) 逐分量对称。
    for (; num > 0; --num, ++value)
    {
        write(1, &(value->x));
        write(1, &(value->y));
        write(1, &(value->z));
    }
}

void AsciiOutput::_write_string(const std::string& str)
{
    output_ << '"';
    for (char c : str)
    {
        if (c == '"')
        {
            output_ << "\\\"";
        }
        else
        {
            output_ << c; // 换行/反斜杠等原样写出，读端逐字符还原，round-trip 自洽
        }
    }
    output_ << '"';
}

void AsciiOutput::write(size_t num, const std::string* value)
{
    if (num == 1)
    {
        output_ << ' ';
        _write_string(*value);
    }
    else
    {
        for (; num > 0; --num, ++value)
        {
            output_ << ' ';
            _write_string(*value);
        }
    }
}

void AsciiOutput::write(size_t num, const Path* value)
{
    if (num == 1)
    {
        output_ << ' ';
        _write_string(value->string());
    }
    else
    {
        for (; num > 0; --num, ++value)
        {
            output_ << ' ';
            _write_string(value->string());
        }
    }
}

void AsciiOutput::write(const Object* object)
{
    // 已写对象（含 nullptr 预置 id=0）：只写引用。
    if (auto it = object_id_map.find(object); it != object_id_map.end())
    {
        output_ << " id=" << it->second << "\n";
        return;
    }

    const uint32_t id = object_id++;
    object_id_map[object] = id;

    if (object)
    {
        output_ << " id=" << id << " " << object->class_name() << "\n";
        _indent() << "{\n";
        indentation_ += indentation_step_;
        object->write(*this);
        indentation_ -= indentation_step_;
        _indent() << "}\n";
    }
    else
    {
        // 防御分支：Output 构造已把 nullptr 预置为 id=0，正常不会到达。
        output_ << " id=" << id << " nullptr\n";
    }
}

} // namespace asg
