#pragma once

// ---------------------------------------------------------------------------
// 序列化输入基类，参考 VulkanSceneGraph 的 vsg/io/Input.h 迁移（原版 MIT License）。
//
// Input 是序列化读方向的核心：纯虚函数族定义每种基础类型的读取通道，具体
// 格式（ascii/binary）在 io 阶段 8 的派生类中实现。对象读取经 ObjectFactory
// 按类名创建后回调 object->read(*this)——asg 在 io 阶段 6 为 Object/Data/
// IoOptions 回补的 read/write 虚函数即此回调链的消费端。
//
// 与 VSG 原版的差异（有意裁剪，详见 08_io_mapping.md「Input/Output（阶段 6）」）：
//   - 裁 long double / wstring 读取通道：asg 无消费者；
//   - 裁 VsgVersion / version_less / version_greater_equal：asg 无历史版本
//     包袱（AGENTS.md「不保留向后兼容」），序列化格式无版本分叉；
//   - 裁 vec/mat/quat/box/plane/sphere 显式便捷重载：模板 read(size_t, T*)
//     的原始字节通道对 POD 已覆盖同等效果（HasReadWrite 检测分发）；
//     ⚠️ 阶段 9 已回补 vec3 通道（Geometry 顶点 / Array<vec3> 逐分量读写，
//     ascii 下坐标可读、跨平台布局稳定；其余 vec2/vec4/mat/quat/box/plane/
//     sphere 无消费者仍裁，见 08_io_mapping.md「引爆全库（阶段 9）」）；
//   - 裁 readValues/readObjects 容器模板：当前无消费者，阶段 9 按需回补；
//   - char / bool 便捷重载保留（转 int8_t 通道，与 VSG 一致）。
// ---------------------------------------------------------------------------

#include <asg/core/object.h>
#include <asg/io/object_factory.h>
#include <asg/io/io_options.h>
#include <asg/io/path.h>
#include <asg/maths/vec3.h>

#include <cstdint>
#include <map>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace asg
{

class Input;   // 前向声明：HasReadWrite 检测与 Output 互引需要
class Output;  // 前向声明：HasReadWrite 检测 write(Output&) 需要

// 检测 T 是否提供成员 read(Input&)/write(Output&)：自定义结构体（如材质、
// 绘制命令）走逐元素序列化通道；否则按原始字节读写（vec3 等 POD）。
template<typename T, typename = void>
struct HasReadWrite : std::false_type
{
};
template<typename T>
struct HasReadWrite<T,
                    std::void_t<decltype(std::declval<T&>().read(std::declval<Input&>())),
                                decltype(std::declval<const T&>().write(std::declval<Output&>()))>> :
    std::true_type
{
};

// 序列化输入基类。
class ASG_API Input
{
public:
    // 对象引用 ID：写端（Output）为对象分配自增 ID，读端按 ID 去重——
    // 同一对象被多次引用时只创建一次（VSG 同款机制）。
    using ObjectID = uint32_t;
    using ObjectIDMap = std::map<ObjectID, ref_ptr<Object>>;

    Input(ref_ptr<ObjectFactory> in_object_factory, ref_ptr<const IoOptions> in_options = {});
    Input(const Input&) = delete;
    Input& operator=(const Input&) = delete;

    // --- 纯虚通道：每种基础类型的批量读取（具体格式派生类实现） ------------
    virtual bool match_property_name(const char* property_name) = 0;
    virtual void read(size_t num, int8_t*) = 0;
    virtual void read(size_t num, uint8_t*) = 0;
    virtual void read(size_t num, int16_t*) = 0;
    virtual void read(size_t num, uint16_t*) = 0;
    virtual void read(size_t num, int32_t*) = 0;
    virtual void read(size_t num, uint32_t*) = 0;
    virtual void read(size_t num, int64_t*) = 0;
    virtual void read(size_t num, uint64_t*) = 0;
    virtual void read(size_t num, float*) = 0;
    virtual void read(size_t num, double*) = 0;
    // vec3 便捷通道（阶段 9 回补，见类注释）：逐分量走 float 通道，具体格式
    // 派生类实现（ascii 每分量一值可读；binary 逐分量与原字节布局等价）。
    virtual void read(size_t num, vec3*) = 0;
    virtual void read(size_t num, std::string*) = 0;
    virtual void read(size_t num, Path*) = 0;
    // 读整个对象：按类名经 ObjectFactory 创建（或按对象 ID 取回已建实例），
    // 创建后回调 object->read(*this) 填充内容。具体格式派生类实现。
    virtual ref_ptr<Object> read() = 0;

    // --- 便捷重载（内联，转调纯虚通道） --------------------------------------
    // char / bool 转 int8_t 通道（两者均 1 字节，与 VSG 原版一致）。
    void read(size_t num, char* value) { read(num, reinterpret_cast<int8_t*>(value)); }
    void read(size_t num, bool* value) { read(num, reinterpret_cast<int8_t*>(value)); }

    // 通用通道：T 提供 read/write 成员则逐元素调用（HasReadWrite），否则按
    // 原始字节读（覆盖 vec3/mat4 等 POD 数组，取代 VSG 的显式 vec/mat 重载）。
    template<typename T>
    void read(size_t num, T* value)
    {
        if constexpr (HasReadWrite<T>::value)
        {
            for (size_t i = 0; i < num; ++i) value[i].read(*this);
        }
        else
        {
            read(num * sizeof(T), reinterpret_cast<uint8_t*>(value));
        }
    }

    // --- 属性名 + 值 / 对象读取模板族 -----------------------------------------
    // 读单个值：match_property_name 命中后经基础通道读回 T。
    template<typename T>
    T read_value(const char* property_name)
    {
        T value{};
        read(property_name, value);
        return value;
    }
    // 读 W 类型后窄化/放宽为 T（枚举、不同宽度数值互转）。
    template<typename W, typename T>
    void read_value(const char* property_name, T& value)
    {
        W w{};
        read(property_name, w);
        value = static_cast<T>(w);
    }

    // 读对象：match 命中后经 read() 创建/取回并转型为 T。
    template<typename T>
    ref_ptr<T> read_object(const char* property_name)
    {
        ref_ptr<T> obj;
        read_object(property_name, obj);
        return obj;
    }
    template<typename T>
    void read_object(const char* property_name, ref_ptr<T>& arg)
    {
        if (match_property_name(property_name))
        {
            // cast 返回裸指针（Object::cast），ref_ptr 构造是 explicit，需显式包装。
            if (auto obj = read()) arg = ref_ptr<T>(obj->cast<T>());
            else arg = nullptr;
        }
    }

    // 多属性批量读：属性名匹配成功才依次读各值（fold 展开，VSG 原版同款）。
    template<typename... Args>
    void read(const char* property_name, Args&... args)
    {
        if (!match_property_name(property_name)) return;
        (read(1, &(args)), ...);
    }

    // --- 公共数据成员（VSG 生态风格，直接读写） ------------------------------
    // 已读对象按 ID 缓存（0 号保留为 nullptr），保证引用去重。
    ObjectIDMap object_id_map;
    ref_ptr<ObjectFactory> object_factory;
    ref_ptr<const IoOptions> options;
    Path filename;

protected:
    virtual ~Input();
};

} // namespace asg
