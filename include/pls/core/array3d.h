#pragma once

// ---------------------------------------------------------------------------
// Array3D<T>：三维数据数组（Data 的子类，dimensions()=3）。
//
// 对齐 VSG vsg/core/Array3D.h，与 PLS Array2D<T> 同范式（「完整 core」对齐
// 补全项；体素等 3D 数据容器，PLS 尚无 3D 纹理消费者，按 VSG 完整 core
// 清单补齐）。与 VSG 原版的差异（延续 array2d.h 头注释的 Data 体系约定）：
//   - accept() 定义在类内，visitor.apply(*this) 派发到 Visitor::apply(Data&)
//     兜底重载（元素类型不参与双重派发），与 Array/Array2D 一致。
//   - class_name() 用函数内 static 缓存 type_name 结果（PLS type_name 运行时
//     demangle，不能直接返回 c_str()）。
//   - clone 无默认参数（clang-tidy virtual-default-arguments，项目惯例）。
//   - read()/write() 简化（与 Array/Array2D 一致）：Data 元数据后读写
//     width/height/depth 与存储元素；storage 子区间序列化分支不迁移
//     （读回统一按自有内存重建）。
//   - 别名仅保留 PLS maths 现有类型（同 array2d.h 集合，裁 dvec/bvec/ivec
//     等 VSG 变体）。
// ---------------------------------------------------------------------------

#include <pls/core/const_visitor.h>
#include <pls/core/data.h>
#include <pls/core/type_name.h>
#include <pls/core/visitor.h>
#include <pls/io/input.h>
#include <pls/io/output.h>
#include <pls/maths/vec4.h>

#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>

namespace pls
{

// 三维数据数组：width × height × depth 个元素，行主序存储（index(i,j,k) =
// k*width*height + j*width + i，x 分量最快）。存储形态与 Array/Array2D
// 一致：自有内存 / 外部接管 / 引用其它 Data 子区间。
template<typename T>
class Array3D : public Data
{
public:
    using value_type = T;
    using iterator = stride_iterator<value_type>;
    using const_iterator = stride_iterator<const value_type>;

    Array3D() = default;

    Array3D(const Array3D& rhs, const CopyOp& copyop = {}) :
        Data(rhs, copyop),
        _width(rhs._width),
        _height(rhs._height),
        _depth(rhs._depth)
    {
        if (_width != 0 && _height != 0 && _depth != 0)
        {
            _data = _allocate(static_cast<size_t>(_width) * static_cast<size_t>(_height) * static_cast<size_t>(_depth));
            auto dest_v = _data;
            for (const auto& v : rhs) *(dest_v++) = v;
        }
        dirty();
    }

    explicit Array3D(uint32_t width, uint32_t height, uint32_t depth, const Properties& in_properties = {}) :
        Data(in_properties, sizeof(value_type)),
        _data(_allocate(static_cast<size_t>(width) * static_cast<size_t>(height) * static_cast<size_t>(depth))),
        _width(width),
        _height(height),
        _depth(depth) { dirty(); }

    Array3D(uint32_t width, uint32_t height, uint32_t depth, value_type* data, const Properties& in_properties = {}, MipmapLayout* mipmap_layout = nullptr) :
        Data(in_properties, sizeof(value_type)),
        _data(data),
        _width(width),
        _height(height),
        _depth(depth)
    {
        set_mipmap_layout(mipmap_layout);
        dirty();
    }

    Array3D(uint32_t width, uint32_t height, uint32_t depth, const value_type& value, const Properties& in_properties = {}) :
        Data(in_properties, sizeof(value_type)),
        _data(_allocate(static_cast<size_t>(width) * static_cast<size_t>(height) * static_cast<size_t>(depth))),
        _width(width),
        _height(height),
        _depth(depth)
    {
        for (auto& v : *this) v = value;
        dirty();
    }

    Array3D(ref_ptr<Data> storage, uint32_t offset, uint32_t stride, uint32_t width, uint32_t height, uint32_t depth, const Properties& in_properties = {}, MipmapLayout* mipmap_layout = nullptr) :
        _width(0),
        _height(0),
        _depth(0)
    {
        assign(storage, offset, stride, width, height, depth, in_properties, mipmap_layout);
    }

    template<typename... Args>
    static ref_ptr<Array3D> create(Args&&... args)
    {
        return ref_ptr<Array3D>(new Array3D(std::forward<Args>(args)...));
    }

    template<typename... Args>
    static ref_ptr<Array3D> create_if(bool flag, Args&&... args)
    {
        if (flag)
            return ref_ptr<Array3D>(new Array3D(std::forward<Args>(args)...));
        return {};
    }

