#pragma once

// ---------------------------------------------------------------------------
// Array<T>：一维数据数组（Data 的主要子类）。
//
// 对齐 VSG vsg/core/Array.h。与 VSG 原版的差异（记录于 docs/reference/vsg_migration/
// 08_io_mapping.md「Data 体系（core 域）」）：
//   - accept() 定义在类内，visitor.apply(*this) 派发到 Visitor::apply(Data&)
//     兜底重载（数组元素类型不参与双重派发），不依赖 Visitor.h 的模板机制。
//   - class_name() 用函数内 static 缓存 type_name 结果：PLS type_name 是运行时
//     demangle（返回 std::string 临时量），不能直接返回 c_str()。
//   - clone 无默认参数（clang-tidy virtual-default-arguments，项目惯例）。
//   - read()/write() 推迟到 io 阶段 6。
//   - 数组别名仅保留 PLS maths 现有类型对应的集合（砍 dvec/bvec/ivec 等
//     PLS 不存在的 vec 变体，见文件底部别名区）。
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

#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <utility>

namespace pls
{

// 一维数据数组：元素类型 T，支持按字节步长（properties.stride）访问。
// 存储形态三种：自有内存（本类分配/释放）、外部接管（data_release 移交）、
// 引用其它 Data 子区间（storage + offset）。
template<typename T>
class Array : public Data
{
public:
    using value_type = T;
    using iterator = stride_iterator<value_type>;
    using const_iterator = stride_iterator<const value_type>;

    Array() = default;

    Array(const Array& rhs, const CopyOp& copyop = {}) :
        Data(rhs, copyop),
        _size(rhs._size)
    {
        if (_size != 0)
        {
            _data = _allocate(_size);
            auto dest_v = _data;
            for (const auto& v : rhs) *(dest_v++) = v;
        }
        dirty();
    }

    explicit Array(uint32_t num_elements, const Properties& in_properties = {}) :
        Data(in_properties, sizeof(value_type)),
        _data(_allocate(num_elements)),
        _size(num_elements) { dirty(); }

    Array(uint32_t num_elements, value_type* data, const Properties& in_properties = {}, MipmapLayout* mipmap_layout = nullptr) :
        Data(in_properties, sizeof(value_type)),
        _data(data),
        _size(num_elements)
    {
        set_mipmap_layout(mipmap_layout);
        dirty();
    }

    Array(uint32_t num_elements, const value_type& value, const Properties& in_properties = {}) :
        Data(in_properties, sizeof(value_type)),
        _data(_allocate(num_elements)),
        _size(num_elements)
    {
        for (auto& v : *this) v = value;
        dirty();
    }

    Array(ref_ptr<Data> storage, uint32_t offset, uint32_t stride, uint32_t num_elements, const Properties& in_properties = {}, MipmapLayout* mipmap_layout = nullptr) :
        _size(0)
    {
        assign(storage, offset, stride, num_elements, in_properties, mipmap_layout);
    }

    explicit Array(std::initializer_list<value_type> l) :
        _data(_allocate(l.size())),
        _size(static_cast<uint32_t>(l.size()))
    {
        properties.stride = sizeof(value_type);
        iterator itr = begin();
        for (const value_type& v : l) { (*itr++) = v; }
        dirty();
    }

    explicit Array(ref_ptr<Data> storage, uint32_t offset, uint32_t stride, std::initializer_list<value_type> l) :
        _size(0)
    {
        assign(storage, offset, stride, static_cast<uint32_t>(l.size()));
        iterator itr = begin();
        for (const value_type& v : l) { (*itr++) = v; }
        dirty();
    }

    template<typename... Args>
    static ref_ptr<Array> create(Args&&... args)
    {
        return ref_ptr<Array>(new Array(std::forward<Args>(args)...));
    }

    template<typename... Args>
    static ref_ptr<Array> create_if(bool flag, Args&&... args)
    {
        if (flag)
            return ref_ptr<Array>(new Array(std::forward<Args>(args)...));
        return {};
    }

    static ref_ptr<Array> create(std::initializer_list<value_type> l)
    {
        return ref_ptr<Array>(new Array(l));
    }

    static ref_ptr<Array> create(ref_ptr<Data> storage, uint32_t offset, uint32_t stride, std::initializer_list<value_type> l)
    {
        return ref_ptr<Array>(new Array(storage, offset, stride, l));
    }

    // 无默认参数：与项目其他 override 保持一致（clang-tidy virtual-default-arguments）。
    ref_ptr<Object> clone(const CopyOp& copyop) const override
    {
        return ref_ptr<Array>(new Array(*this, copyop));
    }

