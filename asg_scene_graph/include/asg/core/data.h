#pragma once

// ---------------------------------------------------------------------------
// Data：场景图数据基类（顶点/索引/纹理像素等 CPU 数据的抽象）。
//
// 对齐 VSG vsg/core/Data.h。与 VSG 原版的差异（记录于 docs/reference/vsg_migration/
// 08_io_mapping.md「Data 体系（core 域）」）：
//   - format 用 uint32_t 存 Vulkan VkFormat 数值（0 = 未定义），不引入
//     vulkan.h 依赖；backend 域负责与 VkFormat 互转（AGENTS.md 数学约定 5）。
//   - imageViewType 改 enum class ImageViewType（值对齐 VkImageViewType），
//     face_depth_and_count 用枚举分支而非 Vulkan 宏。
//   - Origin / DataVariance 改 enum class（AGENTS.md 6.1-7 纯分类标记约定）。
//   - 不迁移 operator new/delete：asg Object 无自定义 operator new，保持一致。
//   - _copy 不复制元数据（`Metadata`，D92/M2）：容器侧现已提供整表接口
//     （`snapshot`/`assign`），故此处是**语义选择而非接口限制**（见 data.cpp）。
//   - read()/write() 推迟到 io 阶段 6（Input/Output 落地后回补，同 IoOptions 先例）。
// ---------------------------------------------------------------------------

#include <asg/core/allocator.h>
#include <asg/core/copy_op.h>
#include <asg/core/object.h>

