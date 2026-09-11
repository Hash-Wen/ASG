#pragma once

// ---------------------------------------------------------------------------
// Value<T>：单值数据封装（Data 的子类，标量/字符串/vec 等单个值的容器）。
//
// 对齐 VSG vsg/core/Value.h。与 VSG 原版的差异（记录于 docs/reference/vsg_migration/
// 08_io_mapping.md「Data 体系（core 域）」）：
//   - accept() 定义在类内，派发到 Visitor::apply(Data&) 兜底（不迁移 VSG
//     的逐 Value 类型模板 apply，同 Array 决策）。
//   - class_name() 用函数内 static 缓存 type_name（运行时 demangle）。
//   - clone 无默认参数（clang-tidy virtual-default-arguments）。
//   - 不迁移 explicit Value(Input&) 构造（读回统一走 read()）。
//   - std::string 不做特化：value_size()/data_size() 保留 sizeof(T) 语义，
//     与 StringArray 一致；VSG 按内容字节上报，PLS 无上传消费者，不迁移。
//   - data_release() 返回 nullptr：内嵌单值不可移交。
//   - 不覆写 compare()：沿 Object::compare（VSG 同，无内容三态比较）。
//   - 别名仅保留 PLS 现有类型集合（裁 pathValue 等，见文件底部）。
// ---------------------------------------------------------------------------

#include <pls/core/const_visitor.h>
#include <pls/core/data.h>
#include <pls/core/type_name.h>
#include <pls/core/visitor.h>
#include <pls/io/input.h>
#include <pls/io/output.h>
#include <pls/maths/mat4.h>
#include <pls/maths/quat.h>
#include <pls/maths/vec2.h>
#include <pls/maths/vec3.h>
#include <pls/maths/vec4.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>

namespace pls
{

// 单值数据封装：以 Data 统一接口承载一个 T 类型值（元数据/材质参数等）。
template<typename T>
class Value : public Data
{
public:
    using value_type = T;

    Value() = default;

    explicit Value(const Properties& properties) :
        Data(properties) {}

    explicit Value(const T& in_value) :
        _value(in_value) {}

    Value(const T& in_value, const Properties& properties) :
        Data(properties),
        _value(in_value) {}

    Value(const Value& rhs, const CopyOp& copyop = {}) :
        Data(rhs, copyop),
        _value(rhs._value) {}

    template<typename... Args>
    static ref_ptr<Value> create(Args&&... args)
    {
        return ref_ptr<Value>(new Value(std::forward<Args>(args)...));
    }

    template<typename... Args>
    static ref_ptr<Value> create_if(bool flag, Args&&... args)
    {
        if (flag)
            return ref_ptr<Value>(new Value(std::forward<Args>(args)...));
        return {};
    }

    // 无默认参数（clang-tidy virtual-default-arguments，项目惯例）。
    ref_ptr<Object> clone(const CopyOp& copyop) const override
    {
        return ref_ptr<Value>(new Value(*this, copyop));
    }

    size_t sizeof_object() const noexcept override { return sizeof(Value); }
    const char* class_name() const noexcept override
    {
        // 同 Array：函数内 static 缓存每次实例化的类型名。
        static const std::string name = type_name<Value<value_type>>();
        return name.c_str();
    }
    const std::type_info& type_info() const noexcept override { return typeid(*this); }
    bool is_compatible(const std::type_info& type) const noexcept override { return typeid(Value) == type || Data::is_compatible(type); }

    // 派发到 Visitor::apply(Data&)：单值类型不参与双重派发（同 Array）。
    void accept(Visitor& visitor) override { visitor.apply(*this); }
    void accept(ConstVisitor& visitor) const override { visitor.apply(*this); }

    // 序列化：Data 元数据后读写单值本身。
    void read(Input& input) override
    {
        Data::read(input);
        input.read("value", _value);
    }
    void write(Output& output) const override
    {
        Data::write(output);
        output.write("value", _value);
    }

