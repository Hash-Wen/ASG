#pragma once

// ---------------------------------------------------------------------------
// 序列化 binary 二进制格式读端，参考 VulkanSceneGraph 的 vsg/io/BinaryInput.h/cpp
// 迁移（原版 MIT License）。
//
// 与 VSG 原版的差异（有意裁剪，详见 08_io_mapping.md「格式实现（阶段 8）」）：
//   - 裁剪 wstring/long double 通道（asg Input 无对应通道）；
//   - objectID() 改私有辅助 _read_object_id()（同 AsciiInput 理由）。
//
// 二进制格式特性：无属性名（match_property_name 恒 true）、无换行/缩进，
// 数值按内存原样字节读写（原生字节序，同机 round-trip；跨端字节序问题与
// VSG 一致不做处理），字符串 uint32 长度前缀 + 原始字节。
// ---------------------------------------------------------------------------

#include <asg/io/input.h>

#include <istream>
#include <string>

namespace asg
{

// binary 二进制格式读端：从 std::istream 按原始字节读取。
class ASG_API BinaryInput : public Input
{
public:
    BinaryInput(std::istream& input, ref_ptr<ObjectFactory> object_factory, ref_ptr<const IoOptions> options = {});
    BinaryInput(const BinaryInput&) = delete;
    BinaryInput& operator=(const BinaryInput&) = delete;

    // --- 纯虚通道实现 -------------------------------------------------------
    // 二进制无属性名：恒 true。
    bool match_property_name(const char*) override { return true; }
    void read(size_t num, int8_t*) override;
    void read(size_t num, uint8_t*) override;
    void read(size_t num, int16_t*) override;
    void read(size_t num, uint16_t*) override;
    void read(size_t num, int32_t*) override;
    void read(size_t num, uint32_t*) override;
    void read(size_t num, int64_t*) override;
    void read(size_t num, uint64_t*) override;
    void read(size_t num, float*) override;
    void read(size_t num, double*) override;
    void read(size_t num, vec3*) override;
    void read(size_t num, std::string*) override;
    void read(size_t num, Path*) override;
    // 读对象：uint32 对象 ID + 类名字符串（ObjectFactory 创建/去重）。
    ref_ptr<Object> read() override;

    // 公共析构：格式类非 ref_ptr 侵入式管理对象（Input/Output 基类同），
    // 允许栈上/裸使用（测试与轻量场景）。
    ~BinaryInput() override;

protected:

    // 数值批量读：原始字节直读（原生字节序）。
    template<typename T>
    void _read(size_t num, T* value)
    {
        input_.read(reinterpret_cast<char*>(value), static_cast<std::streamsize>(num * sizeof(T)));
    }

    // 单字符串读：uint32 长度前缀 + 原始字节。
    void _read_string(std::string& value);
    // 读对象头 uint32 ID。流结束返回 false。
    bool _read_object_id(uint32_t& id);

    std::istream& input_;
};

} // namespace asg