    size_t sizeof_object() const noexcept override { return sizeof(Array); }
    const char* class_name() const noexcept override
    {
        // PLS type_name 是运行时 demangle（返回 std::string 临时量），
        // 用函数内 static 缓存每次实例化的类型名（线程安全初始化）。
        static const std::string name = type_name<Array<value_type>>();
        return name.c_str();
    }
    const std::type_info& type_info() const noexcept override { return typeid(*this); }
    bool is_compatible(const std::type_info& type) const noexcept override { return typeid(Array) == type || Data::is_compatible(type); }

    // 派发到 Visitor::apply(Data&)：数组元素类型不参与双重派发，数据访问者
    // 以 Data 基类统一处理。
    void accept(Visitor& visitor) override { visitor.apply(*this); }
    void accept(ConstVisitor& visitor) const override { visitor.apply(*this); }

    // 序列化见下方 read()/write()（io 阶段 6 已回补，见 08_io_mapping.md「Data 体系」）。

    // 元素个数（mip_levels > 1 时按含 mipmap 总数计算）。
    size_t size() const { return (properties.mip_levels <= 1) ? _size : compute_value_count_including_mipmaps(); }

    bool available() const { return _data != nullptr; }
    bool empty() const { return _data == nullptr; }

    void clear()
    {
        _delete();

        _size = 0;
        _data = nullptr;
        _storage = nullptr;
    }

    Array& operator=(const Array& rhs)
    {
        if (&rhs == this) return *this;

        clear();
        _copy(rhs);
        _size = rhs._size;

        if (_size != 0)
        {
            _data = _allocate(_size);
            auto dest_v = _data;
            for (const auto& v : rhs) *(dest_v++) = v;
        }

        dirty();
        return *this;
    }

    // 接管外部内存：num_elements 个元素，data 为外部指针（本对象不负责释放）。
    void assign(uint32_t num_elements, value_type* data, const Properties& in_properties = {}, MipmapLayout* mipmap_layout = nullptr)
    {
        _delete();

        properties = in_properties;
        properties.stride = sizeof(value_type);
        _size = num_elements;
        _data = data;
        _storage = nullptr;

        set_mipmap_layout(mipmap_layout);
        dirty();
    }

    // 引用其它 Data 的存储子区间：offset 字节偏移，stride 字节步长。
    void assign(ref_ptr<Data> storage, uint32_t offset, uint32_t stride, uint32_t num_elements, const Properties& in_properties = {}, MipmapLayout* mipmap_layout = nullptr)
    {
        _delete();

        _storage = storage;
        properties = in_properties;
        properties.stride = stride;
        if (_storage && _storage->data_pointer())
        {
            _data = reinterpret_cast<value_type*>(reinterpret_cast<uint8_t*>(_storage->data_pointer()) + offset);
            _size = num_elements;
        }
        else
        {
            _data = nullptr;
            _size = 0;
        }

        set_mipmap_layout(mipmap_layout);
        dirty();
    }

    // 移交数据所有权：返回数据裸指针并清空本地（析构不再释放）。
    // 数据存于其它 Data（storage 模式）时返回 nullptr 且不释放。
    void* data_release() override
    {
        if (!_storage)
        {
            void* tmp = _data;
            _data = nullptr;
            _size = 0;
            return tmp;
        }
        return nullptr;
    }

    size_t value_size() const noexcept override { return sizeof(value_type); }

    // 序列化（io 阶段 6 回补）：Data 元数据后读写实际存储的元素（mipmap 由
    // properties 承载，此处仅按存储数读写，读回后由 compute_* 恢复语义）。
    // 模板需完整 Input/Output 类型，故 array.h 直接 include io 头
    // （VSG 原版同款，域间仅此一处反向依赖，见 08_io_mapping.md）。
    void read(Input& input) override
    {
        Data::read(input);
        uint32_t count = 0;
        input.read_value<uint32_t>("count", count);
        if (_data) _delete(); // 释放旧数据（无参版本操作成员 _data）
        _size = count;
        _data = (count != 0) ? _allocate(count) : nullptr;
        _storage = nullptr;
        if (count != 0) input.read(count, _data);
    }
    void write(Output& output) const override
    {
        Data::write(output);
        output.write_value<uint32_t>("count", static_cast<uint32_t>(_size));
        if (_size != 0) output.write(_size, _data);
    }