    // --- 值访问 -----------------------------------------------------------
    value_type& value() { return _value; }
    const value_type& value() const { return _value; }

    void set(const value_type& v)
    {
        _value = v;
        dirty();
    }

    operator value_type& () { return _value; }
    operator const value_type& () const { return _value; }

    Value& operator=(const value_type& rhs)
    {
        _value = rhs;
        dirty();
        return *this;
    }

    // --- Data 纯虚接口（单元素、内嵌存储） --------------------------------
    size_t value_size() const noexcept override { return sizeof(value_type); }
    size_t value_count() const noexcept override { return 1; }
    bool data_available() const noexcept override { return true; }
    size_t data_size() const noexcept override { return sizeof(value_type); }
    void* data_pointer() noexcept override { return &_value; }
    const void* data_pointer() const noexcept override { return &_value; }
    void* data_pointer(size_t index) noexcept override { return index == 0 ? &_value : nullptr; }
    const void* data_pointer(size_t index) const noexcept override { return index == 0 ? &_value : nullptr; }
    // 内嵌单值不持有独立分配的内存，不可移交。
    void* data_release() override { return nullptr; }

    uint32_t dimensions() const noexcept override { return 1; }
    uint32_t width() const noexcept override { return 1; }
    uint32_t height() const noexcept override { return 1; }
    uint32_t depth() const noexcept override { return 1; }

protected:
    ~Value() override = default;

private:
    value_type _value{};
};

// 类型别名（PascalCase）。仅 PLS maths 现有类型对应的集合；VSG 的
// pathValue/dboxValue 等 PLS 无对应类型（或会破坏 core 零依赖），不迁移。
// boolValue 为 PLS 扩展（bool 经 int8 通道读写，供元数据 bool 值使用）。
using StringValue = Value<std::string>;
using BoolValue = Value<bool>;
using ByteValue = Value<int8_t>;
using UByteValue = Value<uint8_t>;
using ShortValue = Value<int16_t>;
using UShortValue = Value<uint16_t>;
using IntValue = Value<int32_t>;
using UIntValue = Value<uint32_t>;
using Int64Value = Value<int64_t>;
using UInt64Value = Value<uint64_t>;
using FloatValue = Value<float>;
using DoubleValue = Value<double>;
using QuatValue = Value<quat>;
using Vec2Value = Value<vec2>;
using Vec3Value = Value<vec3>;
using Vec4Value = Value<vec4>;
using Mat4Value = Value<mat4>;
using Block64Value = Value<block64>;
using Block128Value = Value<block128>;

// --- Object 元数据模板 -------------------------------------------------------
// 声明见 object.h；定义需 Value<T> 完整，故放此处（与 VSG Object.h 声明 /
// Value.h 定义同构）。set_value(key, v) 等价于 set_object(key, Value<T>::create(v))，
// 以单值 Data 对象承载标量/字符串/vec 等元数据。
template<typename T>
void Object::set_value(const std::string& key, const T& value)
{
    set_object(key, Value<T>::create(value));
}

// const char* 便捷重载（声明 object.h）：函数体需实例化 Value<std::string>，
// 但 Object 类级 PLS_API 下使用方以 dllimport 链接，头内 out-of-class inline
// 定义不会在 DLL 内 emit（库内无调用点）→ 客户端 LNK2019。故实现移入
// src/core/object.cpp（include 本头后定义并随类导出）。此重载必要：模板
// set_value 的参数 T 若推导为 const char[N]/const char* 不匹配 string 语义。

// 读回单值元数据：键不存在或动态类型非 Value<T> 时返回 false（不改动 value）。
template<typename T>
bool Object::get_value(const std::string& key, T& value) const
{
    const Object* obj = object(key);
    if (!obj || typeid(*obj) != typeid(Value<T>)) return false;
    value = static_cast<const Value<T>*>(obj)->value();
    return true;
}

} // namespace pls