#include <cstddef>
#include <cstdint>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace asg
{

// 数据修改计数：记录 Data 内容被修改的次数，渲染端据此做增量更新判断。
struct ModifiedCount
{
    uint32_t count = 0;

    bool operator==(const ModifiedCount& rhs) const noexcept { return count == rhs.count; }
    bool operator!=(const ModifiedCount& rhs) const noexcept { return count != rhs.count; }

    void operator++() noexcept { ++count; }
};

// 64 位压缩纹素块（BC 类压缩纹理格式的最小单元）。
struct block64
{
    uint8_t value[8];
};

// 128 位压缩纹素块（BC 类压缩纹理格式的最小单元）。
struct block128
{
    uint8_t value[16];
};

// 图像/数据原点提示：用于纹理坐标映射（位 0 x 轴、位 1 y 轴、位 2 z 轴）。
// 值对齐 VSG Origin（2 = BottomLeft；Vulkan 图像原点默认左上，记为 0）。
enum class Origin : uint8_t
{
    TopLeft = 0,
    BottomLeft = 2,
};

// 数据变动方式提示：渲染端据此决定何时把数据上传 GPU、何时释放 CPU 副本。
enum class DataVariance : uint8_t
{
    StaticData = 0,                     // 数据视为不变
    StaticDataUnrefAfterTransfer = 1,   // 上传 GPU 后释放 CPU 引用
    DynamicData = 2,                    // 每次记录遍历前更新并重新上传
    DynamicDataTransferAfterRecord = 3, // 记录遍历期间更新并重新上传
};

// 图像视图类型：值对齐 VkImageViewType（-1 = 未定义）。face_depth_and_count
// 依据它计算面数/深度；backend 域与 Vulkan 互转时 1:1 数值映射。
enum class ImageViewType : int8_t
{
    Undefined = -1,
    Type1D = 0,
    Type2D = 1,
    Type3D = 2,
    Cube = 3,
    Type1DArray = 4,
    Type2DArray = 5,
    CubeArray = 6,
};

// 按字节步长前进的迭代器：stride 以字节计，支持元素间存在填充的数组
// （如压缩纹理块、顶点属性交错布局）。T 可为 const 类型（const 迭代器）。
template<typename T>
struct stride_iterator
{
    using value_type = T;
    using iterator_category = std::forward_iterator_tag;
    using difference_type = std::ptrdiff_t;
    using pointer = T*;
    using reference = T&;

    value_type* ptr = nullptr;
    uint32_t stride = 0; // 步长，单位字节

    inline void advance()
    {
        if constexpr (std::is_const<value_type>::value)
            ptr = reinterpret_cast<value_type*>(reinterpret_cast<const uint8_t*>(ptr) + stride);
        else
            ptr = reinterpret_cast<value_type*>(reinterpret_cast<uint8_t*>(ptr) + stride);
    }

    stride_iterator& operator++()
    {
        advance();
        return *this;
    }
    stride_iterator operator++(int)
    {
        stride_iterator reval(*this);
        advance();
        return reval;
    }

    bool operator==(stride_iterator rhs) const { return ptr == rhs.ptr; }
    bool operator!=(stride_iterator rhs) const { return ptr != rhs.ptr; }
    bool operator<(stride_iterator rhs) const { return ptr < rhs.ptr; }
    bool operator<=(stride_iterator rhs) const { return ptr <= rhs.ptr; }
    bool operator>(stride_iterator rhs) const { return ptr > rhs.ptr; }
    bool operator>=(stride_iterator rhs) const { return ptr >= rhs.ptr; }

    value_type& operator*() { return *reinterpret_cast<value_type*>(ptr); }
    value_type* operator->() { return reinterpret_cast<value_type*>(ptr); }
};

// 数据基类：抽象「值、顶点、图像」等数据的存储与访问。
// 主要子类：Array（一维）以及后续的 Value / Array2D / Array3D。
class ASG_API Data : public Object
{
public:
    // 数据格式属性：格式、步长、mipmap、压缩块、原点、变动方式等。
    // ASG_API：compare/operator= 为 out-of-line（data.cpp），需跨 DLL 导出。
    struct ASG_API Properties
    {
        Properties() = default;
        Properties(const Properties& rhs) = default;

        // in_format 为 Vulkan VkFormat 数值（0 = 未定义）。asg 不依赖 Vulkan
        // 头文件，backend 域负责与 VkFormat 互转。
        explicit Properties(uint32_t in_format) :
            format(in_format) {}

        uint32_t format = 0;    // VkFormat 数值（0 = VK_FORMAT_UNDEFINED）
        uint32_t stride = 0;    // 元素字节步长；0 = 按 value_size 自动计算
        uint8_t mip_levels = 0; // mipmap 级数（0 = 无）
        uint8_t block_width = 1;  // 压缩块宽（非压缩为 1）
        uint8_t block_height = 1; // 压缩块高
        uint8_t block_depth = 1;  // 压缩块深
        Origin origin = Origin::TopLeft;                   // 原点提示
        ImageViewType image_view_type = ImageViewType::Undefined;   // 图像视图类型
        DataVariance data_variance = DataVariance::StaticData;      // 变动方式提示
        AllocatorType allocator_type = AllocatorType::VsgAllocator; // 分配策略

        // 三态比较：按成员出现顺序逐项比较（asg 无 compare_memory，手写）。
        int compare(const Properties& rhs) const noexcept;

        // 赋值：stride 仅当 rhs 非 0 时覆盖（保留目标的最小步长，VSG 同款语义）。
        Properties& operator=(const Properties& rhs);
    };

    Data() = default;

    Data(const Data& data, const CopyOp& copyop = {}) :
        Object(data, copyop), properties(data.properties) {}

    explicit Data(const Properties& layout) :
        properties(layout) {}

    Data(const Properties& layout, uint32_t min_stride) :
        properties(layout)
    {
        if (properties.stride < min_stride) properties.stride = min_stride;
    }

    // 序列化见下方 read()/write() 声明（io 阶段 6 已回补，实现于 data.cpp）。

    size_t sizeof_object() const noexcept override { return sizeof(Data); }
    bool is_compatible(const std::type_info& type) const noexcept override { return typeid(Data) == type || Object::is_compatible(type); }

    int compare(const Object& rhs_object) const override;

    // 序列化（io 阶段 6 回补）：读写 Properties 元数据（format/stride/mipmap/
    // 压缩块/origin/image_view_type/data_variance），实现见 data.cpp
    // （asg 无历史版本，无 VSG 的 0.6.1 版本分支）。
    void read(Input& input) override;
    void write(Output& output) const override;

    // 数据格式属性（直接读写，与 VSG 生态一致）。
    Properties properties;

    // 数据是否动态变动（DataVariance::DynamicData 及以上）。
    bool dynamic() const noexcept
    {
        return static_cast<uint8_t>(properties.data_variance) >= static_cast<uint8_t>(DataVariance::DynamicData);
    }

    virtual size_t value_size() const noexcept = 0;   // 单个元素字节数
    virtual size_t value_count() const noexcept = 0;  // 元素个数
    virtual bool data_available() const noexcept = 0; // 是否有数据
    virtual size_t data_size() const noexcept = 0;    // 数据总字节数
    virtual void* data_pointer() noexcept = 0;        // 数据起始指针
    virtual const void* data_pointer() const noexcept = 0;
    virtual void* data_pointer(size_t index) noexcept = 0; // 第 index 个元素指针
    virtual const void* data_pointer(size_t index) const noexcept = 0;
    virtual void* data_release() = 0;                 // 移交数据所有权（返回裸指针）

    // --- 元数据值域（D92 / M4）---------------------------------------------
    // 能否作 glTF `extras` 落盘的值，取决于它**是否自带显式类型标签** —— JSON 原生类型
    // 无法区分 `int`/`float`、`vec3`/`array`，**靠形状推断必脆**（提案 1 约束①）。
    // `Data` 默认返回 **nullptr = 不是元数据值**（`Array*` 家族即如此）；`Value<T>` 家族
    // 覆写为 EXT_structural_metadata 风格的 `type/componentType` 标签（见 value.h）。
    virtual const char* value_kind() const noexcept { return nullptr; }

    // 值内容三态比较（M4：使 `Metadata::compare` 由"指针值比较"升级为**内容比较**，TF8）。
    // 基类默认 = 「`data_size()` 序 + `memcmp`」⇒ 对 POD 单值与数组都给出**一致的全序**：
    // ⚠️ **顺序语义是字节序**（不跨端可移植），但**等值语义 = 内容相等** ✓ —— 调用方主要
    // 判 `== 0`（round-trip 断言即如此）；`Value<std::string>` 覆写为字符串字典序
    //（`sizeof(std::string)` 不含内容语义，memcmp 会比对到指针/SSO 缓冲）。
    virtual int compare_value(const Data& rhs) const;

    virtual uint32_t dimensions() const noexcept = 0; // 数据维数（1/2/3）
    virtual uint32_t width() const noexcept = 0;
    virtual uint32_t height() const noexcept = 0;
    virtual uint32_t depth() const noexcept = 0;

    // 面深度与面数：依据 image_view_type 与 depth() 计算（Cube 系列为 6 面）。
    std::pair<uint32_t, uint32_t> face_depth_and_count() const;

    // 像素范围 {width, height, depth, layers}：计入压缩块尺寸与 mipmap 布局。
    std::tuple<uint32_t, uint32_t, uint32_t, uint32_t> pixel_extents() const;

    // 元素是否连续存储（value_size == stride）。
    bool contiguous() const noexcept { return value_size() == properties.stride; }

    // 元素字节步长（stride 为 0 时按 value_size 计算）。
    uint32_t stride() const noexcept
    {
        return properties.stride ? properties.stride : static_cast<uint32_t>(value_size());
    }

    // 含 mipmap 的元素总数（block 压缩 + mipmap 布局按块对齐累计）。
    size_t compute_value_count_including_mipmaps() const;

    // 标记数据已修改（递增修改计数，渲染端增量更新依据）。
    void dirty() noexcept { ++_modified_count; }

    // 若数据修改计数与 mc 不同，则同步并返回 true。
    bool get_modified_count(ModifiedCount& mc) const noexcept
    {
        if (_modified_count != mc)
        {
            mc = _modified_count;
            return true;
        }
        return false;
    }

    // 数据修改计数是否与 mc 不同。
    bool different_modified_count(const ModifiedCount& mc) const noexcept { return _modified_count != mc; }

protected:
    ~Data() override = default;

    // 复制数据属性（`Data` 不携带元数据 —— D93：元数据只挂 `Asset` 派生类型）。
    void _copy(const Data& rhs);
    // `Array*::_delete()` 的收尾钩子；D93 后元数据不再挂 `Data` ⇒ 目前为空操作（见 data.cpp）。
    void _clear();

    ModifiedCount _modified_count;
};

using DataList = std::vector<ref_ptr<Data>>;

} // namespace asg