    // 无默认参数：与项目其他 override 保持一致（clang-tidy virtual-default-arguments）。
    ref_ptr<Object> clone(const CopyOp& copyop) const override
    {
        return ref_ptr<Array3D>(new Array3D(*this, copyop));
    }

    size_t sizeof_object() const noexcept override { return sizeof(Array3D); }
    const char* class_name() const noexcept override
    {
        // PLS type_name 是运行时 demangle（返回 std::string 临时量），
        // 用函数内 static 缓存每次实例化的类型名（线程安全初始化）。
        static const std::string name = type_name<Array3D<value_type>>();
        return name.c_str();
    }
    const std::type_info& type_info() const noexcept override { return typeid(*this); }
    bool is_compatible(const std::type_info& type) const noexcept override { return typeid(Array3D) == type || Data::is_compatible(type); }

    // 派发到 Visitor::apply(Data&)：元素类型不参与双重派发（与 Array/Array2D 一致）。
    void accept(Visitor& visitor) override { visitor.apply(*this); }
    void accept(ConstVisitor& visitor) const override { visitor.apply(*this); }

    // 元素总数（mip_levels > 1 时按含 mipmap 总数计算）。
    size_t size() const { return (properties.mip_levels <= 1) ? (static_cast<size_t>(_width) * static_cast<size_t>(_height) * static_cast<size_t>(_depth)) : compute_value_count_including_mipmaps(); }

    bool available() const { return _data != nullptr; }
    bool empty() const { return _data == nullptr; }

    void clear()
    {
        _delete();

        _width = 0;
        _height = 0;
        _depth = 0;
        _data = nullptr;
        _storage = nullptr;
    }

    Array3D& operator=(const Array3D& rhs)
    {
        if (&rhs == this) return *this;

        clear();
        _copy(rhs);
        _width = rhs._width;
        _height = rhs._height;
        _depth = rhs._depth;

        if (_width != 0 && _height != 0 && _depth != 0)
        {
            _data = _allocate(static_cast<size_t>(_width) * static_cast<size_t>(_height) * static_cast<size_t>(_depth));
            auto dest_v = _data;
            for (const auto& v : rhs) *(dest_v++) = v;
        }

        dirty();
        return *this;
    }

    // 接管外部内存：width × height × depth 个元素，data 为外部指针（本对象不负责释放）。
    void assign(uint32_t width, uint32_t height, uint32_t depth, value_type* data, const Properties& in_properties = {}, MipmapLayout* mipmap_layout = nullptr)
    {
        _delete();

        properties = in_properties;
        properties.stride = sizeof(value_type);
        _width = width;
        _height = height;
        _depth = depth;
        _data = data;
        _storage = nullptr;

        set_mipmap_layout(mipmap_layout);
        dirty();
    }

    // 引用其它 Data 的存储子区间：offset 字节偏移，stride 字节步长。
    void assign(ref_ptr<Data> storage, uint32_t offset, uint32_t stride, uint32_t width, uint32_t height, uint32_t depth, const Properties& in_properties = {}, MipmapLayout* mipmap_layout = nullptr)
    {
        _delete();

        _storage = storage;
        properties = in_properties;
        properties.stride = stride;
        if (_storage && _storage->data_pointer())
        {
            _data = reinterpret_cast<value_type*>(reinterpret_cast<uint8_t*>(_storage->data_pointer()) + offset);
            _width = width;
            _height = height;
            _depth = depth;
        }
        else
        {
            _data = nullptr;
            _width = 0;
            _height = 0;
            _depth = 0;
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
            _width = 0;
            _height = 0;
            _depth = 0;
            return tmp;
        }
        return nullptr;
    }

    size_t value_size() const noexcept override { return sizeof(value_type); }

    // 序列化（与 Array/Array2D 对齐）：Data 元数据后读写 width/height/depth 与存储元素。
    void read(Input& input) override
    {
        Data::read(input);
        uint32_t w = 0;
        uint32_t h = 0;
        uint32_t d = 0;
        input.read_value<uint32_t>("width", w);
        input.read_value<uint32_t>("height", h);
        input.read_value<uint32_t>("depth", d);
        if (_data) _delete();
        _width = w;
        _height = h;
        _depth = d;
        _data = (_width != 0 && _height != 0 && _depth != 0) ? _allocate(static_cast<size_t>(_width) * static_cast<size_t>(_height) * static_cast<size_t>(_depth)) : nullptr;
        _storage = nullptr;
        if (size() != 0) input.read(size(), _data);
    }
    void write(Output& output) const override
    {
        Data::write(output);
        output.write_value<uint32_t>("width", _width);
        output.write_value<uint32_t>("height", _height);
        output.write_value<uint32_t>("depth", _depth);
        if (size() != 0) output.write(size(), _data);
    }

