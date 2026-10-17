#pragma once

// ---------------------------------------------------------------------------
// 序列化 ascii 文本格式读端，参考 VulkanSceneGraph 的 vsg/io/AsciiInput.h/cpp
// 迁移（原版 MIT License）。
//
// 与 VSG 原版的差异（有意裁剪，详见 08_io_mapping.md「格式实现（阶段 8）」）：
//   - 裁剪 wstring 通道（asg Input 无 wstring 通道）；
//   - objectID() 改私有辅助 _read_object_id()：asg Input 基类无 objectID
//     虚函数（无 VsgVersion 版本协商需求，无跨 DSO 查询消费者）；
//   - 数值解析用 std::from_chars（不抛异常，asg 禁用异常策略；VSG 的
//     istream>> 在坏输入时置 failbit 不抛，语义等价）。
// ---------------------------------------------------------------------------

#include <asg/io/input.h>

#include <istream>
#include <string>

namespace asg
{

// ascii 文本格式读端：从 std::istream 逐 token 解析（缩进友好、可读）。
class ASG_API AsciiInput : public Input
{
public:
    AsciiInput(std::istream& input, ref_ptr<ObjectFactory> object_factory, ref_ptr<const IoOptions> options = {});
    AsciiInput(const AsciiInput&) = delete;
    AsciiInput& operator=(const AsciiInput&) = delete;

    // --- 纯虚通道实现 -------------------------------------------------------
    // 读取下一个 token 并与期望属性名比较（不匹配输出 error 并返回 false）。
    bool match_property_name(const char* property_name) override;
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
    // 读对象：解析 "id=N 类名 { ... }"（类名经 ObjectFactory 创建，
    // 对象 ID 命中 object_id_map 时直接返回已建实例，支持引用去重）。
    ref_ptr<Object> read() override;

    // 公共析构：格式类非 ref_ptr 侵入式管理对象（Input/Output 基类同），
    // 允许栈上/裸使用（测试与轻量场景）。
    ~AsciiInput() override;

protected:

    // 数值批量读：istream>> 直接提取（num==1 走单值路径）。
    template<typename T>
    void _read(size_t num, T* value)
    {
        if (num == 1)
        {
            input_ >> *value;
        }
        else
        {
            for (; num > 0; --num, ++value)
            {
                input_ >> *value;
            }
        }
    }

    // 小整数（int8/uint8）经 int16/uint16 中转：istream>> 对 1 字节整数
    // 按字符处理，必须提升后读取再窄化。
    template<typename R, typename T>
    void _read_with_cast(size_t num, T* value)
    {
        if (num == 1)
        {
            R v{};
            input_ >> v;
            *value = static_cast<T>(v);
        }
        else
        {
            for (R v{}; num > 0; --num, ++value)
            {
                input_ >> v;
                *value = static_cast<T>(v);
            }
        }
    }

    // 读单个字符串：引号包裹时逐字符解析（仅还原 \" 转义，与写端对称）；
    // 无引号时按普通 token 读取。
    void _read_string(std::string& value);
    // 读对象头部 "id=N"（N 为十进制无符号数）。格式不匹配返回 false（静默，
    // 对齐 VSG：objectID() 失败不输出错误，由调用方直接放弃读取）。
    bool _read_object_id(uint32_t& id);

    std::istream& input_;
    // match_property_name 暂存的已读 token（错误信息用）。
    std::string read_property_name_;
};

} // namespace asg
