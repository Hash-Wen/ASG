#pragma once

// ---------------------------------------------------------------------------
// 序列化 binary 二进制格式写端，参考 VulkanSceneGraph 的 vsg/io/BinaryOutput.h/cpp
// 迁移（原版 MIT License）。
//
// 与 VSG 原版的差异（有意裁剪，详见 08_io_mapping.md「格式实现（阶段 8）」）：
//   - 裁剪 wstring/long double 通道（asg Output 无对应通道）。
//
// 二进制格式特性：属性名/换行为空操作（不写盘），数值按内存原样字节写出
// （原生字节序），字符串 uint32 长度前缀 + 原始字节。对象引用按 ID 去重
// （首次写 ID + 类名 + 内容，后续只写 ID）。
// ---------------------------------------------------------------------------

#include <asg/io/output.h>

#include <ostream>
#include <string>

namespace asg
{

// binary 二进制格式写端：向 std::ostream 写出原始字节。
class ASG_API BinaryOutput : public Output
{
public:
    explicit BinaryOutput(std::ostream& output, ref_ptr<const IoOptions> options = {});
    BinaryOutput(const BinaryOutput&) = delete;
    BinaryOutput& operator=(const BinaryOutput&) = delete;

    // --- 纯虚通道实现 -------------------------------------------------------
    // 二进制无属性名/换行：空操作（不写盘）。
    void write_property_name(const char*) override {}
    void write_end_of_line() override {}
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
    // 写对象引用：分配对象 ID 写盘，内容只写一次（引用去重）。
    void write(const Object* object) override;

    // 公共析构：格式类非 ref_ptr 侵入式管理对象（Input/Output 基类同），
    // 允许栈上/裸使用（测试与轻量场景）。
    ~BinaryOutput() override;

protected:

    // 数值批量写：原始字节直写（原生字节序）。
    template<typename T>
    void _write(size_t num, const T* value)
    {
        output_.write(reinterpret_cast<const char*>(value), static_cast<std::streamsize>(num * sizeof(T)));
    }

    // 单字符串写：uint32 长度前缀 + 原始字节。
    void _write_string(const std::string& str);

    std::ostream& output_;
};

} // namespace asg