    // 三态内容比较（对齐 VSG Array::compare）：Data 元数据 + 元素个数 + 逐元素。
    // PLS Data::compare 只比元数据，内容比较在此补齐（Geometry::compare 依赖）。
    int compare(const Object& rhs) const override
    {
        if (int result = Data::compare(rhs); result != 0)
        {
            return result;
        }
        const auto& other = static_cast<const Array&>(rhs);
        if (_size != other._size)
        {
            return _size < other._size ? -1 : 1;
        }
        for (uint32_t i = 0; i < _size; ++i)
        {
            const auto& lhs_value = (*this)[i];
            const auto& rhs_value = other[i];
            if (lhs_value == rhs_value)
            {
                continue;
            }
            return lhs_value < rhs_value ? -1 : 1;
        }
        return 0;
    }
    size_t value_count() const noexcept override { return size(); }

    bool data_available() const noexcept override { return available(); }
    size_t data_size() const noexcept override { return size() * properties.stride; }

    void* data_pointer() noexcept override { return _data; }
    const void* data_pointer() const noexcept override { return _data; }

    void* data_pointer(size_t i) noexcept override { return data(i); }
    const void* data_pointer(size_t i) const noexcept override { return data(i); }

    uint32_t dimensions() const noexcept override { return 1; }
    uint32_t width() const noexcept override { return _size; }
    uint32_t height() const noexcept override { return 1; }
    uint32_t depth() const noexcept override { return 1; }

    value_type* data() { return _data; }
    const value_type* data() const { return _data; }

    inline value_type* data(size_t i)
    {
        return reinterpret_cast<value_type*>(reinterpret_cast<uint8_t*>(_data) + i * static_cast<size_t>(properties.stride));
    }
    inline const value_type* data(size_t i) const
    {
        return reinterpret_cast<const value_type*>(reinterpret_cast<const uint8_t*>(_data) + i * static_cast<size_t>(properties.stride));
    }

    value_type& operator[](size_t i) { return *data(i); }
    const value_type& operator[](size_t i) const { return *data(i); }

    value_type& at(size_t i) { return *data(i); }
    const value_type& at(size_t i) const { return *data(i); }

    void set(size_t i, const value_type& v) { *data(i) = v; }

    Data* storage() { return _storage.get(); }
    const Data* storage() const { return _storage.get(); }

    iterator begin() { return iterator{_data, properties.stride}; }
    const_iterator begin() const { return const_iterator{_data, properties.stride}; }

    iterator end() { return iterator{data(_size), properties.stride}; }
    const_iterator end() const { return const_iterator{data(_size), properties.stride}; }

protected:
    ~Array() override { _delete(); }

    // 按 allocator_type 分配 size 个元素（三种策略，对齐 VSG）。
    value_type* _allocate(size_t size) const
    {
        if (size == 0) return nullptr;
        if (properties.allocator_type == AllocatorType::NewDelete)
            return new value_type[size];
        if (properties.allocator_type == AllocatorType::MallocFree)
            return new (std::malloc(sizeof(value_type) * size)) value_type[size];
        // VsgAllocator 与 NoDelete：块分配器（NoDelete 分配但 _delete 不释放）。
        return new (pls::allocate(sizeof(value_type) * size, AllocatorAffinity::Data)) value_type[size];
    }

    void _delete()
    {
        if (!_storage && _data)
        {
            if (properties.allocator_type == AllocatorType::NewDelete)
                delete[] _data;
            else if (properties.allocator_type == AllocatorType::MallocFree)
                std::free(_data);
            else if (properties.allocator_type == AllocatorType::VsgAllocator)
                pls::deallocate(_data);
            // NoDelete：不释放（静态/全局数据，交由进程生命周期管理）。
        }

        _clear();
    }

private:
    value_type* _data = nullptr;
    uint32_t _size = 0;
    ref_ptr<Data> _storage;
};

// 数组类型别名（PascalCase，PLS 命名规范）。仅 PLS maths 现有类型对应的集合；
// VSG 的 dvec/bvec/ivec 等变体 PLS 无对应类型，不迁移。
using StringArray = Array<std::string>;
using ByteArray = Array<int8_t>;
using UByteArray = Array<uint8_t>;
using ShortArray = Array<int16_t>;
using UShortArray = Array<uint16_t>;
using IntArray = Array<int32_t>;
using UIntArray = Array<uint32_t>;
using Int64Array = Array<int64_t>;
using UInt64Array = Array<uint64_t>;
using FloatArray = Array<float>;
using DoubleArray = Array<double>;
using QuatArray = Array<quat>;
using Vec2Array = Array<vec2>;
using Vec3Array = Array<vec3>;
using Vec4Array = Array<vec4>;
using Mat4Array = Array<mat4>;
using Block64Array = Array<block64>;
using Block128Array = Array<block128>;

} // namespace pls
