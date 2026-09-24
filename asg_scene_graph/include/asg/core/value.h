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
//     与 StringArray 一致；VSG 按内容字节上报，asg 无上传消费者，不迁移。
//   - data_release() 返回 nullptr：内嵌单值不可移交。
//   - 不覆写 compare()：沿 Object::compare（VSG 同，无内容三态比较）。
//   - 别名仅保留 asg 现有类型集合（裁 pathValue 等，见文件底部）。
// ---------------------------------------------------------------------------

#include <asg/core/const_visitor.h>
#include <asg/core/data.h>
#include <asg/core/metadata.h>
#include <asg/core/type_name.h>
#include <asg/core/visitor.h>
#include <asg/io/input.h>
#include <asg/io/output.h>
#include <asg/maths/mat4.h>
#include <asg/maths/quat.h>
#include <asg/maths/vec2.h>
#include <asg/maths/vec3.h>
#include <asg/maths/vec4.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>

namespace asg
{

// ---------------------------------------------------------------------------
// ValueKindTraits —— 元数据值域的**显式类型标签**（D92 / M4）
//
// 标签必须**显式**且**稳定**：JSON 原生类型无法区分 `int`/`float`、`vec3`/`array`，
// 靠形状推断必脆（提案 1 约束①）；同时**不能**用 C++ 类型名（`type_name<Value<T>>()`
// 随编译器/版本变，无法跨语言映射）。故采用 **EXT_structural_metadata** 的
// `type/componentType` 命名（A5：参照其类型系统，不照搬其存储形态）。
//
// 未列出的 `T` ⇒ 返回 **nullptr** ⇒ **不可作元数据值**（`Metadata` 会拒绝；`Array*`
// 家族同理，见 `Data::value_kind()` 默认实现）。
//
// **扩展位**（提案 1 约束③）：自定义 `T` 可**特化本模板**返回 `"JSON"`，由 `T` 自己
// 提供 `to_json`/`from_json` —— 既保可映射，又不憋死上层。
// ---------------------------------------------------------------------------
template<typename T>
struct ValueKindTraits
{
    static constexpr const char* kind() noexcept
    {
        // asg 侧为 `_FLOAT32` 家族（`vec2/3/4`、`quat`、`mat4` 均为 float 分量）。
        if constexpr (std::is_same_v<T, bool>) return "BOOLEAN";
        else if constexpr (std::is_same_v<T, std::string>) return "STRING";
        else if constexpr (std::is_same_v<T, int8_t>) return "SCALAR/INT8";
        else if constexpr (std::is_same_v<T, uint8_t>) return "SCALAR/UINT8";
        else if constexpr (std::is_same_v<T, int16_t>) return "SCALAR/INT16";
        else if constexpr (std::is_same_v<T, uint16_t>) return "SCALAR/UINT16";
        else if constexpr (std::is_same_v<T, int32_t>) return "SCALAR/INT32";
        else if constexpr (std::is_same_v<T, uint32_t>) return "SCALAR/UINT32";
        else if constexpr (std::is_same_v<T, int64_t>) return "SCALAR/INT64";
        else if constexpr (std::is_same_v<T, uint64_t>) return "SCALAR/UINT64";
        else if constexpr (std::is_same_v<T, float>) return "SCALAR/FLOAT32";
        else if constexpr (std::is_same_v<T, double>) return "SCALAR/FLOAT64";
        else if constexpr (std::is_same_v<T, vec2>) return "VEC2/FLOAT32";
        else if constexpr (std::is_same_v<T, vec3>) return "VEC3/FLOAT32";
        else if constexpr (std::is_same_v<T, vec4>) return "VEC4/FLOAT32";
        else if constexpr (std::is_same_v<T, quat>) return "QUAT/FLOAT32";   // EXT 无 QUAT ⇒ asg 扩展
        else if constexpr (std::is_same_v<T, mat4>) return "MAT4/FLOAT32";
        else if constexpr (std::is_same_v<T, block64>) return "BLOB/64";     // 非 JSON 原生 ⇒ base64
        else if constexpr (std::is_same_v<T, block128>) return "BLOB/128";
        else return nullptr;
    }
};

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

    // --- 元数据值域（D92 / M4）--------------------------------------------
    // 类型标签（nullptr = 本 T 不支持作元数据值，见文件头 ValueKindTraits）。
    const char* value_kind() const noexcept override { return ValueKindTraits<value_type>::kind(); }

    // 值内容三态比较（M4：`Metadata::compare` 由指针比较升级为**内容比较**，TF8）。
    // 同 kind 才可比（上层先比 kind）；`Data::compare_value` 的「长度 + memcmp」对 POD
    // 单值已足够，只有 `std::string` 需要内容语义（`sizeof(std::string)` 会比对到
    // 指针/SSO 缓冲，不是字符串内容）。
    int compare_value(const Data& rhs) const override
    {
        const auto* other = dynamic_cast<const Value*>(&rhs);
        if (other == nullptr)
        {
            return 1; // 非同类型：上层用 kind 定序，走到这里说明调用序有误（保守返回非零）
        }
        if constexpr (std::is_same_v<value_type, std::string>)
        {
            const int result = _value.compare(other->_value);
            return result < 0 ? -1 : (result > 0 ? 1 : 0);
        }
        else
        {
            return Data::compare_value(rhs);
        }
    }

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

// 类型别名（PascalCase）。仅 asg maths 现有类型对应的集合；VSG 的
// pathValue/dboxValue 等 asg 无对应类型（或会破坏 core 零依赖），不迁移。
// boolValue 为 asg 扩展（bool 经 int8 通道读写，供元数据 bool 值使用）。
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

// --- Metadata 值域模板 -------------------------------------------------------
// 声明见 metadata.h；定义需 `Value<T>` 完整，故放此处（与旧 `Object::set_value`
// 同款约定）。**裸值便利重载**：`md->add_entry("k", 42)` 内部即 `Value<int>::create(42)`。
// ⚠️ `Object` 上**不再有** `set_value` / `get_value`（D93：元数据面整体撤出宿主）⇒
//    所有元数据操作都显式经宿主拿到容器（`asset->get_or_create_metadata()` / `metadata()`）。
template<typename T>
    requires(!is_ref_ptr_v<T>)
bool Metadata::add_entry(const std::string& key, const T& value)
{
    return add_entry(key, Value<T>::create(value));
}

template<typename T>
    requires(!is_ref_ptr_v<T>)
bool Metadata::set_entry(const std::string& key, const T& value)
{
    return set_entry(key, Value<T>::create(value));
}

// 类型化读回：键不存在、或动态类型非 `Value<T>` 时返回 false（不改动 value）。
// ⚠️ 经 `ref_entry()`（**锁内 +1**）取强引用后再取值 ⇒ 读值期间对象必然存活
//（锁纪律①；写成 `entry(key)` + 裸指针会留下 UAF 窗口）。
// 想区分"键不存在"与"类型不符"：`has_key()` + `kind()`。
template<typename T>
bool Metadata::get_entry(const std::string& key, T& value) const
{
    const ref_ptr<Data> held = ref_entry(key);
    const auto* typed = held ? dynamic_cast<const Value<T>*>(held.get()) : nullptr;
    if (typed == nullptr)
    {
        return false;
    }
    value = typed->value();
    return true;
}

} // namespace asg
