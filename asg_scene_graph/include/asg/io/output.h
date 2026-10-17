#pragma once

// ---------------------------------------------------------------------------
// 序列化输出基类，参考 VulkanSceneGraph 的 vsg/io/Output.h 迁移（原版 MIT License）。
//
// Output 是序列化写方向的核心：纯虚函数族定义每种基础类型的写出通道，对象
// 写出经 write(const Object*) 分配对象 ID（同一对象只写一次内容，后续引用
// 只写 ID），具体格式（ascii/binary）在 io 阶段 8 派生类实现。对象内容经
// object->write(*this) 回调（与 Input::read 回调链对称）。
//
// 裁剪项与 Input 一致（long double/wstring/版本机制/vec-mat 显式重载/
// 容器模板），详见 08_io_mapping.md「Input/Output（阶段 6）」；vec3 便捷
// 重载随阶段 9 回补（与 Input 对称，见 input.h 类注释）。
// ---------------------------------------------------------------------------

#include <asg/core/object.h>
#include <asg/io/input.h> // HasReadWrite trait 与 Input 前向声明（input.h 唯一定义）
#include <asg/io/io_options.h>
#include <asg/io/path.h>
#include <asg/maths/vec3.h>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace asg
{

// 序列化输出基类。
class ASG_API Output
{
public:
    using ObjectID = uint32_t;
    using ObjectIDMap = std::unordered_map<const Object*, ObjectID>;

    Output();
    Output(ref_ptr<const IoOptions> in_options);
    Output(const Output&) = delete;
    Output& operator=(const Output&) = delete;

    // --- 纯虚通道：每种基础类型的批量写出（具体格式派生类实现） ------------
    virtual void write_property_name(const char* property_name) = 0;
    virtual void write_end_of_line() = 0;
    virtual void write(size_t num, const int8_t*) = 0;
    virtual void write(size_t num, const uint8_t*) = 0;
    virtual void write(size_t num, const int16_t*) = 0;
    virtual void write(size_t num, const uint16_t*) = 0;
    virtual void write(size_t num, const int32_t*) = 0;
    virtual void write(size_t num, const uint32_t*) = 0;
    virtual void write(size_t num, const int64_t*) = 0;
    virtual void write(size_t num, const uint64_t*) = 0;
    virtual void write(size_t num, const float*) = 0;
    virtual void write(size_t num, const double*) = 0;
    // vec3 便捷通道（阶段 9 回补，见 input.h 类注释）：逐分量走 float 通道。
    virtual void write(size_t num, const vec3*) = 0;
    virtual void write(size_t num, const std::string*) = 0;
    virtual void write(size_t num, const Path*) = 0;
    // 写对象引用：分配对象 ID 写盘（同一对象内容只写一次，后续只写 ID）。
    virtual void write(const Object* object) = 0;

    // --- 便捷重载（内联，转调纯虚通道） --------------------------------------
    void write(size_t num, const char* value) { write(num, reinterpret_cast<const int8_t*>(value)); }
    void write(size_t num, const bool* value) { write(num, reinterpret_cast<const int8_t*>(value)); }

    // 通用通道：T 提供 read/write 成员则逐元素调用，否则按原始字节写。
    template<typename T>
    void write(size_t num, const T* value)
    {
        if constexpr (HasReadWrite<T>::value)
        {
            for (size_t i = 0; i < num; ++i) value[i].write(*this);
        }
        else
        {
            write(num * sizeof(T), reinterpret_cast<const uint8_t*>(value));
        }
    }

    // --- 属性名 + 值 / 对象写出模板族 -----------------------------------------
    // 写单个值：W 为写盘类型，T 窄化/放宽到 W（枚举、数值互转）。
    template<typename W, typename T>
    void write_value(const char* property_name, T value)
    {
        W w{static_cast<W>(value)};
        write(property_name, w);
    }

    // 写对象：属性名 + 对象引用（ID 分配在 write(const Object*) 派生类）。
    template<typename T>
    void write_object(const char* property_name, const T* object)
    {
        write(property_name, object);
    }
    template<typename T>
    void write(const char* property_name, const T* object)
    {
        write_property_name(property_name);
        write(object);
        write_end_of_line();
    }

    // 多属性批量写（fold 展开，VSG 原版同款）。
    template<typename... Args>
    void write(const char* property_name, Args&... args)
    {
        write_property_name(property_name);
        (write(1, &(args)), ...);
        write_end_of_line();
    }

    // --- 公共数据成员（VSG 生态风格，直接读写） ------------------------------
    ObjectID object_id = 1;       // 自增对象 ID（0 号保留给 nullptr）
    ObjectIDMap object_id_map;    // 已写对象按指针映射 ID，去重写盘
    ref_ptr<const IoOptions> options;

protected:
    virtual ~Output();
};

} // namespace asg