    // 三态内容比较（对齐 VSG Array3D/PLS Array2D）：元数据 + 三维尺寸 + 逐元素。
    int compare(const Object& rhs) const override
    {
        if (int result = Data::compare(rhs); result != 0)
        {
            return result;
        }
        const auto& other = static_cast<const Array3D&>(rhs);
        if (_width != other._width)
        {
            return _width < other._width ? -1 : 1;
        }
        if (_height != other._height)
        {
            return _height < other._height ? -1 : 1;
        }
        if (_depth != other._depth)
        {
            return _depth < other._depth ? -1 : 1;
        }
        for (size_t i = 0; i < size(); ++i)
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

    // 三维数据：dimensions()=3，width/height/depth 均为真值。backend 据此建
    // 3D 纹理（PLS 尚无消费者，接口先行对齐 Data 抽象）。
    uint32_t dimensions() const noexcept override { return 3; }
    uint32_t width() const noexcept override { return _width; }
    uint32_t height() const noexcept override { return _height; }
    uint32_t depth() const noexcept override { return _depth; }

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

    // 行主序线性索引：index(i, j, k) = k*width*height + j*width + i（x 分量最快）。
    size_t index(uint32_t i, uint32_t j, uint32_t k) const noexcept { return static_cast<size_t>(static_cast<size_t>(k) * static_cast<size_t>(_width) * static_cast<size_t>(_height) + static_cast<size_t>(j) * static_cast<size_t>(_width) + static_cast<size_t>(i)); }

    value_type& operator[](size_t i) { return *data(i); }
    const value_type& operator[](size_t i) const { return *data(i); }

    value_type& at(size_t i) { return *data(i); }
    const value_type& at(size_t i) const { return *data(i); }

    // 3D 访问：operator()(i, j, k)，i 为 x/width，j 为 y/height，k 为 z/depth。
    value_type& operator()(uint32_t i, uint32_t j, uint32_t k) { return *data(index(i, j, k)); }
    const value_type& operator()(uint32_t i, uint32_t j, uint32_t k) const { return *data(index(i, j, k)); }

    value_type& at(uint32_t i, uint32_t j, uint32_t k) { return *data(index(i, j, k)); }
    const value_type& at(uint32_t i, uint32_t j, uint32_t k) const { return *data(index(i, j, k)); }

    void set(size_t i, const value_type& v) { *data(i) = v; }
    void set(uint32_t i, uint32_t j, uint32_t k, const value_type& v) { *data(index(i, j, k)) = v; }

    Data* storage() { return _storage.get(); }
    const Data* storage() const { return _storage.get(); }

    iterator begin() { return iterator{_data, properties.stride}; }
    const_iterator begin() const { return const_iterator{_data, properties.stride}; }

    iterator end() { return iterator{data(size()), properties.stride}; }
    const_iterator end() const { return const_iterator{data(size()), properties.stride}; }

protected:
    ~Array3D() override { _delete(); }

    // 按 allocator_type 分配 size 个元素（三种策略，与 Array/Array2D 一致）。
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
    uint32_t _width = 0;
    uint32_t _height = 0;
    uint32_t _depth = 0;
    ref_ptr<Data> _storage;
};

// 三维数组类型别名（PascalCase，PLS 命名规范）。集合与 array2d.h 对齐（仅 PLS
// maths 现有类型）；VSG 的 dvec/bvec/ivec 等变体 PLS 无对应类型，不迁移。
using StringArray3D = Array3D<std::string>;
using ByteArray3D = Array3D<int8_t>;
using UByteArray3D = Array3D<uint8_t>;
using ShortArray3D = Array3D<int16_t>;
using UShortArray3D = Array3D<uint16_t>;
using IntArray3D = Array3D<int32_t>;
using UIntArray3D = Array3D<uint32_t>;
using Int64Array3D = Array3D<int64_t>;
using UInt64Array3D = Array3D<uint64_t>;
using FloatArray3D = Array3D<float>;
using DoubleArray3D = Array3D<double>;
using Vec2Array3D = Array3D<vec2>;
using Vec3Array3D = Array3D<vec3>;
using Vec4Array3D = Array3D<vec4>;
using Mat4Array3D = Array3D<mat4>;
using Block64Array3D = Array3D<block64>;
using Block128Array3D = Array3D<block128>;
using UBVec4Array3D = Array3D<ubvec4>; // RGBA8 体素：每通道 uint8

} // namespace pls
