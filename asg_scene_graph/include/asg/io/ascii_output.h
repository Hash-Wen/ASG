#pragma once

// ---------------------------------------------------------------------------
// 序列化 ascii 文本格式写端，参考 VulkanSceneGraph 的 vsg/io/AsciiOutput.h/cpp
// 迁移（原版 MIT License）。
//
// 与 VSG 原版的差异（有意裁剪，详见 08_io_mapping.md「格式实现（阶段 8）」）：
//   - 裁剪 wstring 通道（asg Output 无 wstring 通道）；
//   - 数值换行计数不设成员（VSG 原版在 _write 模板内用局部变量，行为等价）；
//   - float/double 精度常量 6/12 硬编码（VSG 是可调成员，无外部消费者）。
// ---------------------------------------------------------------------------

#include <asg/io/output.h>

#include <algorithm>
#include <cstddef>
#include <ostream>
#include <string>

namespace asg
{

// ascii 文本格式写端：2 空格缩进、属性名与值同行、数值每行最多 12 个、
// 字符串引号包裹（仅转义 "）、对象以 { } 嵌套。
class ASG_API AsciiOutput : public Output
{
public:
    explicit AsciiOutput(std::ostream& output, ref_ptr<const IoOptions> options = {});
    AsciiOutput(const AsciiOutput&) = delete;
    AsciiOutput& operator=(const AsciiOutput&) = delete;

    // --- 纯虚通道实现 -------------------------------------------------------
    // 行首缩进 + 属性名（不换行，值紧随其后）。
    void write_property_name(const char* property_name) override;
    void write_end_of_line() override;
    void write(size_t num, const int8_t*) override;
    void write(size_t num, const uint8_t*) override;
    void write(size_t num, const int16_t*) override;
    void write(size_t num, const uint16_t*) override;
    void write(size_t num, const int32_t*) override;
    void write(size_t num, const uint32_t*) override;
    void write(size_t num, const int64_t*) override;
    void write(size_t num, const uint64_t*) override;
    void write(size_t num, const float*) override;
    void write(size_t num, const double*) override;
    void write(size_t num, const vec3*) override;
    void write(size_t num, const std::string*) override;
    void write(size_t num, const Path*) override;
    // 写对象引用：首次分配对象 ID 并写 "id=N 类名 { ... }"，已见对象只写
    // "id=N"（引用去重，与读端 object_id_map 对称）。
    void write(const Object* object) override;

    // 公共析构：格式类非 ref_ptr 侵入式管理对象（Input/Output 基类同），
    // 允许栈上/裸使用（测试与轻量场景）。
    ~AsciiOutput() override;

protected:

    // 数值批量写：每值前导空格；多值场景每行最多 12 个后换行 + 缩进。
    template<typename T>
    void _write(size_t num, const T* value)
    {
        if (num == 1)
        {
            output_ << ' ' << *value;
        }
        else
        {
            for (size_t num_in_row = 1; num > 0; --num, ++value, ++num_in_row)
            {
                output_ << ' ' << *value;

                if (num_in_row == maximum_numbers_per_line_ && num > 1)
                {
                    num_in_row = 0;
                    write_end_of_line();
                    _indent();
                }
            }
        }
    }

    // 实数批量写：NaN/Inf 兜底写 0.0（防读端 istream>> 解析失败）。
    template<typename T>
    void _write_real(size_t num, const T* value)
    {
        if (num == 1)
        {
            if (std::isfinite(*value)) output_ << ' ' << *value;
            else output_ << " 0.0";
        }
        else
        {
            for (size_t num_in_row = 1; num > 0; --num, ++value, ++num_in_row)
            {
                if (std::isfinite(*value)) output_ << ' ' << *value;
                else output_ << " 0.0";

                if (num_in_row == maximum_numbers_per_line_ && num > 1)
                {
                    num_in_row = 0;
                    write_end_of_line();
                    _indent();
                }
            }
        }
    }

    // 小整数经 int16/uint16 提升写（防 istream 读端按字符处理）。
    template<typename R, typename T>
    void _write_with_cast(size_t num, const T* value)
    {
        if (num == 1)
        {
            output_ << ' ' << static_cast<R>(*value);
        }
        else
        {
            for (size_t num_in_row = 1; num > 0; --num, ++value, ++num_in_row)
            {
                output_ << ' ' << static_cast<R>(*value);

                if (num_in_row == maximum_numbers_per_line_ && num > 1)
                {
                    num_in_row = 0;
                    write_end_of_line();
                    _indent();
                }
            }
        }
    }

    // 单字符串写出：引号包裹，仅转义 "（与读端 _read_string 对称）。
    void _write_string(const std::string& str);
    // 行首缩进（当前缩进深度写空格），返回流供链式输出。
    std::ostream& _indent();

    std::ostream& output_;
    size_t indentation_ = 0; // 当前嵌套层级对应的缩进深度（每层 2 空格）

    static constexpr size_t indentation_step_ = 2;           // 每层嵌套缩进字符数（对齐 VSG）
    static constexpr size_t maximum_numbers_per_line_ = 12;  // 每行数值上限（对齐 VSG）
    // 24 空格足够 12 层嵌套（对齐 VSG 封顶，防恶意深嵌套撑爆行）。
    static inline constexpr const char* indentation_string_ = "                        ";
};

} // namespace asg
